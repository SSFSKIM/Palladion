// The on-demand kernel-length probe (PALLADION_GPU_KERNEL_PROBE=1; never in gpu-battery, which does not set it): how
// long one dispatch, or one submission, may run on this device before the system ends it. On the mini a single
// dispatch of 0.1 to 0.5 s was ended with MTL4CommandQueueErrorDomain error 1 in 15 to 50 per cent of runs under the
// debug layer, and KosmicKrisp lost its device on the same kernel (2026-12-14, M3's span). The probe measures it, per
// form and length, so that a case that must hold a flight pending picks a form that is reliable here, and so that the
// design has the figure (how long any one dispatch may run on an Apple GPU).
//
// One process runs one form (PALLADION_GPU_KERNEL_PROBE_FORM: a, b or c):
//   a  one dispatch of the target length;
//   b  the same work as dispatches of about 5 ms each, in one pass of one submission;
//   c  the same as b, one submission per dispatch, all in flight together.
// For each target length (5, 20, 50, 100, 200, 500 ms) it makes 20 runs and prints one line: completed, failed (with
// the first failure's text) and the GPU interval. A lost device ends the process (the layer's loss rule); the line
// printed before each length says where. It runs under the executor's validation as the process sets it.
#include "flow.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

constexpr uint32_t kThreads = 1u << 16;
constexpr uint32_t kRuns = 20;
constexpr double kChunkMs = 5.0;
const double kLengthsMs[] = {5, 20, 50, 100, 200, 500};

std::string probeForm() {
    const char* on = std::getenv("PALLADION_GPU_KERNEL_PROBE");
    if (!on || std::string(on) != "1") return {};
    const char* f = std::getenv("PALLADION_GPU_KERNEL_PROBE_FORM");
    return f ? std::string(f) : std::string("a");
}

// One submission: `count` dispatches of csWrite at `iters` over a scratch slot of its own, in one pass.
struct Sub {
    std::shared_ptr<Frame> frame;
    std::shared_ptr<Recording> rec;
    Serial serial = 0;
};
Sub submitLoad(Device& d, Pipeline& write, uint32_t iters, uint32_t count) {
    Builder b;
    const uint32_t s = b.scratch(uint64_t(kThreads) * 4);
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    Sub x;
    x.frame = testkit::admit(d, g);
    if (!x.frame) return x;
    x.rec = d.record(x.frame, g);
    List* l = x.rec->list(0);
    PassEncoder* e = l->compute(0);
    if (!e) return x;
    WritePush w;
    w.dst = e->address(0), w.n = kThreads, w.iters = iters;
    for (uint32_t i = 0; i < count; ++i) e->dispatch(&write, &w, sizeof w, kThreads / 64);
    e->end();
    l->end();
    const SegmentRef ref{x.rec, 0};
    x.serial = d.submit({&ref, 1});
    x.frame->release();
    return x;
}

struct Waited {
    bool ok = false;
    std::string what;
    uint64_t gpuStart = 0, gpuEnd = 0;
};
Waited waitFor(Device& d, Serial s) {
    Waited r;
    try {
        const Completion c = d.wait(s);
        r.ok = c.outcome == Outcome::Completed;
        r.gpuStart = c.gpuStartNs, r.gpuEnd = c.gpuEndNs;
        if (!r.ok) r.what = c.what;
    } catch (const SubmissionFailed& e) {
        r.what = e.what();
    }
    return r;
}

