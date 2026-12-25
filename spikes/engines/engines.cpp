// Which NVENC engine the driver gives each session, and what a video costs that is partly in strips and partly in whole
// pictures (docs/doperpowers/plans/2026-12-22-c12-n4-strips.md, "At 1080p"). Needs a card with NVENC and nothing of the
// engine's: g++ -std=c++20 -O2 -I<nv-codec-headers>/include engines.cpp -ldl -lpthread
//
//   engines pairs <list>           opens the sessions of <list> in its order (w: whole, s: strip) and codes each pair at once
//   engines mix <order> <a> <b>    two streams, <order> as above with capitals for the second one's sessions
//                                  (w s*8 W S*8), <a> and <b>: runs of pictures, e.g. w200,k3x400 (400 pictures of 3 strips)
#include <ffnvcodec/dynlink_loader.h>

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using Clock = std::chrono::steady_clock;
static double ms(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

constexpr uint32_t W = 1920, H = 1080, PITCH = 3840, SURFACES = 32;
constexpr uint32_t ROWS[8] = {160, 160, 128, 128, 128, 128, 128, 120};

CudaFunctions* cu;
NvencFunctions* nvf;
CUcontext ctx;
NV_ENCODE_API_FUNCTION_LIST nv{NV_ENCODE_API_FUNCTION_LIST_VER};
CUdeviceptr surfaces[SURFACES];

#define NV(x) do { if (const int nv_ = int(x); nv_) { std::fprintf(stderr, "%s: %d\n", #x, nv_); std::exit(1); } } while (0)

struct Session {
    void* enc = nullptr;
    uint32_t top = 0, rows = H, left = 0, columns = W;
    bool strip = false;
    NV_ENC_PRESET_CONFIG config{};
    NV_ENC_INITIALIZE_PARAMS init{NV_ENC_INITIALIZE_PARAMS_VER};
    NV_ENC_REGISTERED_PTR reg[SURFACES]{};
    std::mutex m;
    std::vector<NV_ENC_OUTPUT_PTR> free;
    struct Pic { NV_ENC_OUTPUT_PTR out; NV_ENC_INPUT_PTR in; };
    std::deque<Pic> with;
    uint32_t n = 0;

    void open() {
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
        op.device = ctx, op.deviceType = NV_ENC_DEVICE_TYPE_CUDA, op.apiVersion = NVENCAPI_VERSION;
        NV(nv.nvEncOpenEncodeSessionEx(&op, &enc));
        config.version = NV_ENC_PRESET_CONFIG_VER, config.presetCfg.version = NV_ENC_CONFIG_VER;
        NV(nv.nvEncGetEncodePresetConfigEx(enc, NV_ENC_CODEC_HEVC_GUID, NV_ENC_PRESET_P1_GUID, NV_ENC_TUNING_INFO_HIGH_QUALITY, &config));
        NV_ENC_CONFIG& c = config.presetCfg;
        c.profileGUID = NV_ENC_HEVC_PROFILE_MAIN10_GUID;
        c.gopLength = 120, c.frameIntervalP = 1;
        c.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CONSTQP;
        c.rcParams.constQP = {21, 21, 21};
        c.rcParams.enableLookahead = 0;
        auto& h = c.encodeCodecConfig.hevcConfig;
        h.idrPeriod = 120, h.repeatSPSPPS = 1, h.chromaFormatIDC = 1;
        h.inputBitDepth = h.outputBitDepth = NV_ENC_BIT_DEPTH_10;
        if (strip) h.enableConstrainedEncoding = h.disableDeblockAcrossSliceBoundary = 1;
        init.encodeGUID = NV_ENC_CODEC_HEVC_GUID, init.presetGUID = NV_ENC_PRESET_P1_GUID, init.tuningInfo = NV_ENC_TUNING_INFO_HIGH_QUALITY;
        init.encodeWidth = init.maxEncodeWidth = init.darWidth = W;
        init.encodeHeight = init.maxEncodeHeight = init.darHeight = rows;
        init.frameRateNum = 60, init.frameRateDen = 1, init.enablePTD = 1, init.encodeConfig = &c;
        if (!strip && std::getenv("SPLIT")) init.splitEncodeMode = NV_ENC_SPLIT_TWO_FORCED_MODE;
        NV(nv.nvEncInitializeEncoder(enc, &init));
        place();
    }
    // Another cell of the surfaces for the same session: a key frame must follow.
    void move(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
        NV_ENC_RECONFIGURE_PARAMS r{NV_ENC_RECONFIGURE_PARAMS_VER};
        init.encodeWidth = init.darWidth = columns = w, init.encodeHeight = init.darHeight = rows = h;
        r.reInitEncodeParams = init, r.resetEncoder = 1, r.forceIDR = 1;
        NV(nv.nvEncReconfigureEncoder(enc, &r));
        left = x, top = y;
    }
    void unplace() {
        for (auto& r : reg)
            if (r) NV(nv.nvEncUnregisterResource(enc, std::exchange(r, nullptr)));
    }
    void place() {
        for (uint32_t i = 0; i < SURFACES; ++i) {
            NV_ENC_REGISTER_RESOURCE r{NV_ENC_REGISTER_RESOURCE_VER};
            r.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_CUDADEVICEPTR;
            r.resourceToRegister = reinterpret_cast<void*>(surfaces[i] + uint64_t(top) * PITCH + 2 * left);
            r.width = columns, r.height = H - top / 2, r.pitch = PITCH;
            r.bufferFormat = NV_ENC_BUFFER_FORMAT_YUV420_10BIT, r.bufferUsage = NV_ENC_INPUT_IMAGE;
            NV(nv.nvEncRegisterResource(enc, &r));
            reg[i] = r.registeredResource;
        }
    }
    void submit(uint32_t surface, bool key) {
        Pic p{};
        {
            std::lock_guard l(m);
            if (!free.empty()) p.out = free.back(), free.pop_back();
        }
        if (!p.out) {
            NV_ENC_CREATE_BITSTREAM_BUFFER b{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
            NV(nv.nvEncCreateBitstreamBuffer(enc, &b));
            p.out = b.bitstreamBuffer;
        }
        NV_ENC_MAP_INPUT_RESOURCE map{NV_ENC_MAP_INPUT_RESOURCE_VER};
        map.registeredResource = reg[surface];
        NV(nv.nvEncMapInputResource(enc, &map));
        p.in = map.mappedResource;
        NV_ENC_PIC_PARAMS q{NV_ENC_PIC_PARAMS_VER};
        q.inputBuffer = p.in, q.bufferFmt = NV_ENC_BUFFER_FORMAT_YUV420_10BIT;
        q.inputWidth = columns, q.inputHeight = rows, q.inputPitch = PITCH;
        q.outputBitstream = p.out, q.pictureStruct = NV_ENC_PIC_STRUCT_FRAME, q.inputTimeStamp = n++;
        if (key) q.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR | NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
        if (strip) q.codecPicParams.hevcPicParams.constrainedFrame = 1;
        NV(nv.nvEncEncodePicture(enc, &q));
        std::lock_guard l(m);
        with.push_back(p);
    }
    void collect() {
        Pic p;
        {
            std::lock_guard l(m);
            p = with.front(), with.pop_front();
        }
        NV_ENC_LOCK_BITSTREAM b{NV_ENC_LOCK_BITSTREAM_VER};
        b.outputBitstream = p.out;
        NV(nv.nvEncLockBitstream(enc, &b));
        NV(nv.nvEncUnlockBitstream(enc, p.out));
        NV(nv.nvEncUnmapInputResource(enc, p.in));
        std::lock_guard l(m);
        free.push_back(p.out);
    }
};

static void close(std::deque<Session>& all) {  // the driver hangs at exit over sessions left open
    for (Session& s : all) {
        s.unplace();
        for (void* b : s.free) nv.nvEncDestroyBitstreamBuffer(s.enc, b);
        nv.nvEncDestroyEncoder(s.enc);
    }
    for (CUdeviceptr p : surfaces) cu->cuMemFree(p);
    cu->cuCtxDestroy(ctx);
}

struct Push {
    Push() { cu->cuCtxPushCurrent(ctx); }
    ~Push() { CUcontext c; cu->cuCtxPopCurrent(&c); }
};

// A stream as the sink runs it: one thread submits, one collects, `window` pictures under way.
struct Stream {
    std::vector<Session*> sessions;  // the whole picture's, then eight strips'
    std::vector<uint32_t> pictures;  // a bit for each session
    uint32_t window = std::getenv("WINDOW") ? uint32_t(std::atoi(std::getenv("WINDOW"))) : 14;
    uint32_t wholes = std::getenv("WHOLES") ? uint32_t(std::atoi(std::getenv("WHOLES"))) : window;  // whole pictures under way
    double ended = 0;
    void run(Clock::time_point t0) {
        std::mutex m;
        std::condition_variable cv;
        std::deque<uint32_t> with;
        std::thread collector([&] {
            Push push;
            for (size_t i = 0; i < pictures.size(); ++i) {
                uint32_t which;
                {
                    std::unique_lock l(m);
                    cv.wait(l, [&] { return !with.empty(); });
                    which = with.front();
                }
                for (size_t s = 0; s < sessions.size(); ++s)
                    if (which >> s & 1) sessions[s]->collect();
                {
                    std::lock_guard l(m);
                    with.pop_front();
                }
                cv.notify_all();
            }
        });
        Push push;
        for (size_t i = 0; i < pictures.size(); ++i) {
            {
                std::unique_lock l(m);
                cv.wait(l, [&] { return with.size() < (pictures[i] & 1 ? wholes : window); });
            }
            const uint32_t which = pictures[i];
            const bool key = !i || ((which & 1) != (pictures[i - 1] & 1));
            const uint32_t all = key && !(which & 1) ? 0x1FE : which;
            for (size_t s = 0; s < sessions.size(); ++s)
                if (all >> s & 1) sessions[s]->submit(uint32_t(i % SURFACES), key);
            {
                std::lock_guard l(m);
                with.push_back(all);
            }
            cv.notify_all();
        }
        collector.join();
        ended = ms(t0);
    }
};

static double both(std::vector<Stream*> s) {
    const auto t = Clock::now();
    std::vector<std::thread> ts;
    for (Stream* x : s) ts.emplace_back([x, t] { x->run(t); });
    for (auto& x : ts) x.join();
    return ms(t);
}

// "w200,k3x400": whole pictures, then pictures of k changed strips, a place that moves down with the stream.
static std::vector<uint32_t> runs(const char* text) {
    std::vector<uint32_t> out;
    std::string s = text;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find(',', at), s.size());
        const std::string one = s.substr(at, end - at);
        if (one[0] == 'w')
            out.insert(out.end(), size_t(std::atoi(one.c_str() + 1)), 1u);
        else {
            const uint32_t k = uint32_t(std::atoi(one.c_str() + 1));
            const uint32_t n = uint32_t(std::atoi(one.c_str() + one.find('x') + 1));
            for (uint32_t i = 0; i < n; ++i) {
                uint32_t bits = 0;
                for (uint32_t j = 0; j < k; ++j) bits |= 2u << ((i / 60 + j) % 8);
                out.push_back(bits);
            }
        }
        at = end + 1;
    }
    return out;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc < 3) return 2;
    if (cuda_load_functions(&cu, nullptr) < 0 || nvenc_load_functions(&nvf, nullptr) < 0) return 1;
    CUdevice d;
    NV(cu->cuInit(0));
    NV(cu->cuDeviceGet(&d, 0));
    NV(cu->cuCtxCreate(&ctx, CU_CTX_SCHED_BLOCKING_SYNC, d));
    NV(nvf->NvEncodeAPICreateInstance(&nv));
    std::vector<uint16_t> pic(size_t(W) * H * 3 / 2);
    for (uint32_t i = 0; i < SURFACES; ++i) {
        for (uint32_t y = 0; y < H * 3 / 2; ++y)
            for (uint32_t x = 0; x < W; ++x)
                pic[size_t(y) * W + x] = uint16_t((y < H ? 200 + ((x + i * 3) / 7 * 13 + y / 5 * 29) % 500 : 512) << 6);
        NV(cu->cuMemAlloc(&surfaces[i], pic.size() * 2));
        NV(cu->cuMemcpyHtoD(surfaces[i], pic.data(), pic.size() * 2));
    }
    const std::string mode = argv[1], order = argv[2];
    std::deque<Session> all;
    std::vector<Session*> first, second;
    uint32_t strips[2] = {0, 0}, tops[2] = {0, 0};
    for (char c : order) {
        const bool cap = c == 'W' || c == 'S', strip = c == 's' || c == 'S';
        Session& s = all.emplace_back();
        if (strip) {
            s.strip = true, s.top = tops[cap], s.rows = ROWS[strips[cap]++ % 8];
            tops[cap] = (tops[cap] + s.rows) % H;
        }
        s.open();
        if (c == 'x') continue;  // takes a place and nothing else
        auto& of = cap ? second : first;
        if (strip) of.push_back(&s);
        else of.insert(of.begin(), &s);
    }
    if (mode == "cells") {  // engines cells s: what a session costs that changes its cell
        const auto held = [] {  // MB of the card, by the driver
            const std::string ask = "nvidia-smi --query-compute-apps=pid,used_memory --format=csv,noheader,nounits | grep ^" + std::to_string(getpid());
            FILE* p = popen(ask.c_str(), "r");
            int pid = 0, mb = 0;
            if (std::fscanf(p, "%d, %d", &pid, &mb) != 2) mb = 0;
            pclose(p);
            return mb;
        };
        const int before = held();
        std::deque<Session> more;
        const auto t = Clock::now();
        for (int i = 0; i < 16; ++i) more.emplace_back().strip = true, more.back().open();
        const double opened = ms(t);
        for (Session& s : more) { Stream x; x.sessions = {&s}; x.pictures.assign(20, 1); both({&x}); }
        const int after = held();
        std::printf("16 sessions of the largest size: %.1f ms and %.1f MB each\n", opened / 16, double(after - before) / 16);
        for (Session& s : more) s.unplace();
        double moved = 0, placed = 0, unplaced = 0;
        int n = 0;
        std::printf("ms a picture of a cell, by its size; by 0.0765 + pixels / 2.09M in brackets\n");
        for (uint32_t w : {256u, 512u, 960u, 1408u, 1920u}) {
            for (uint32_t h : {64u, 128u, 256u, 512u, 1080u}) {
                std::vector<Stream> xs(8);
                for (int i = 0; i < 8; ++i) {
                    Session& s = more[size_t(i)];
                    auto a = Clock::now();
                    s.move(w < W ? 128 : 0, h < H ? 32 : 0, w, h);
                    moved += ms(a), a = Clock::now();
                    s.place();
                    placed += ms(a), ++n;
                    xs[size_t(i)].sessions = {&s}, xs[size_t(i)].pictures.assign(200, 1);
                }
                std::vector<Stream*> ps;
                for (auto& x : xs) ps.push_back(&x);
                both(ps);
                const double took = both(ps);
                std::printf(" %4ux%-4u %.3f (%.3f)", w, h, 2 * took / 1600, .0765 + w * h / 2.09e6);
                const auto a = Clock::now();
                for (int i = 0; i < 8; ++i) more[size_t(i)].unplace();
                unplaced += ms(a);
            }
            std::printf("\n");
        }
        std::printf("a change of cell %.3f ms, a surface's place there %.4f ms, taking it back %.4f ms\n", moved / n, placed / n / SURFACES, unplaced / n / SURFACES);
        for (Session& s : more) {
            for (void* b : s.free) nv.nvEncDestroyBitstreamBuffer(s.enc, b);
            nv.nvEncDestroyEncoder(s.enc);
        }
        close(all);
        return 0;
    }
    if (mode == "pairs") {
        const uint32_t n = argc > 3 ? uint32_t(std::atoi(argv[3])) : 150;
        const auto one = [&](Session* s) { Stream x; x.sessions = {s}; x.pictures.assign(n, 1); return x; };
        std::vector<double> alone;
        for (Session& s : all) {
            Stream x = one(&s);
            both({&x});
            alone.push_back(both({&x}));
        }
        std::printf("alone, ms a picture:");
        for (double a : alone) std::printf(" %.3f", a / n);
        std::printf("\nof both one after another, the share of the time that a pair takes at once (1: one engine, about .5: two)\n");
        for (size_t i = 0; i < all.size(); ++i) {
            for (size_t j = 0; j < all.size(); ++j) {
                if (j <= i) { std::printf("  .  "); continue; }
                Stream a = one(&all[i]), b = one(&all[j]);
                std::printf(" %.2f", both({&a, &b}) / (alone[i] + alone[j]));
            }
            std::printf("  %c\n", order[i]);
        }
        close(all);
        return 0;
    }
    Stream a, b;
    a.sessions = first, b.sessions = second;
    a.pictures = runs(argv[3]), b.pictures = argc > 4 ? runs(argv[4]) : std::vector<uint32_t>{};
    std::vector<double> t, ta, tb;
    for (int i = 0; i < 6; ++i) {
        std::vector<Stream*> s{&a};
        if (!b.pictures.empty()) s.push_back(&b);
        const double x = both(s);
        if (i) t.push_back(x), ta.push_back(a.ended), tb.push_back(b.ended);
    }
    std::ranges::sort(t), std::ranges::sort(ta), std::ranges::sort(tb);
    std::printf("%s | %s | %s: %.1f ms (first stream %.1f, second %.1f)\n", argv[2], argv[3], argc > 4 ? argv[4] : "-", t[2], ta[2], tb[2]);
    close(all);
}
