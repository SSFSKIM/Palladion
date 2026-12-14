// The on-demand kernel-length probe, v2 (PALLADION_GPU_KERNEL_PROBE=1; never in gpu-battery, which does not set it):
// how long one dispatch may run on this device before the system ends it, against the same work cut into short
// dispatches in one submission. On the mini a single dispatch meant for 0.5 to 1 s was ended with
// MTL4CommandQueueErrorDomain error 1 in 15 to 50 per cent of runs under the debug layer, and KosmicKrisp lost its
// device on the same kernel (2026-12-14, M3's span). v1 calibrated a single dispatch from a short one and undershot
// by about 3.3 times at length (its "500 ms" dispatch ran 150 ms), so it never reached that regime.
//
// v2 calibrates each length at scale: a single dispatch is measured and its iterations rescaled until it reads within
// 15 per cent of the target (at most five rounds; a calibration dispatch the system ends is printed and the length
// keeps its last estimate). Then, for each length (PALLADION_GPU_KERNEL_PROBE_LENGTHS, milliseconds, default
// 200,500,1000), 20 runs of form a (one dispatch) and 20 runs of form b (the same iterations as about 5 ms dispatches
// in one pass of one submission), each length printing one line per form: completed, failed (with the first failure's
// text) and the interval. Where the device reports no timestamps (KosmicKrisp) the interval is wall time from submit
// to the wait's return, and the line says so. A lost device ends the process (the layer's loss rule); the line printed
// before each length says where. It runs under the executor's validation as the process sets it.
#include "flow.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

constexpr uint32_t kThreads = 1u << 16;
constexpr uint32_t kRuns = 20;
constexpr double kChunkMs = 5.0;

bool probeOn() {
    const char* on = std::getenv("PALLADION_GPU_KERNEL_PROBE");
    return on && std::string(on) == "1";
}

std::vector<double> probeLengths() {
    const char* s = std::getenv("PALLADION_GPU_KERNEL_PROBE_LENGTHS");
    std::vector<double> out;
    std::stringstream in(s ? s : "200,500,1000");
    for (std::string x; std::getline(in, x, ',');)
        if (!x.empty()) out.push_back(std::atof(x.c_str()));
    return out;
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
    double ms = 0;  // the GPU interval, or wall time where the device has no timestamps
};
Waited run(Device& d, Pipeline& write, uint32_t iters, uint32_t count, bool wall) {
    Waited r;
    const auto t0 = std::chrono::steady_clock::now();
    const Sub s = submitLoad(d, write, iters, count);
    if (!s.serial) {
        r.what = "not submitted";
        return r;
    }
    try {
        const Completion c = d.wait(s.serial);
        const auto t1 = std::chrono::steady_clock::now();
        r.ok = c.outcome == Outcome::Completed;
        if (!r.ok) r.what = c.what;
        r.ms = wall ? std::chrono::duration<double, std::milli>(t1 - t0).count()
                    : double(c.gpuEndNs - c.gpuStartNs) / 1e6;
    } catch (const SubmissionFailed& e) {
        r.what = e.what();
    }
    return r;
}

void row(const std::string& ex, const char* form, double len, uint32_t dispatches, const std::vector<double>& ms,
         uint32_t completed, uint32_t failed, const std::string& first, bool wall) {
    std::vector<double> v = ms;
    std::sort(v.begin(), v.end());
    const double med = v.empty() ? 0 : v[v.size() / 2];
    std::printf("[kernel-probe] %s form %s %.0f ms (%u dispatch%s): %u runs, completed %u, failed %u; %s median %.2f ms "
                "[%.2f, %.2f]%s%s\n",
                ex.c_str(), form, len, dispatches, dispatches == 1 ? "" : "es", kRuns, completed, failed,
                wall ? "wall time" : "GPU interval", med, v.empty() ? 0 : v.front(), v.empty() ? 0 : v.back(),
                first.empty() ? "" : "; first failure: ", first.c_str());
    std::fflush(stdout);
}

