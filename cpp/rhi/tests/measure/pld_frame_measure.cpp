// pld-frame-measure: a measurement tool, not a test (no pass or fail on its numbers; ctest does not run it). It times
// frames of the frame entry point (palladion/render/frame/frame.h) and counts the synchronisation the backend records
// for them, to compare synchronisation rules on real frames (K2.d's rule B against the narrower rules).
//
// What it measures. Each registered closed-form fixture (K4.b's registry: S3's and K6's) is rendered through a
// FrameRenderer `--warm` times, then `--reps` times. The device is wrapped so that every encoder carries one GPU
// timestamp right after it begins and one right before it is submitted. A frame's time is the interval between the
// two of its main submission (the frame's own, or the re-render after a pool overflow): GPU time, not the CPU's, and
// not the whole frame. On Vulkan it leaves out the uploads (the frame's uniforms among them), which run in a command
// buffer prepended to the submission; on Metal, work may begin before the first marker. Rules compared with it are
// compared on the same interval. Validation is off unless `--validation` (which fails when it is not active). The
// SyncCounters are differenced over the measured frames and given per frame. The fixture's frame is then judged as
// K6's runner judges it (a failure exits 1).
//
//   pld-frame-measure [--backend vulkan|metal] [--reps N] [--warm W] [--validation] [--no-copy-queue] [--slots N]
//                     [--readback] [--size WxH] [NAME...]
//
// The copy queue's speed (K2.e): the device has its copy queue where it can (DeviceOptions::copyQueue, on by default);
// `--no-copy-queue` runs Queue::Copy encoders on the main queue. `--slots N` renders with N frames in flight
// (FrameOptions::slots; without it, one frame at a time on the preset's slots, as before). `--readback` reads each
// finished frame back as a sink would: its target and entity buffer copied on a Queue::Copy encoder into the slot's
// readback buffers, which the host copies out before the slot's next readback; the frames' tickets are finished in
// order, `slots` behind. `--size` renders at another output size (the preset's output_width and output_height); the
// fixture is then judged on a separate render at its own size. Every run adds wall_us_per_frame (host wall clock
// over the measured frames, from the first submission to the last frame finished and, with --readback, copied out).
//
// One line per fixture, `MEAS <name> key=value ...`: steps, 3D steps, overlay steps, renders, nodes, bands;
// gpu_submit_med, gpu_submit_min, gpu_submit_max (ns over the measured frames, "na" without usable timestamps, as on
// KosmicKrisp); per frame passes, barriers, full, mem, exec, transitions, layout_barriers ("na" on a tree whose
// SyncCounters lacks it), waits, host; gpu_submit_all (every frame's ns, or "na"). Then
// `DONE <fixtures>, <failed> failed, <errors> backend errors`.
//
// To compare rules, build it in each tree and alternate runs under the measurement lock at a quiet moment (`flock
// ~/locks/measure build/release/bin/pld-frame-measure f12` on the L4), recording the load beside each run; compare the
// median of gpu_submit_med over runs against the spread between repeated runs of one rule. Frame times can be bimodal
// (f12 on the L4: about 4.2 and 5.0 ms, independent of the rule), so judge within a mode or over enough frames.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "closedform_render.h"
#include "palladion/ir/schema.h"

namespace rhi = palladion::rhi;
namespace cf = palladion::reference::closedform;
namespace fr = palladion::render::frame;

namespace {

// Forwards everything to the real device; brackets every encoder with GPU timestamps and keeps the last submission.
class Timed final : public rhi::Device {
public:
    explicit Timed(std::unique_ptr<rhi::Device> d) : d_(std::move(d)) {}
    rhi::SubmitSerial last = 0;  // the last main-queue submission

