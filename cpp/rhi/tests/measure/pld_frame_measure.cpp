// pld-frame-measure: a measurement tool, not a test (no pass or fail on its numbers; ctest does not run it). It times
// frames of the frame entry point (palladion/render/frame/frame.h) and counts the synchronisation the backend records
// for them, to compare synchronisation rules on real frames (K2.d's rule B against the narrower rules).
//
// What it measures. Each registered closed-form fixture (K4.b's registry: S3's and K6's) is rendered through a
// FrameRenderer `--warm` times, then `--reps` times. The device is wrapped so that every encoder carries one GPU
// timestamp right after it begins and one right before it is submitted. A frame's time is the interval between the
// two of its main submission (the frame's own, or the re-render after a pool overflow): GPU time, not the CPU's, and
// not the whole frame. It leaves out the uploads (the frame's uniforms among them), which run in a command buffer
// ahead of the encoder's and complete before the first marker. Rules compared with it are compared on the same
// interval. Validation is off unless `--validation` (which fails when it is not active). The
// SyncCounters are differenced over the measured frames and given per frame. The fixture's frame is then judged as
// K6's runner judges it (a failure exits 1).
//
//   pld-frame-measure [--backend vulkan|metal] [--reps N] [--warm W] [--validation] [--no-timestamps]
//                     [--pipelined SLOTS] [NAME...]
//
// One line per fixture, `MEAS <name> key=value ...`: steps, 3D steps, overlay steps, renders, nodes, bands;
// gpu_submit_med, gpu_submit_min, gpu_submit_max (ns over the measured frames, "na" without usable timestamps, as on
// KosmicKrisp); per frame passes, barriers, full, mem, exec, transitions, layout_barriers ("na" on a tree whose
// SyncCounters lacks it), waits, host; gpu_submit_all (every frame's ns, or "na"). Then
// `DONE <fixtures>, <failed> failed, <errors> backend errors`.
//
// --no-timestamps writes none (the gpu_submit fields read "na"). --pipelined SLOTS times the wall clock instead: the
// frames run SLOTS in flight (FrameOptions::slots), each submitted before the oldest is finished, and the line adds
// wall_ms_per_frame over the measured frames. Rendering with and without timestamps there shows what writing them
// costs a frame.
//
// To compare rules, build it in each tree and alternate runs under the measurement lock at a quiet moment (`flock
// ~/locks/measure build/release/bin/pld-frame-measure f12` on the L4), recording the load beside each run; compare the
// median of gpu_submit_med over runs against the spread between repeated runs of one rule. Frame times can be bimodal
// (f12 on the L4: about 4.2 and 5.0 ms, independent of the rule), so judge within a mode or over enough frames.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "closedform_render.h"

namespace rhi = palladion::rhi;
namespace cf = palladion::reference::closedform;
namespace fr = palladion::render::frame;