TEST(KernelLimit, Probe) {
    if (!probeOn()) GTEST_SKIP() << "the on-demand kernel-length probe (PALLADION_GPU_KERNEL_PROBE=1)";
    DeviceOptions o = testkit::options();
    o.submissionTiming = true;
    PLD_GPU_OPEN(d, o);
    const std::string ex = testkit::executor();
    if (!testkit::runsKernels(*d)) {
        std::printf("[kernel-probe] %s: skipped: no kernels on this executor\n", ex.c_str());
        GTEST_SKIP() << "no kernels on this executor";
    }
    const bool wall = !d->facts().timestamps;
    testkit::Drained drained(d);
    auto write = d->computePipeline({shaders::basics(), "csWrite", "probe"});
    ASSERT_TRUE(write);
    std::printf("[kernel-probe] %s: %s; intervals are %s\n", ex.c_str(), testkit::validationTag(*d).c_str(),
                wall ? "wall time (the device reports no timestamps)" : "the GPU's timestamps");

    // A first estimate from a dispatch that reads 5 ms or more.
    uint32_t it = 256;
    double ms = 0;
    for (; it <= (1u << 24); it *= 2) {
        const Waited w = run(*d, *write, it, 1, wall);
        ASSERT_TRUE(w.ok) << "a first-estimate dispatch of " << it << " iterations failed: " << w.what;
        ms = w.ms;
        if (ms >= 5.0) break;
    }
    ASSERT_GE(ms, 5.0) << "no dispatch up to " << (1u << 24) << " iterations read 5 ms";
    double perMs = double(it) / ms;
    const uint32_t chunk = std::max<uint32_t>(1, uint32_t(perMs * kChunkMs));
    std::printf("[kernel-probe] %s: first estimate %u iterations in %.3f ms\n", ex.c_str(), it, ms);

    for (const double len : probeLengths()) {
        // Calibrated at scale: one dispatch measured, its iterations rescaled toward the target.
        uint32_t iters = uint32_t(std::min(perMs * len, double(UINT32_MAX)));
        double got = 0;
        for (int round = 0; round < 5; ++round) {
            const Waited w = run(*d, *write, iters, 1, wall);
            if (!w.ok) {
                std::printf("[kernel-probe] %s %.0f ms: calibration round %d at %u iterations failed: %s\n", ex.c_str(),
                            len, round, iters, w.what.c_str());
                break;
            }
            got = w.ms;
            std::printf("[kernel-probe] %s %.0f ms: calibration round %d, %u iterations read %.2f ms\n", ex.c_str(), len,
                        round, iters, got);
            if (got > 0 && std::abs(got - len) <= 0.15 * len) break;
            if (got > 0) iters = uint32_t(std::min(double(iters) * len / got, double(UINT32_MAX)));
        }
        if (got > 0) perMs = double(iters) / std::max(got, 1e-3);
        const uint32_t pieces = std::max<uint32_t>(1, uint32_t(double(iters) / chunk + 0.5));
        std::printf("[kernel-probe] %s %.0f ms: %u iterations a run; form b as %u dispatches of %u; starting %u runs of "
                    "each\n",
                    ex.c_str(), len, iters, pieces, chunk, kRuns);
        std::fflush(stdout);
        for (const char* form : {"a", "b"}) {
            const bool single = std::string(form) == "a";
            uint32_t completed = 0, failed = 0;
            std::string first;
            std::vector<double> got_ms;
            for (uint32_t r = 0; r < kRuns; ++r) {
                const Waited w = run(*d, *write, single ? iters : chunk, single ? 1 : pieces, wall);
                if (w.ok) {
                    ++completed;
                    got_ms.push_back(w.ms);
                } else {
                    ++failed;
                    if (first.empty()) first = w.what;
                }
            }
            row(ex, form, len, single ? 1 : pieces, got_ms, completed, failed, first, wall);
        }
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
