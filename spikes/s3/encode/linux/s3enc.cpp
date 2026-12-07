// Palladion S3 spike — zero-copy video encode on the L4, against the readback path (spikes/s3/notes/enc-l4.md).
//
//   s3enc --path P [--codec hevc|av1] [--source cheap|w3d] [--size WxH] [--frames N] [--repeat R] [--slots S]
//         [--preset 1..7] [--qp Q] [--gop G] [--sync sem|cpu|none] [--out FILE] [--verify] [--no-validation]
//         [--shader-dir D] [--list w3d.bin] [--technique T] [--distinct K] [--stride F] [--first F] [--abuf-mib M]
//         [--sessions N] [--split auto|off|forced|2|3|4] [--stats FILE] [--gpu-delay D]   (cheap source: D extra conversion passes into a scratch buffer ahead of each frame's own,
//                            so the frame's pixels land milliseconds after submission: the race test for --sync)
//
// Paths (how the frame reaches the encoder; every path but the *-rgba ones converts to NV12 with our GPU pass):
//   rb-rgba   RGBA8 copied to a host-visible buffer, CPU copy into an NVENC input buffer, NVENC converts (first round + NVENC)
//   rb-nv12   our NV12 pass, copied to a host-visible buffer, CPU copy into an NVENC input buffer
//   zc-rgba   RGBA8 copied (GPU) into an exported buffer imported into CUDA, registered with NVENC as ABGR
//   zc-nv12   our NV12 pass writes an exported buffer imported into CUDA, registered with NVENC as NV12
//   vv        our NV12 pass writes a kBufVideoSrc buffer; Vulkan Video encodes it on the device's encode queue
//   none      no encoder: the renderer alone with its first-round readback (w3d source), the baseline of the end-to-end runs
// Sources: cheap = K distinct W-3d frames rendered once and kept on the GPU (the per-frame work is only the hand-off);
//          w3d = the real renderer on W-3d, one frame per encoded frame (the encode hook replaces its readback).
// --sync (zc paths): sem = CUDA waits on the exported Vulkan timeline on our stream, which NVENC's input is ordered on;
//          semdefault = the same wait on CUDA's default stream, which NvEncMapInputResource is documented to order
//          against; cpu = the CPU waits for the submission before handing over; none = no synchronisation (negative test).
// Threads: R records and submits frames (round-robin over the sessions); one E per session hands each frame to its
// encoder, keeps S-1 queued, and collects the oldest. --sessions N: N independent encoders at once, each encoding its
// own chunk of N*R frames into its own stream (out.s<i>.<ext>), as a master split into N chunks would be. --split: NVENC
// split-frame encoding across engines within one session (auto = the driver decides, the default). --verify decodes the output with ~/ffmpeg/bin/ffmpeg and compares every frame with its source.
#include "app/common.h"
#include "nvenc.h"
#include "renderer/renderer.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <sys/resource.h>
#include <thread>
#include <unistd.h>

using namespace rhi;
using clk = std::chrono::steady_clock;

namespace {

uint32_t alignUp(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }
const bool kTrace = getenv("S3ENC_TRACE") != nullptr;
#define TRACE(...) do { if (kTrace) { fprintf(stderr, __VA_ARGS__); fflush(stderr); } } while (0)
double now() { return std::chrono::duration<double, std::milli>(clk::now().time_since_epoch()).count(); }
double cpuMs() {
    rusage u;
    getrusage(RUSAGE_SELF, &u);
    return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1e3 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-3;
}

template <class T>
class Queue {
public:
    void push(T v) { { std::lock_guard<std::mutex> l(m_); q_.push_back(std::move(v)); } cv_.notify_one(); }
    T pop() { std::unique_lock<std::mutex> l(m_); cv_.wait(l, [&] { return !q_.empty(); }); T v = std::move(q_.front()); q_.pop_front(); return v; }
private:
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<T> q_;
};

struct Item { int64_t frame; uint32_t slot; SubmitSerial serial; double submitted; };

struct Spread {
    double mn = 1e300, mx = 0, sum = 0; uint32_t n = 0;
    void add(double v) { mn = std::min(mn, v); mx = std::max(mx, v); sum += v; n++; }
    double mean() const { return n ? sum / n : 0; }
    std::string str(int prec = 2) const { char b[96]; snprintf(b, sizeof b, "%.*f [%.*f-%.*f]", prec, mean(), prec, mn, prec, mx); return b; }
};

void writeIvfHeader(FILE* f, uint32_t w, uint32_t h, uint32_t fps, uint32_t frames) {
    uint8_t hd[32] = {'D', 'K', 'I', 'F', 0, 0, 32, 0, 'A', 'V', '0', '1'};
    auto put16 = [&](int o, uint32_t v) { hd[o] = uint8_t(v); hd[o + 1] = uint8_t(v >> 8); };
    auto put32 = [&](int o, uint32_t v) { put16(o, v & 0xFFFF); put16(o + 2, v >> 16); };
    put16(12, w); put16(14, h); put32(16, fps); put32(20, 1); put32(24, frames);
    fwrite(hd, 1, 32, f);
}

// PSNR of one 8-bit plane region.
double psnr(const uint8_t* a, const uint8_t* b, size_t n) {
    double se = 0;
    for (size_t i = 0; i < n; ++i) { double d = double(a[i]) - double(b[i]); se += d * d; }
    if (se == 0) return 99.0;
    return 10.0 * std::log10(255.0 * 255.0 * double(n) / se);
}

} // namespace