namespace {

// Forwards everything to the real device; brackets every encoder with GPU timestamps and keeps the last submission.
class Timed final : public rhi::Device {
public:
    explicit Timed(std::unique_ptr<rhi::Device> d) : d_(std::move(d)) {}
    rhi::SubmitSerial last = 0;
    bool stamp = true;  // brackets each encoder with timestamps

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
        if (e && stamp) e->writeTimestamp();  // none on a copy-queue encoder (rhi.h)
        return e;
    }
    rhi::SubmitSerial submit(rhi::CommandEncoder* e) override {
        if (e && stamp) e->writeTimestamp();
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
                         "[--no-timestamps] [--pipelined SLOTS] [NAME...]\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    int reps = 20, warm = 3, pipelined = 0;
    bool validation = false, stamp = true;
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
        } else if (a == "--validation") {
            validation = true;
        } else if (a == "--no-timestamps") {
            stamp = false;
        } else if (a == "--pipelined" && i + 1 < argc) {
            pipelined = std::atoi(argv[++i]);
            if (pipelined < 1) return usage();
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
    if (reps < 1 || warm < 0) return usage();
    rhi::DeviceOptions o;
    o.validation = validation;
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
    dev.stamp = stamp;
    std::printf("device %s, timestamps %d, copy queue %d, validation %d\n", dev.caps().adapter.c_str(),
                int(dev.caps().timestamps), int(dev.caps().copyQueue), int(dev.caps().validation));
    const std::vector<cf::Result> results = cf::run(
        [&](const cf::RenderInput& in) {
            fr::FrameOptions fo;
            fo.worker_threads = 4;  // as K6's runner renders them (closedform_render.cpp)
            if (pipelined) fo.slots = uint32_t(pipelined);
            fr::FrameRenderer r(dev, fr::testing::resolve(in.preset, dev.caps()), fo);
            const auto& resources = in.resources;
            fr::FrameInput fi;
            fi.snapshot = in.snapshot;
            fi.resources = [&resources](const palladion::ir::Hash& h) -> std::span<const std::uint8_t> {
                auto it = resources.find(h);
                return it == resources.end() ? std::span<const std::uint8_t>()
                                             : std::span<const std::uint8_t>(it->second);
            };
            fi.entity = true;
            fr::FrameOutput out;
            for (int w = 0; w < warm; ++w) out = r.render(fi);
            double wallMs = 0;
            if (pipelined) {
                std::deque<fr::Ticket> inFlight;
                const auto t0 = std::chrono::steady_clock::now();
                for (int i = 0; i < reps; ++i) {
                    if (int(inFlight.size()) == pipelined) {
                        out = r.finish(inFlight.front());
                        inFlight.pop_front();
                    }
                    inFlight.push_back(r.submit(fi));
                }
                while (!inFlight.empty()) {
                    out = r.finish(inFlight.front());
                    inFlight.pop_front();
                }
                wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() /
                         reps;
            }
            std::vector<unsigned long long> ns;
            bool timed = dev.caps().timestamps && dev.stamp;
            const rhi::SyncCounters k0 = dev.syncCounters();
            for (int i = 0; i < reps; ++i) {
                out = r.render(fi);
                uint64_t t[2] = {};
                timed = timed && dev.readTimestamps(dev.last, t);
                ns.push_back(t[1] - t[0]);
            }
            const rhi::SyncCounters k1 = dev.syncCounters();
            std::vector<unsigned long long> sorted = ns;
            std::sort(sorted.begin(), sorted.end());
            auto ts = [timed](unsigned long long v) { return timed ? std::to_string(v) : std::string("na"); };
            const double n = double(reps);
            std::printf("MEAS %s steps=%u steps3d=%u overlay=%u renders=%u nodes=%llu bands=%u gpu_submit_med=%s "
                        "gpu_submit_min=%s gpu_submit_max=%s passes=%.1f barriers=%.1f full=%.1f mem=%.1f "
                        "exec=%.1f transitions=%.1f layout_barriers=%s waits=%.1f host=%.1f gpu_submit_all=",
                        in.name.c_str(), out.stats.steps, out.stats.steps_3d, out.stats.overlay_steps,
                        out.stats.renders, (unsigned long long)out.stats.nodes, out.stats.bands,
                        ts(sorted[sorted.size() / 2]).c_str(), ts(sorted.front()).c_str(), ts(sorted.back()).c_str(),
                        (k1.passes - k0.passes) / n,
                        (k1.barriers - k0.barriers) / n, (k1.fullBarriers - k0.fullBarriers) / n,
                        (k1.memoryDependencies - k0.memoryDependencies) / n,
                        (k1.executionDependencies - k0.executionDependencies) / n,
                        (k1.layoutTransitions - k0.layoutTransitions) / n,
                        layoutBarriersPerFrame(k0, k1, n).c_str(), (k1.queueWaits - k0.queueWaits) / n,
                        (k1.hostBarriers - k0.hostBarriers) / n);
            for (size_t i = 0; i < ns.size(); ++i) std::printf("%s%s", i ? "," : "", ts(ns[i]).c_str());
            if (pipelined) std::printf(" slots=%d wall_ms_per_frame=%.3f", pipelined, wallMs);
            std::printf("\n");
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