    const rhi::Caps& caps() const override { return d_->caps(); }
    rhi::Texture* createTexture(const rhi::TextureDesc& x) override { return d_->createTexture(x); }
    rhi::Texture* createTextureView(rhi::Texture* t, const rhi::TextureViewDesc& x) override {
        return d_->createTextureView(t, x);
    }
    rhi::Texture* importTexture(const rhi::TextureDesc& x, const rhi::ExternalImage& e) override {
        return d_->importTexture(x, e);
    }
    rhi::Buffer* createBuffer(const rhi::BufferDesc& x) override { return d_->createBuffer(x); }
    rhi::ExportedMemory exportMemory(rhi::Buffer* b) override { return d_->exportMemory(b); }
    int exportTimeline() override { return d_->exportTimeline(); }
    rhi::Sampler* createSampler(const rhi::SamplerDesc& x) override { return d_->createSampler(x); }
    rhi::BindGroupLayout* createBindGroupLayout(const rhi::BindGroupLayoutDesc& x) override {
        return d_->createBindGroupLayout(x);
    }
    rhi::BindGroup* createBindGroup(const rhi::BindGroupDesc& x) override { return d_->createBindGroup(x); }
    rhi::ShaderModule* createShaderModule(const rhi::ShaderModuleDesc& x) override { return d_->createShaderModule(x); }
    rhi::RenderPipeline* createRenderPipeline(const rhi::RenderPipelineDesc& x) override {
        return d_->createRenderPipeline(x);
    }
    rhi::ComputePipeline* createComputePipeline(const rhi::ComputePipelineDesc& x) override {
        return d_->createComputePipeline(x);
    }
    void destroy(rhi::Texture* x) override { d_->destroy(x); }
    void destroy(rhi::Buffer* x) override { d_->destroy(x); }
    void destroy(rhi::Sampler* x) override { d_->destroy(x); }
    void destroy(rhi::BindGroupLayout* x) override { d_->destroy(x); }
    void destroy(rhi::BindGroup* x) override { d_->destroy(x); }
    void destroy(rhi::ShaderModule* x) override { d_->destroy(x); }
    void destroy(rhi::RenderPipeline* x) override { d_->destroy(x); }
    void destroy(rhi::ComputePipeline* x) override { d_->destroy(x); }
    void writeBuffer(rhi::Buffer* b, uint64_t offset, const void* data, uint64_t size) override {
        d_->writeBuffer(b, offset, data, size);
    }
    void writeTexture(rhi::Texture* t, const void* data, uint32_t bytesPerRow) override {
        d_->writeTexture(t, data, bytesPerRow);
    }
    rhi::CommandEncoder* beginCommands(rhi::Queue q) override {
        rhi::CommandEncoder* e = d_->beginCommands(q);
        copy_ = q == rhi::Queue::Copy;
        if (e && !copy_) e->writeTimestamp();  // none on a copy-queue encoder (rhi.h)
        return e;
    }
    rhi::SubmitSerial submit(rhi::CommandEncoder* e) override {
        if (copy_) return d_->submit(e);
        if (e) e->writeTimestamp();
        return last = d_->submit(e);
    }
    bool completed(rhi::SubmitSerial s) override { return d_->completed(s); }
    void wait(rhi::SubmitSerial s) override { d_->wait(s); }
    void notifyCompleted(rhi::SubmitSerial s, std::function<void()> fn) override {
        d_->notifyCompleted(s, std::move(fn));
    }
    const void* mapRead(rhi::Buffer* b) override { return d_->mapRead(b); }
    bool readTimestamps(rhi::SubmitSerial s, std::span<uint64_t> ns) override { return d_->readTimestamps(s, ns); }
    uint32_t errorCount() override { return d_->errorCount(); }
    rhi::SyncCounters syncCounters() const override { return d_->syncCounters(); }
    rhi::PipelineCacheStats pipelineCacheStats() const override { return d_->pipelineCacheStats(); }

private:
    std::unique_ptr<rhi::Device> d_;
    bool copy_ = false;  // the encoder being recorded is a Queue::Copy one
};

// The preset with another output size.
std::vector<std::uint8_t> resized(std::span<const std::uint8_t> bytes, uint32_t width, uint32_t height) {
    namespace S = palladion::schema;
    S::PresetT p;
    flatbuffers::GetRoot<S::Preset>(bytes.data())->UnPackTo(&p);
    if (!p.settings) p.settings = std::make_unique<S::PresetSettingsT>();
    p.settings->output_width = width, p.settings->output_height = height;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::Preset::Pack(b, &p));
    return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}

// A sink's readback of one slot: the target and entity buffer copied on a Queue::Copy encoder, then copied out by
// the host once that submission completed.
struct Readback {
    rhi::Buffer* rgba = nullptr;
    rhi::Buffer* entity = nullptr;
    rhi::SubmitSerial serial = 0;
};

// SyncCounters::layoutBarriers where the tree has it (K2.d's rule B), so the tool also builds on the other rules'.
template <class K>
std::string layoutBarriersPerFrame(const K& k0, const K& k1, double frames) {
    if constexpr (requires { k0.layoutBarriers; })
        return std::to_string(double(k1.layoutBarriers - k0.layoutBarriers) / frames);
    else
        return "na";
}