TEST(KernelLimit, Probe) {
    const std::string form = probeForm();
    if (form.empty()) GTEST_SKIP() << "the on-demand kernel-length probe (PALLADION_GPU_KERNEL_PROBE=1)";
    ASSERT_TRUE(form == "a" || form == "b" || form == "c") << "PALLADION_GPU_KERNEL_PROBE_FORM is a, b or c";
    DeviceOptions o = testkit::options();
    o.submissionTiming = true;
    PLD_GPU_OPEN(d, o);
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no kernels on this executor";
    if (!d->facts().timestamps) GTEST_SKIP() << "no timestamps";
    testkit::Drained drained(d);
    auto write = d->computePipeline({shaders::basics(), "csWrite", "probe"});
    ASSERT_TRUE(write);
    const std::string ex = testkit::executor();
    std::printf("[kernel-probe] %s form %s: %s\n", ex.c_str(), form.c_str(), testkit::validationTag(*d).c_str());

    // Calibrated: the iterations for one dispatch of about 5 ms, from one that reads 1 ms or more.
    uint32_t it = 256;
    double ms = 0;
    for (; it <= (1u << 24); it *= 2) {
        const Sub s = submitLoad(*d, *write, it, 1);
        ASSERT_NE(s.serial, 0u);
        const Waited w = waitFor(*d, s.serial);
        ASSERT_TRUE(w.ok) << "a calibration dispatch of " << it << " iterations failed: " << w.what;
        ms = double(w.gpuEnd - w.gpuStart) / 1e6;
        if (ms >= 1.0) break;
    }
    ASSERT_GE(ms, 1.0) << "no dispatch up to " << (1u << 24) << " iterations read 1 ms";
    const double perMs = double(it) / ms;
    const uint32_t chunk = uint32_t(perMs * kChunkMs);
    std::printf("[kernel-probe] %s form %s: calibrated %u iterations in %.3f ms; a 5 ms dispatch is %u iterations\n",
                ex.c_str(), form.c_str(), it, ms, chunk);

    for (const double len : kLengthsMs) {
        const uint32_t pieces = std::max<uint32_t>(1, uint32_t(len / kChunkMs + 0.5));
        std::printf("[kernel-probe] %s form %s %.0f ms: starting %u runs\n", ex.c_str(), form.c_str(), len, kRuns);
        uint32_t completed = 0, failed = 0;
        std::string first;
        std::vector<double> gpu;
        for (uint32_t run = 0; run < kRuns; ++run) {
            Waited w;
            if (form == "a" || form == "b") {
                const uint32_t iters = form == "a" ? uint32_t(std::min(perMs * len, double(UINT32_MAX))) : chunk;
                const Sub s = submitLoad(*d, *write, iters, form == "a" ? 1 : pieces);
                ASSERT_NE(s.serial, 0u);
                w = waitFor(*d, s.serial);
            } else {
                std::vector<Serial> serials;
                for (uint32_t p = 0; p < pieces; ++p) {
                    const Sub s = submitLoad(*d, *write, chunk, 1);
                    ASSERT_NE(s.serial, 0u);
                    serials.push_back(s.serial);
                }
                w.ok = true;
                for (const Serial s : serials) {
                    const Waited one = waitFor(*d, s);
                    if (!one.ok && w.ok) w.ok = false, w.what = one.what;
                    if (one.ok && !w.gpuStart) w.gpuStart = one.gpuStart;
                    if (one.ok) w.gpuEnd = std::max(w.gpuEnd, one.gpuEnd);
                }
            }
            if (w.ok) {
                ++completed;
                if (w.gpuEnd > w.gpuStart) gpu.push_back(double(w.gpuEnd - w.gpuStart) / 1e6);
            } else {
                ++failed;
                if (first.empty()) first = w.what;
            }
        }
        std::sort(gpu.begin(), gpu.end());
        const double med = gpu.empty() ? 0 : gpu[gpu.size() / 2];
        std::printf("[kernel-probe] %s form %s %.0f ms (%u dispatch%s): %u runs, completed %u, failed %u; GPU interval "
                    "median %.2f ms [%.2f, %.2f]%s%s\n",
                    ex.c_str(), form.c_str(), len, form == "a" ? 1 : pieces, (form == "a" ? 1 : pieces) == 1 ? "" : "es",
                    kRuns, completed, failed, med, gpu.empty() ? 0 : gpu.front(), gpu.empty() ? 0 : gpu.back(),
                    first.empty() ? "" : "; first failure: ", first.c_str());
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