int main(int argc, char** argv) {
    using app::argValue;
    using app::argFlag;
    const std::string path = argValue(argc, argv, "--path", "zc-nv12");
    const std::string codecName = argValue(argc, argv, "--codec", "hevc");
    const std::string source = argValue(argc, argv, "--source", "cheap");
    const std::string sync = argValue(argc, argv, "--sync", "sem");
    const std::string outPath = argValue(argc, argv, "--out", "");
    const std::string shaderDir = argValue(argc, argv, "--shader-dir", "out");
    const std::string listPath = argValue(argc, argv, "--list", "w3d.bin");
    uint32_t W = 1920, H = 1080;
    sscanf(argValue(argc, argv, "--size", "1920x1080"), "%ux%u", &W, &H);
    const uint32_t N = uint32_t(atoi(argValue(argc, argv, "--frames", "120")));
    const uint32_t R = uint32_t(atoi(argValue(argc, argv, "--repeat", "3")));
    const uint32_t S = uint32_t(atoi(argValue(argc, argv, "--slots", "4")));
    const uint32_t K = uint32_t(atoi(argValue(argc, argv, "--distinct", "24")));
    const uint32_t stride = uint32_t(atoi(argValue(argc, argv, "--stride", "2")));
    const uint32_t first = uint32_t(atoi(argValue(argc, argv, "--first", "0")));
    const bool verify = argFlag(argc, argv, "--verify");
    const uint32_t gpuDelay = uint32_t(atoi(argValue(argc, argv, "--gpu-delay", "0")));
    const bool validation = !argFlag(argc, argv, "--no-validation");
    const bool rgba = path == "rb-rgba" || path == "zc-rgba";
    const bool zc = path.rfind("zc-", 0) == 0, rb = path.rfind("rb-", 0) == 0, vv = path == "vv", none = path == "none";
    const bool cheap = source == "cheap";
    if (verify && !cheap && path == "rb-rgba") { fprintf(stderr, "--verify with --source w3d needs a path other than rb-rgba (no NV12 reference there)\n"); return 2; }
    if (verify && outPath.empty()) { fprintf(stderr, "--verify needs --out\n"); return 2; }
    if (!(zc || rb || vv || none) || (none && source == "cheap") || (W % 4) || (H % 2) || atoi(argValue(argc, argv, "--slots", "4")) < 2) { fprintf(stderr, "bad --path or size (W %% 4, H %% 2)\n"); return 2; }
    const VideoCodec codec = codecName == "av1" ? VideoCodec::AV1 : VideoCodec::HEVC;
    const uint32_t total = N * R;

    const uint32_t inflight = uint32_t(atoi(argValue(argc, argv, "--inflight", "0")));
    const std::string renderSync = argValue(argc, argv, "--render-sync", "full");
    if (inflight && (cheap || none || path == "rb-rgba" || verify || inflight > 4)) { fprintf(stderr, "--inflight: w3d source, a hook path (not rb-rgba / none), no --verify, at most 4\n"); return 2; }
    DeviceOptions dopt;
    dopt.validation = validation;
    dopt.sync = renderSync == "derived" ? SyncMode::Derived : SyncMode::Full;
    dopt.exportMemory = zc;
    dopt.videoEncode = vv;
    auto dev = createVulkanDevice(dopt);
    fprintf(stderr, "[s3enc] %s | path %s %s source %s %ux%u frames %u x %u slots %u\n", dev->caps().adapter.c_str(), path.c_str(), codecName.c_str(), source.c_str(), W, H, N, R, S);
    app::ShaderLib lib(dev.get(), shaderDir, "spirv");

    // ---- RGB -> NV12 pass
    const uint32_t nvPitch = alignUp(W, 256), rgbaPitch = alignUp(W * 4, 256);
    const uint64_t nvBytes = uint64_t(nvPitch) * (H + H / 2), rgbaBytes = uint64_t(rgbaPitch) * H;
    const uint64_t frameBytes = rgba ? rgbaBytes : nvBytes;
    const uint32_t framePitch = rgba ? rgbaPitch : nvPitch;
    BindGroupLayoutEntry le[2] = {{0, kStageCompute, BindingType::Texture, TextureSampleType::Float}, {1, kStageCompute, BindingType::StorageBuffer}};
    BindGroupLayout* lConv = dev->createBindGroupLayout({le, "nv12"});
    ComputePipelineDesc cpd;
    cpd.compute = lib.get("csToNv12", kStageCompute);
    cpd.bindGroupLayouts = std::span<BindGroupLayout* const>(&lConv, 1);
    cpd.threadsPerGroup[0] = 16; cpd.threadsPerGroup[1] = 8;
    cpd.label = "csToNv12";
    ComputePipeline* pConv = dev->createComputePipeline(cpd);
    if (!pConv) return 1;
    auto convGroup = [&](Texture* src, Buffer* dst) {
        BindGroupEntry ge[2];
        ge[0].binding = 0; ge[0].texture = src;
        ge[1].binding = 1; ge[1].buffer = dst;
        return dev->createBindGroup({lConv, ge, "nv12"});
    };
    auto convert = [&](CommandEncoder* e, BindGroup* g) {
        BindGroup* used[] = {g};   // declared for --render-sync derived
        ComputePass* c = e->beginComputePass(ComputePassDesc{"nv12", used});
        c->setPipeline(pConv);
        c->setBindGroup(0, g);
        c->dispatch((W / 4 + 15) / 16, (H / 2 + 7) / 8);
        c->end();
    };

    // ---- W-3d
    w3d::DisplayList list;
    std::string err;
    if (!w3d::load(list, listPath, &err)) { fprintf(stderr, "cannot load %s: %s\n", listPath.c_str(), err.c_str()); return 2; }
    s3::RenderOptions ropt;
    ropt.width = W; ropt.height = H;
    // integ: technique modifiers (abufpix+cs+nc), --render-sync derived, --inflight F (frames in flight through
    // submitFrame/finishFrame with the encode hook; GPU timing off).
    if (!s3::parseTechniqueSpec(argValue(argc, argv, "--technique", "abufpix"), ropt.technique, ropt.variant)) { fprintf(stderr, "unknown --technique\n"); return 2; }
    ropt.framesInFlight = inflight ? inflight : 1;
    ropt.gpuTiming = inflight == 0;
    ropt.steps = 1;
    ropt.abufNodeBytes = uint64_t(atof(argValue(argc, argv, "--abuf-mib", "0")) * 1048576.0);
    auto listFrame = [&](uint32_t i) { return (first + i * stride) % list.header.frameCount; };

    // ---- sources (cheap): K distinct frames rendered once
    std::vector<Texture*> srcTex;
    std::vector<std::vector<uint8_t>> expected;   // NV12 per source frame (cheap) or per encoded frame (w3d, --verify)
    Buffer* scratchNv = dev->createBuffer({nvBytes, kBufStorage | kBufCopySrc, "verify nv12"});
    Buffer* scratchRb = dev->createBuffer({nvBytes, kBufReadback | kBufCopyDst, "verify readback"});
    auto readNv12 = [&](std::vector<uint8_t>& out) {
        const uint8_t* p = static_cast<const uint8_t*>(dev->mapRead(scratchRb));
        out.assign(p, p + nvBytes);
        dev->unmap(scratchRb);
    };
    if (cheap) {
        s3::Renderer r(dev.get(), &lib, &list, ropt);
        if (!r.ok()) return 1;
        for (uint32_t k = 0; k < K; ++k) {
            s3::FrameOutput fo;
            s3::FrameStats fs;
            if (!r.renderFrame(listFrame(k), fo, fs)) { fprintf(stderr, "render failed\n"); return 1; }
            Texture* t = dev->createTexture({Format::RGBA8Unorm, W, H, 1, kTexSampled | kTexCopySrc | kTexCopyDst, "source"});
            dev->writeTexture(t, fo.rgba8.data(), W * 4);
            srcTex.push_back(t);
        }
        // Expected NV12 of each source, from the same pass.
        for (uint32_t k = 0; k < K; ++k) {
            BindGroup* g = convGroup(srcTex[k], scratchNv);
            CommandEncoder* e = dev->beginCommands();
            convert(e, g);
            e->copyBufferToBuffer(scratchNv, 0, scratchRb, 0, nvBytes);
            dev->wait(dev->submit(e));
            expected.emplace_back();
            readNv12(expected.back());
            dev->destroy(g);
        }
        fprintf(stderr, "[s3enc] %u source frames rendered (list frames %u + i*%u)\n", K, first, stride);
    }

    // ---- sessions: independent encoders fed at once, as the chunks of one master would be. Session s encodes the
    // global frames s*N*R .. (s+1)*N*R-1 into its own stream; frames are submitted round-robin across sessions.
    struct Slot {
        Buffer* gpu = nullptr;        // what the encoder reads (exported / video source) or the device-side NV12 (rb-nv12)
        Buffer* readback = nullptr;   // rb paths
        uint64_t devPtr = 0;
        void* registered = nullptr;   // zc
        void* hostInput = nullptr;    // rb
        std::vector<BindGroup*> groups;        // per source texture (cheap)
        std::vector<BindGroup*> delayGroups;   // per source texture, into the scratch buffer (--gpu-delay)
        BindGroup* finalGroup = nullptr;       // w3d: the renderer's final target -> this slot
        bool handedOff = false;
        s3::FrameOutput out;          // w3d rb-rgba: the renderer's own readback
    };
    struct Session {
        uint32_t index = 0;
        std::unique_ptr<enc::Nvenc> nvenc;
        VideoEncoder* venc = nullptr;
        std::vector<Slot> slots;
        Queue<uint32_t> freeSlots;
        Queue<Item> work;
        std::vector<double> recvAt, submitAt;
        std::vector<std::vector<uint8_t>> expectedW3d;
        std::string outPath;
        FILE* out = nullptr;
        uint64_t bitstreamBytes = 0;
        Spread handCpu;
        std::thread th;
    };
    const uint32_t nSess = uint32_t(std::max(1, atoi(argValue(argc, argv, "--sessions", "1"))));
    const char* splitArg = argValue(argc, argv, "--split", "auto");
    const uint32_t split = !strcmp(splitArg, "off") ? 15u : !strcmp(splitArg, "auto") ? 0u : !strcmp(splitArg, "forced") ? 1u : uint32_t(atoi(splitArg));
    const uint32_t gop = uint32_t(atoi(argValue(argc, argv, "--gop", "60")));
    const uint32_t qp = uint32_t(atoi(argValue(argc, argv, "--qp", "22")));
    const uint32_t preset = uint32_t(atoi(argValue(argc, argv, "--preset", "1")));
    std::vector<std::unique_ptr<Session>> sessions;
    int timelineFd = -1;
    std::string encDesc;
    for (uint32_t si = 0; si < nSess; ++si) {
        auto ss = std::make_unique<Session>();
        Session& se = *ss;
        se.index = si;
        se.slots.resize(S);
        se.recvAt.assign(total, 0);
        se.submitAt.assign(total, 0);
        if (verify && !cheap) se.expectedW3d.resize(total);
        if (none) {
            encDesc = "none";
        } else if (!vv) {
            enc::NvencConfig nc;
            nc.codec = codec; nc.width = W; nc.height = H; nc.gop = gop; nc.qp = qp; nc.preset = preset;
            nc.format = rgba ? enc::InputFormat::ABGR : enc::InputFormat::NV12;
            nc.slots = S;
            nc.ioStream = sync != "semdefault";
            nc.split = split;
            se.nvenc = std::make_unique<enc::Nvenc>();
            if (!se.nvenc->open(dev->caps().deviceUUID, nc)) { fprintf(stderr, "[s3enc] NVENC session %u refused\n", si); return 1; }
            se.nvenc->bindThread();
            encDesc = se.nvenc->describe();
            if (zc) {
                if (timelineFd < 0) timelineFd = dev->exportTimeline();
                if (!se.nvenc->importTimeline(dup(timelineFd))) return 1;
            }
        } else {
            VideoEncoderDesc vd;
            vd.codec = codec; vd.width = W; vd.height = H; vd.gop = gop; vd.qp = qp;
            vd.quality = uint32_t(atoi(argValue(argc, argv, "--quality", "0")));
            vd.maxInFlight = S;
            se.venc = dev->createVideoEncoder(vd);
            if (!se.venc) { fprintf(stderr, "no Vulkan Video encoder for this codec / size (session %u)\n", si); return 1; }
            encDesc = "Vulkan Video";
        }
        for (auto& s : se.slots) {
            if (none) {
            } else if (zc) {
                s.gpu = dev->createBuffer({frameBytes, kBufStorage | kBufCopyDst | kBufExport, "export"});
                ExportedMemory em;
                if (!dev->exportMemory(s.gpu, em) || !se.nvenc->importBuffer(em, &s.devPtr)) return 1;
                if (!(s.registered = se.nvenc->registerDevicePtr(s.devPtr, framePitch))) return 1;
            } else if (vv) {
                s.gpu = dev->createBuffer({nvBytes, kBufStorage | kBufVideoSrc, "video source"});
            } else {
                if (!rgba) s.gpu = dev->createBuffer({nvBytes, kBufStorage | kBufCopySrc, "nv12"});
                s.readback = dev->createBuffer({frameBytes, kBufReadback | kBufCopyDst, "readback"});
                if (!(s.hostInput = se.nvenc->createHostInput())) return 1;
            }
            if (cheap && !rgba) for (Texture* t : srcTex) s.groups.push_back(convGroup(t, s.gpu));
            if (cheap && gpuDelay) for (Texture* t : srcTex) s.delayGroups.push_back(convGroup(t, scratchNv));
        }
        for (uint32_t i = 0; i < S; ++i) se.freeSlots.push(i);
        if (!outPath.empty() && !none) {
            se.outPath = outPath;
            if (nSess > 1) {
                size_t dot = outPath.rfind('.');
                se.outPath = outPath.substr(0, dot) + ".s" + std::to_string(si) + (dot == std::string::npos ? "" : outPath.substr(dot));
            }
            se.out = fopen(se.outPath.c_str(), "wb");
            if (se.out && codec == VideoCodec::AV1) writeIvfHeader(se.out, W, H, 60, total);
        }
        sessions.push_back(std::move(ss));
    }
    fprintf(stderr, "[s3enc] %u session(s): %s\n", nSess, encDesc.c_str());
    // One past the chunk length, so that chunks start on different source frames even when K divides it.
    auto globalFrame = [&](uint32_t si, int64_t j) { return uint32_t(int64_t(si) * (total + 1) + j); };

    // ---- the per-frame hand-off, recorded after the frame's pixels exist in `src`
    auto recordHandOff = [&](CommandEncoder* e, Slot& s, Texture* src, BindGroup* g) {
        if (zc && s.handedOff) e->takeBack(s.gpu);
        if (path == "rb-rgba") e->copyTextureToBuffer(src, s.readback, 0, rgbaPitch);
        else if (path == "zc-rgba") e->copyTextureToBuffer(src, s.gpu, 0, rgbaPitch);
        else convert(e, g);
        if (path == "rb-nv12") e->copyBufferToBuffer(s.gpu, 0, s.readback, 0, nvBytes);
        if (zc) { e->handOff(s.gpu); s.handedOff = true; }
    };

    std::unique_ptr<s3::Renderer> renderer;
    Slot* curSlot = nullptr;
    BindGroup* verifyGroup = nullptr;
    if (!cheap) {
        if (path != "rb-rgba" && !none) {
            ropt.encodeHook = [&](CommandEncoder* e, Texture* fin) {
                if (!rgba && !curSlot->finalGroup) curSlot->finalGroup = convGroup(fin, curSlot->gpu);
                if (verify) {
                    if (!verifyGroup) verifyGroup = convGroup(fin, scratchNv);
                    convert(e, verifyGroup);
                    e->copyBufferToBuffer(scratchNv, 0, scratchRb, 0, nvBytes);
                }
                recordHandOff(e, *curSlot, fin, curSlot->finalGroup);
            };
        }
        renderer = std::make_unique<s3::Renderer>(dev.get(), &lib, &list, ropt);
        if (!renderer->ok()) return 1;
    }

    TRACE("[s3enc] slots ready\n");
    // ---- GPU cost of the hand-off alone (cheap source), timestamps around it, one frame at a time
    Spread handGpu;
    if (cheap && dev->caps().timestamps) {
        Slot& s0 = sessions[0]->slots[0];
        for (uint32_t i = 0; i < 12; ++i) {
            CommandEncoder* e = dev->beginCommands();
            e->writeTimestamp(0);
            recordHandOff(e, s0, srcTex[i % K], rgba ? nullptr : s0.groups[i % K]);
            e->writeTimestamp(1);
            dev->wait(dev->submit(e));
            uint64_t ts[2];
            if (dev->readTimestamps(ts) && i >= 2) handGpu.add((ts[1] - ts[0]) * 1e-6);
        }
    }
    TRACE("[s3enc] calibration done (%u samples)\n", handGpu.n);

    // ---- pipeline
    std::vector<double> cpuAt(R + 1, 0), wallAt(R + 1, 0);
    std::vector<std::atomic<uint32_t>> boundary(R + 1);
    std::vector<Spread> renderWall(R), renderGpu(R), encodePhaseGpu(R);
    std::atomic<bool> failed{false};
    enc::GpuMonitor mon;
    bool monOn = false;
    std::mutex monMutex;

    auto encoderLoop = [&](Session& se) {
        if (se.nvenc) se.nvenc->bindThread();
        std::deque<Item> pending;
        std::vector<uint8_t> bits;
        auto collect = [&]() {
            Item it = pending.front();
            pending.pop_front();
            TRACE("[E%u] receive frame %lld slot %u\n", se.index, (long long)it.frame, it.slot);
            bits.clear();
            bool ok = none ? true : vv ? se.venc->receive(bits) : se.nvenc->receive(it.slot, bits);
            if (!ok) { failed = true; fprintf(stderr, "[s3enc] receive failed at frame %lld (session %u)\n", (long long)it.frame, se.index); }
            if (se.out) {
                if (codec == VideoCodec::AV1) {
                    uint8_t fh[12] = {};
                    uint32_t n = uint32_t(bits.size());
                    for (int b = 0; b < 4; ++b) fh[b] = uint8_t(n >> (8 * b));
                    for (int b = 0; b < 8; ++b) fh[4 + b] = uint8_t(uint64_t(it.frame) >> (8 * b));
                    fwrite(fh, 1, 12, se.out);
                }
                fwrite(bits.data(), 1, bits.size(), se.out);
            }
            if (it.frame == 0 && se.index == 0 && getenv("S3ENC_DUMP_HEAD")) {
                fprintf(stderr, "[s3enc] frame 0: %zu bytes:", bits.size());
                for (size_t b = 0; b < std::min<size_t>(bits.size(), 24); ++b) fprintf(stderr, " %02x", bits[b]);
                fprintf(stderr, "\n");
            }
            se.bitstreamBytes += bits.size();
            se.recvAt[it.frame] = now();
            if ((it.frame + 1) % N == 0) {
                uint32_t r = uint32_t((it.frame + 1) / N);
                if (++boundary[r] == nSess) {   // the last session to finish repeat r closes it
                    cpuAt[r] = cpuMs();
                    wallAt[r] = se.recvAt[it.frame];
                    std::lock_guard<std::mutex> l(monMutex);
                    if (r == 1 && R > 1) monOn = mon.start();
                    if (r == R && monOn) mon.stop();
                }
            }
            se.freeSlots.push(it.slot);
        };
        for (uint32_t i = 0; i < total; ++i) {
            Item it = se.work.pop();
            TRACE("[E%u] hand frame %lld slot %u serial %llu\n", se.index, (long long)it.frame, it.slot, (unsigned long long)it.serial);
            Slot& s = se.slots[it.slot];
            bool ok = true;
            const double h0 = now();
            if (none) {
            } else if (rb) {
                const uint8_t* src;
                uint32_t pitch;
                if (!cheap && path == "rb-rgba") { src = s.out.rgba8.data(); pitch = W * 4; }
                else { dev->wait(it.serial); src = static_cast<const uint8_t*>(dev->mapRead(s.readback)); pitch = framePitch; }
                ok = se.nvenc->fillHostInput(s.hostInput, src, pitch) && se.nvenc->encodeHost(s.hostInput, it.slot, it.frame);
                if (s.readback) dev->unmap(s.readback);
            } else if (zc) {
                if (sync == "cpu") dev->wait(it.serial);
                ok = se.nvenc->encodeRegistered(s.registered, framePitch, sync.rfind("sem", 0) == 0 ? it.serial : 0, it.slot, it.frame);
            } else {
                ok = se.venc->encode(s.gpu, nvPitch, it.serial);
            }
            if (it.frame >= int64_t(N)) se.handCpu.add(now() - h0);
            if (!ok) { failed = true; fprintf(stderr, "[s3enc] encode failed at frame %u (session %u)\n", i, se.index); }
            pending.push_back(it);
            while (pending.size() > S - 1) collect();
        }
        if (se.nvenc) se.nvenc->finish();   // end of stream: NVENC releases the frames it still holds (sync mode)
        while (!pending.empty()) collect();
    };
    for (auto& se : sessions) se->th = std::thread(encoderLoop, std::ref(*se));

    cpuAt[0] = cpuMs();
    wallAt[0] = now();
    for (uint32_t j = 0; j < total && !failed; ++j) {
        for (auto& sp : sessions) {
            Session& se = *sp;
            uint32_t si = se.freeSlots.pop();
            TRACE("[R] session %u frame %u slot %u\n", se.index, j, si);
            Slot& s = se.slots[si];
            Item it{j, si, 0, now()};
            se.submitAt[j] = it.submitted;
            const uint32_t g = globalFrame(se.index, j);
            if (cheap) {
                CommandEncoder* e = dev->beginCommands();
                for (uint32_t d = 0; d < gpuDelay; ++d) convert(e, s.delayGroups[g % K]);
                recordHandOff(e, s, srcTex[g % K], rgba ? nullptr : s.groups[g % K]);
                it.serial = dev->submit(e);
            } else {
                curSlot = &s;
                s3::FrameStats st;
                if (inflight) {   // integ: the frame is submitted; the oldest one in flight is retired first when all slots are taken
                    s3::FrameOutput none_;
                    if (renderer->framesPending() == inflight && !renderer->finishFrame(none_, st)) { failed = true; fprintf(stderr, "[s3enc] render failed\n"); }
                    if (!renderer->submitFrame(listFrame(g))) { failed = true; fprintf(stderr, "[s3enc] submit failed\n"); }
                    it.serial = renderer->lastSubmitted();
                    se.work.push(it);
                    continue;
                }
                if (!renderer->renderFrame(listFrame(g), s.out, st)) { failed = true; fprintf(stderr, "[s3enc] render failed\n"); }
                it.serial = st.finalSerial;
                uint32_t r = j / N;
                renderWall[r].add(st.wallMs);
                renderGpu[r].add(st.gpuMsTotal);
                if (st.gpuMs.count("encode")) encodePhaseGpu[r].add(st.gpuMs.at("encode"));
                else if (st.gpuMs.count("readback")) encodePhaseGpu[r].add(st.gpuMs.at("readback"));
                if (verify && path != "rb-rgba" && !none) readNv12(se.expectedW3d[j]);   // renderFrame waited for the final submission
            }
            se.work.push(it);
        }
    }
    while (inflight && !failed && renderer->framesPending()) {   // the node-budget check of the frames still in flight
        s3::FrameOutput none_;
        s3::FrameStats st;
        if (!renderer->finishFrame(none_, st)) { failed = true; fprintf(stderr, "[s3enc] render failed\n"); }
    }
    if (failed) { for (auto& se : sessions) se->th.detach(); fprintf(stderr, "[s3enc] FAILED\n"); _exit(1); }
    for (auto& se : sessions) se->th.join();
    TRACE("[s3enc] encoder threads joined\n");
    {
        std::lock_guard<std::mutex> l(monMutex);
        if (monOn) mon.stop();
    }
    for (auto& se : sessions) if (se->out) fclose(se->out);

    // ---- report
    Spread fps, cpuPerFrame, latency, handCpu;
    uint64_t bitstreamBytes = 0;
    for (uint32_t r = 1; r < R; ++r) {   // the first repeat is discarded
        double dt = wallAt[r + 1] - wallAt[r];
        fps.add(double(nSess) * N / (dt * 1e-3));
        cpuPerFrame.add((cpuAt[r + 1] - cpuAt[r]) / (double(nSess) * N));
    }
    for (auto& se : sessions) {
        for (uint32_t f = N; f < total; ++f) latency.add(se->recvAt[f] - se->submitAt[f]);
        if (se->handCpu.n) { handCpu.mn = std::min(handCpu.mn, se->handCpu.mn); handCpu.mx = std::max(handCpu.mx, se->handCpu.mx); handCpu.sum += se->handCpu.sum; handCpu.n += se->handCpu.n; }
        bitstreamBytes += se->bitstreamBytes;
    }
    Spread rw, rg, eg;
    for (uint32_t r = 1; r < R; ++r) {
        if (renderWall[r].n) { rw.add(renderWall[r].mean()); rg.add(renderGpu[r].mean()); }
        if (encodePhaseGpu[r].n) eg.add(encodePhaseGpu[r].mean());
    }
    const double fpsMean = fps.mean();
    char line[2048];
    int n = snprintf(line, sizeof line, "path=%s codec=%s source=%s size=%ux%u sync=%s sessions=%u split=%s preset=%u qp=%u frames=%u(x%u timed) fps=%s cpu_ms_per_frame=%s latency_ms=%s"
           " pcie_tx_MBps=%.0f pcie_rx_MBps=%.0f pcie_MB_per_frame=%.2f/%.2f enc_util=%.0f%% gpu_util=%.0f%% bitrate_kB_per_frame=%.1f hand_cpu_ms=%s",
           path.c_str(), codecName.c_str(), source.c_str(), W, H, zc ? sync.c_str() : "-", nSess, vv ? "-" : splitArg, vv ? 0 : preset, qp, N, R - 1, fps.str(1).c_str(),
           cpuPerFrame.str(2).c_str(), latency.str(1).c_str(), mon.pcieTxMBps, mon.pcieRxMBps, fpsMean > 0 ? mon.pcieTxMBps / fpsMean : 0, fpsMean > 0 ? mon.pcieRxMBps / fpsMean : 0,
           mon.encoderUtil, mon.gpuUtil, bitstreamBytes / 1024.0 / (double(total) * nSess), handCpu.str(3).c_str());
    if (handGpu.n && !none) n += snprintf(line + n, sizeof line - n, " handoff_gpu_ms=%s", handGpu.str(3).c_str());
    if (rw.n) n += snprintf(line + n, sizeof line - n, " render_wall_ms=%s render_gpu_ms=%s encode_phase_gpu_ms=%s", rw.str(2).c_str(), rg.str(2).c_str(), eg.str(3).c_str());
    n += snprintf(line + n, sizeof line - n, " errors=%u", dev->errorCount());
    printf("RESULT %s\n", line);
    fflush(stdout);

    // ---- verify: decode every session's stream with FFmpeg, compare every frame with its source
    std::string verifyLines;
    bool verifyFailed = false;
    if (verify && !outPath.empty()) {
        for (auto& sp : sessions) {
            Session& se = *sp;
            std::string cmd = std::string(getenv("HOME")) + "/ffmpeg/bin/ffmpeg -nostdin -hide_banner -loglevel error -i " + se.outPath + " -f rawvideo -pix_fmt nv12 -";
            FILE* p = popen(cmd.c_str(), "r");
            const size_t ySize = size_t(W) * H, cSize = size_t(W) * H / 2;
            std::vector<uint8_t> dec(ySize + cSize), ex(ySize + cSize), nb(ySize + cSize);
            auto pack = [&](const std::vector<uint8_t>& src, std::vector<uint8_t>& dst) {   // pitched NV12 -> tight
                for (uint32_t y = 0; y < H + H / 2; ++y) memcpy(&dst[size_t(y) * W], &src[size_t(y) * nvPitch], W);
            };
            auto expectedOf = [&](int64_t f) -> const std::vector<uint8_t>* {
                if (f < 0 || f >= int64_t(total)) return nullptr;
                if (cheap) return &expected[globalFrame(se.index, f) % K];
                return se.expectedW3d[f].empty() ? nullptr : &se.expectedW3d[f];
            };
            Spread pY, pC;
            uint32_t decoded = 0, orderFail = 0, below = 0;
            double minMargin = 1e9;
            while (fread(dec.data(), 1, dec.size(), p) == dec.size()) {
                int64_t f = decoded++;
                const auto* e = expectedOf(f);
                if (!e) continue;
                pack(*e, ex);
                double y = psnr(dec.data(), ex.data(), ySize), c = psnr(dec.data() + ySize, ex.data() + ySize, cSize);
                pY.add(y); pC.add(c);
                if (y < 35.0 || c < 35.0) below++;   // either plane: a stale or swapped chroma plane fails too
                for (int64_t g : {f - 1, f + 1}) {
                    const auto* o = expectedOf(g);
                    if (!o || o == e) continue;
                    pack(*o, nb);
                    double yo = psnr(dec.data(), nb.data(), ySize);
                    minMargin = std::min(minMargin, y - yo);
                    if (yo >= y) { orderFail++; if (orderFail <= 5) fprintf(stderr, "[verify] session %u frame %lld matches neighbour %lld better (%.2f vs %.2f dB)\n", se.index, (long long)f, (long long)g, yo, y); }
                }
            }
            const int decStatus = pclose(p);
            const bool pass = decStatus == 0 && decoded == total && orderFail == 0 && below == 0 && pY.n == total;
            verifyFailed |= !pass;
            char v[512];
            snprintf(v, sizeof v, "path=%s codec=%s size=%ux%u session=%u/%u decoded=%u/%u psnrY=%s psnrCbCr=%s below35dB=%u order_failures=%u min_margin_dB=%.2f %s", path.c_str(), codecName.c_str(),
                     W, H, se.index, nSess, decoded, total, pY.str(2).c_str(), pC.str(2).c_str(), below, orderFail, minMargin, pass ? "PASS" : "FAIL");
            printf("VERIFY %s\n", v);
            verifyLines += std::string(verifyLines.empty() ? "" : ";") + (pass ? "PASS" : "FAIL") + ":" + pY.str(2);
            TRACE("[s3enc] decoder done\n");
        }
    }

    // ---- stats file: one JSON object per run, the RESULT fields as strings plus the run's identity
    const std::string statsPath = argValue(argc, argv, "--stats", "");
    if (!statsPath.empty()) {
        FILE* sf = fopen(statsPath.c_str(), "a");
        if (sf) {
            char host[256] = "";
            gethostname(host, sizeof host - 1);
            std::string json = "{\"host\":\"" + std::string(host) + "\",\"adapter\":\"" + dev->caps().adapter + "\",\"encoder\":\"" + encDesc + "\"";
            std::string rest = line;
            size_t pos = 0;
            while (pos < rest.size()) {   // key=value [spread] tokens
                size_t eq = rest.find('=', pos);
                if (eq == std::string::npos) break;
                size_t next = rest.find('=', eq + 1);
                size_t end = next == std::string::npos ? rest.size() : rest.rfind(' ', next);
                std::string key = rest.substr(pos, eq - pos), val = rest.substr(eq + 1, end - eq - 1);
                json += ",\"" + key + "\":\"" + val + "\"";
                pos = end + 1;
            }
            if (!verifyLines.empty()) json += ",\"verify\":\"" + verifyLines + "\"";
            json += "}\n";
            fputs(json.c_str(), sf);
            fclose(sf);
        }
    }
    fflush(stdout);
    TRACE("[s3enc] exiting\n");
    return dev->errorCount() == 0 && !failed && !verifyFailed ? 0 : 1;
}