int usage() {
    std::fprintf(stderr, "usage: pld-frame-measure [--backend vulkan|metal] [--reps N] [--warm W] [--validation] "
                         "[--no-copy-queue] [--slots N] [--readback] [--size WxH] [NAME...]\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    int reps = 20, warm = 3, slots = 0;
    bool validation = false, copyQueue = rhi::DeviceOptions{}.copyQueue, readback = false;
    uint32_t width = 0, height = 0;
#ifdef __APPLE__
    rhi::Backend backend = rhi::Backend::Metal;
#else
    rhi::Backend backend = rhi::Backend::Vulkan;
#endif
    std::vector<std::string> names;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--reps" && i + 1 < argc) {
            reps = std::atoi(argv[++i]);
        } else if (a == "--warm" && i + 1 < argc) {
            warm = std::atoi(argv[++i]);
        } else if (a == "--slots" && i + 1 < argc) {
            slots = std::atoi(argv[++i]);
        } else if (a == "--size" && i + 1 < argc) {
            if (std::sscanf(argv[++i], "%ux%u", &width, &height) != 2 || !width || !height) return usage();
        } else if (a == "--validation") {
            validation = true;
        } else if (a == "--no-copy-queue") {
            copyQueue = false;
        } else if (a == "--readback") {
            readback = true;
        } else if (a == "--backend" && i + 1 < argc) {
            const std::string b = argv[++i];
            if (b == "vulkan") backend = rhi::Backend::Vulkan;
            else if (b == "metal") backend = rhi::Backend::Metal;
            else return usage();
        } else if (a.rfind("--", 0) == 0) {
            return usage();
        } else {
            names.push_back(a);
        }
    }
    if (reps < 1 || warm < 0 || slots < 0) return usage();
    rhi::DeviceOptions o;
    o.validation = validation;
    o.copyQueue = copyQueue;
    uint32_t errors = 0;
    o.onError = [&errors](const char* m) {
        if (errors++ < 20) std::fprintf(stderr, "backend error: %s\n", m);
    };
    std::unique_ptr<rhi::Device> real = rhi::createDevice(backend, o);
    if (!real) {
        std::fprintf(stderr, "no %s device\n", rhi::backendName(backend));
        return 2;
    }
    if (validation && !real->caps().validation) {
        std::fprintf(stderr, "validation is not active on the %s device\n", rhi::backendName(backend));
        return 2;
    }
    Timed dev(std::move(real));
    std::printf("device %s, timestamps %d, copy queue %d, validation %d, slots %d, readback %d\n",
                dev.caps().adapter.c_str(), int(dev.caps().timestamps), int(dev.caps().copyQueue),
                int(dev.caps().validation), slots, int(readback));
    const std::vector<cf::Result> results = cf::run(
        [&](const cf::RenderInput& in) {
            fr::FrameOptions fo;
            fo.worker_threads = 4;  // as K6's runner renders them (closedform_render.cpp)
            fo.slots = uint32_t(slots);
            std::vector<std::uint8_t> preset(in.preset.begin(), in.preset.end());
            if (width) preset = resized(preset, width, height);
            fr::FrameRenderer r(dev, fr::testing::resolve(preset, dev.caps()), fo);
            const auto& resources = in.resources;
            fr::FrameInput fi;
            fi.snapshot = in.snapshot;
            fi.resources = [&resources](const palladion::ir::Hash& h) -> std::span<const std::uint8_t> {
                auto it = resources.find(h);
                return it == resources.end() ? std::span<const std::uint8_t>()
                                             : std::span<const std::uint8_t>(it->second);
            };
            fi.entity = true;
            // The sink: per slot, readback buffers, refilled once the host has copied the last frame out of them.
            const uint32_t row = (r.width() * 4 + 255) / 256 * 256;
            const uint64_t rgbaBytes = uint64_t(row) * r.height(), entityBytes = uint64_t(r.width()) * r.height() * 4;
            // Frames in flight: `--slots`, else one at a time (on the preset's slots).
            const size_t inFlight = slots ? size_t(slots) : 1;
            std::vector<Readback> rb(readback ? r.slots() : 0);
            for (Readback& b : rb) {
                b.rgba = dev.createBuffer({rgbaBytes, rhi::kBufReadback | rhi::kBufCopyDst, "measure.read.rgba"});
                b.entity = dev.createBuffer({entityBytes, rhi::kBufReadback | rhi::kBufCopyDst, "measure.read.entity"});
            }
            std::vector<std::uint8_t> sink(readback ? rgbaBytes + entityBytes : 0);
            auto drain = [&](Readback& b) {
                if (!b.serial) return;
                dev.wait(b.serial);
                std::memcpy(sink.data(), dev.mapRead(b.rgba), rgbaBytes);
                std::memcpy(sink.data() + rgbaBytes, dev.mapRead(b.entity), entityBytes);
                b.serial = 0;
            };
            std::deque<std::pair<fr::Ticket, rhi::SubmitSerial>> pending;  // submitted, not finished
            fr::FrameOutput out;
            // The measured frames' GPU times, read as each finishes (the backend keeps a submission's timestamps only
            // until 256 later ones have completed).
            std::vector<unsigned long long> ns;
            bool timed = dev.caps().timestamps;
            // Finishes the oldest frame, reads its main submission's timestamps when measured, and starts its
            // readback.
            auto finishOldest = [&](bool measured) {
                auto [ticket, serial] = pending.front();
                pending.pop_front();
                out = r.finish(ticket);
                if (out.stats.renders > 1) serial = dev.last;  // the re-render after a pool overflow
                if (measured) {
                    uint64_t t[2] = {};  // complete: finish waited for the frame
                    timed = timed && dev.readTimestamps(serial, t);
                    ns.push_back(t[1] - t[0]);
                }
                if (readback) {
                    Readback& b = rb[ticket.slot];
                    drain(b);
                    rhi::CommandEncoder* e = dev.beginCommands(rhi::Queue::Copy);
                    e->copyTextureToBuffer(out.target, b.rgba, 0, row);
                    if (out.entity) e->copyBufferToBuffer(out.entity, 0, b.entity, 0, entityBytes);
                    b.serial = dev.submit(e);
                }
            };
            auto settle = [&](bool measured) {
                while (!pending.empty()) finishOldest(measured);
                for (Readback& b : rb) drain(b);
            };
            for (int w = 0; w < warm; ++w) {
                if (pending.size() == inFlight) finishOldest(false);
                pending.push_back({r.submit(fi), 0});
                pending.back().second = dev.last;
            }
            settle(false);
            const rhi::SyncCounters k0 = dev.syncCounters();
            const auto started = std::chrono::steady_clock::now();
            for (int i = 0; i < reps; ++i) {
                if (pending.size() == inFlight) finishOldest(true);
                pending.push_back({r.submit(fi), 0});
                pending.back().second = dev.last;
            }
            settle(true);
            const double wallUs =
                std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - started).count() / reps;
            const rhi::SyncCounters k1 = dev.syncCounters();
            for (Readback& b : rb) dev.destroy(b.rgba), dev.destroy(b.entity);
            std::vector<unsigned long long> sorted = ns;
            std::sort(sorted.begin(), sorted.end());
            auto ts = [timed](unsigned long long v) { return timed ? std::to_string(v) : std::string("na"); };
            const double n = double(reps);
            std::printf("MEAS %s steps=%u steps3d=%u overlay=%u renders=%u nodes=%llu bands=%u size=%ux%u slots=%d "
                        "readback=%d copy_queue=%d wall_us_per_frame=%.1f gpu_submit_med=%s gpu_submit_min=%s "
                        "gpu_submit_max=%s passes=%.1f barriers=%.1f full=%.1f mem=%.1f exec=%.1f transitions=%.1f "
                        "layout_barriers=%s waits=%.1f host=%.1f gpu_submit_all=",
                        in.name.c_str(), out.stats.steps, out.stats.steps_3d, out.stats.overlay_steps,
                        out.stats.renders, (unsigned long long)out.stats.nodes, out.stats.bands, r.width(),
                        r.height(), slots, int(readback), int(dev.caps().copyQueue), wallUs,
                        ts(sorted[sorted.size() / 2]).c_str(), ts(sorted.front()).c_str(), ts(sorted.back()).c_str(),
                        (k1.passes - k0.passes) / n,
                        (k1.barriers - k0.barriers) / n, (k1.fullBarriers - k0.fullBarriers) / n,
                        (k1.memoryDependencies - k0.memoryDependencies) / n,
                        (k1.executionDependencies - k0.executionDependencies) / n,
                        (k1.layoutTransitions - k0.layoutTransitions) / n,
                        layoutBarriersPerFrame(k0, k1, n).c_str(), (k1.queueWaits - k0.queueWaits) / n,
                        (k1.hostBarriers - k0.hostBarriers) / n);
            for (size_t i = 0; i < ns.size(); ++i) std::printf("%s%s", i ? "," : "", ts(ns[i]).c_str());
            std::printf("\n");
            if (width) return fr::testing::render(dev, in);  // judged at the fixture's own size
            fr::CpuFrame f = r.read(out);
            cf::Rendered rendered;
            rendered.width = f.width;
            rendered.height = f.height;
            rendered.rgba8 = std::move(f.rgba8);
            rendered.entity = std::move(f.entity);
            return rendered;
        },
        names);
    int failed = 0;
    for (const cf::Result& r : results) {
        if (!r.pass) std::fprintf(stderr, "%s: FAIL %s\n", r.name.c_str(), r.error.c_str());
        failed += !r.pass;
    }
    errors = std::max(errors, dev.errorCount());
    std::printf("DONE %zu fixtures, %d failed, %u backend errors\n", results.size(), failed, errors);
    return failed || errors ? 1 : 0;
}
