// The pipelined-rate row's harness (the plan's M3; P3): at each frames-in-flight point, after a burst and the warm-up
// its shape needs, a timed loop of steady frames; the row prints the fps beside what explains it: the CPU time inside
// submit, the recording threads' waits for a device lock, the delivering thread's delay from a submission's end to its
// delivery (and how often an earlier one's delivery held it), the hooks' time, admissions that waited, Metal's
// feedback hold after the shared event, and the driver calls on a frame's path (made, released) with the frees made
// to relieve pressure, which read zero. The row itself is a timed run on a GPU (PALLADION_GPU_RATE_FRAMES frames a
// point, 64 by default); on a trace device it shows the harness and the zeros, and its fps means nothing.
#include "steady.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

// The recording threads of each arm (PALLADION_GPU_RATE_WORKERS, a comma list; 1 and 4 by default).
std::vector<uint32_t> workerArms() {
    std::vector<uint32_t> out;
    const char* e = std::getenv("PALLADION_GPU_RATE_WORKERS");
    for (const char* p = e ? e : "1,4"; *p;) {
        char* end = nullptr;
        const long n = std::strtol(p, &end, 10);
        if (end == p) break;
        if (n > 0) out.push_back(uint32_t(n));
        p = *end ? end + 1 : end;
    }
    return out.empty() ? std::vector<uint32_t>{1} : out;
}

uint32_t framesPerPoint() {
    const char* e = std::getenv("PALLADION_GPU_RATE_FRAMES");
    const long n = e ? std::strtol(e, nullptr, 10) : 0;
    return n > 0 ? uint32_t(n) : 64;
}

TEST(PipelinedRate, TheRowAtEachDepthAfterABurstWithZeroDriverCallsOnAFramesPath) {
    DeviceOptions o = testkit::options();
    o.reclaimIdleMs = 2000;  // no idle point between the points of the row
    PLD_GPU_OPEN(d, o);
    Kernels k(*d);
    auto mix = k.compute(shaders::differential(), "csMix");
    ASSERT_TRUE(mix);
    Loop L(*d, *mix);
    const Shape A;
    const uint32_t frames = framesPerPoint();
    L.burst(A, 8);
    std::printf("[gpu-battery] %s: pipelined rate, %u frames a point (fps; submit us/frame cpu, of it the queue "
                "submission; lock waits on recording threads, us/frame; end-to-delivery us mean/max, held behind an "
                "earlier; hook us mean/max; admissions waited; on a frame's path made/released, pressure frees; Metal "
                "feedback hold us mean/max)\n",
                testkit::executor().c_str(), frames);
    for (uint32_t workers : workerArms())
    for (uint32_t depth : {1u, 2u, 3u, 4u, 6u, 8u}) {
        L.runWorkers({A}, 2 * depth + 4, depth, workers);  // the warm-up this depth needs
        ASSERT_FALSE(L.failed) << L.why;
        testkit::resetDriverCounts();
        testkit::resetInstruments();
        const testkit::Reclaim r0 = testkit::reclaim(*d);
        const testkit::FeedbackHold h0 = testkit::feedbackHold(*d);
        const auto t0 = std::chrono::steady_clock::now();
        L.runWorkers({A}, frames, depth, workers);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        ASSERT_FALSE(L.failed) << L.why;
        const testkit::DriverCounts c = testkit::driverCounts();
        const testkit::Instruments in = testkit::instruments();
        const testkit::Reclaim r1 = testkit::reclaim(*d);
        const testkit::FeedbackHold h1 = testkit::feedbackHold(*d);
        uint64_t made = 0, released = 0;
        for (auto role : {testkit::Role::Admitting, testkit::Role::Recording, testkit::Role::Committing,
                          testkit::Role::Submitting, testkit::Role::Delivering})
            made += c.made[size_t(role)], released += c.released[size_t(role)] + c.residency[size_t(role)];
        const size_t rec = size_t(testkit::Role::Recording);
        const double per = 1e-3 / frames;  // ns totals to us per frame
        const uint64_t holds = h1.count - h0.count;
        std::printf("[gpu-battery] %s: workers %u, depth %u: %.0f fps; submit %.1f us (queue %.1f); lock waits %llu, %.2f us; "
                    "end-to-delivery %.1f/%.1f us, %llu held %.1f us at most; hooks %.1f/%.1f us; admissions waited %llu; made %llu, "
                    "released %llu, pressure %llu; feedback hold %.1f/%.1f us\n",
                    testkit::executor().c_str(), workers, depth, frames / s, double(in.submitNs) * per,
                    double(in.backendSubmitNs) * per, (unsigned long long)in.lockWaits[rec],
                    double(in.lockWaitNs[rec]) * per,
                    in.delivered ? double(in.finishToDeliveryNs) / 1e3 / double(in.delivered) : 0.0,
                    double(in.finishToDeliveryMaxNs) / 1e3, (unsigned long long)in.delayedBehindEarlier,
                    double(in.heldBehindEarlierMaxNs) / 1e3,
                    in.hooks ? double(in.hookNs) / 1e3 / double(in.hooks) : 0.0, double(in.hookMaxNs) / 1e3,
                    (unsigned long long)in.admissionsWaited, (unsigned long long)made, (unsigned long long)released,
                    (unsigned long long)(r1.pressureFrees - r0.pressureFrees),
                    holds ? double(h1.ns - h0.ns) / 1e3 / double(holds) : 0.0, double(h1.maxNs) / 1e3);
        // The device's lock by role (us/frame waited: admitting, record, the rest of recording, submitting,
        // delivering, reclaiming) and the submitters' lock, from the timed arm; its longest single hold from an
        // instrumented arm of the same frames after it (holds timed: a clock read at each hold, so not the timed arm).
        const auto waited = [&](testkit::Role role) { return double(in.lockWaitNs[size_t(role)]) * per; };
        testkit::resetInstruments();
        testkit::timeLockHolds(true);
        L.runWorkers({A}, frames, depth, workers);
        testkit::timeLockHolds(false);
        ASSERT_FALSE(L.failed) << L.why;
        const testkit::Instruments held = testkit::instruments();
        std::printf("[gpu-battery] %s: workers %u, depth %u: device lock waited us/frame: admitting %.2f, record %.2f, recording %.2f, "
                    "submitting %.2f, delivering %.2f, reclaiming %.2f; submitters' lock %.2f; longest hold %.1f us "
                    "(instrumented arm)\n",
                    testkit::executor().c_str(), workers, depth, waited(testkit::Role::Admitting), double(in.recordLockWaitNs) * per,
                    waited(testkit::Role::Recording), waited(testkit::Role::Submitting), waited(testkit::Role::Delivering),
                    waited(testkit::Role::Reclaiming), double(in.submitLockWaitNs) * per, double(held.lockHoldMaxNs) / 1e3);
        EXPECT_FALSE(in.holdsTimed) << "the timed arm read a clock at every hold";
        EXPECT_GT(held.lockHoldMaxNs, 0u) << "the instrumented arm timed no hold";
        EXPECT_EQ(c.onFramePath(), 0u) << "depth " << depth << ": " << c.describe();
        EXPECT_EQ(r1.pressureFrees, r0.pressureFrees) << "depth " << depth;
        EXPECT_EQ(in.submits, frames) << "depth " << depth;
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Delivery is in serial order (unchanged; P3 measures it): a slow hook on an earlier submission holds the delivery of
// the later ones that have already ended, and the instruments show it (their delay, and the count held behind an
// earlier one).
TEST(PipelinedRate, ALaterSubmissionsDeliveryHeldBehindAnEarlierSlowHookIsMeasured) {
    PLD_GPU_OPEN(d, testkit::options());
    testkit::observeDeviceEnds(*d);  // the instrumented arm: each submission's end on the device, in the host's clock
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    Builder b;
    b.compute({{b.scratch(4096), W, kStageCompute}});
    const PassGraph g = b.build();
    auto one = [&](uint32_t holdMs) {
        auto f = testkit::admit(*d, g);
        auto r = d->record(f, g);
        if (holdMs) r->onSegment([holdMs](SegmentEvent&) { std::this_thread::sleep_for(std::chrono::milliseconds(holdMs)); });
        const Serial s = recordAndSubmit(*d, r, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.dst = e->address(0), w.n = 1024;
            e->dispatch(write.get(), &w, sizeof w, 16);
            e->end();
            return true;
        });
        f->release();
        return s;
    };
    testkit::resetInstruments();
    constexpr uint32_t kHoldMs = 50;
    one(kHoldMs);
    Serial last = 0;
    for (int i = 0; i < 4; ++i) last = one(0);
    EXPECT_EQ(outcomeOf(*d, last), Outcome::Completed);
    const testkit::Instruments in = testkit::instruments();
    std::printf("[gpu-battery] %s: behind a %u ms hook: %llu of %llu deliveries held, %.1f ms at most; end-to-delivery "
                "max %.1f ms\n",
                testkit::executor().c_str(), kHoldMs, (unsigned long long)in.delayedBehindEarlier,
                (unsigned long long)in.delivered, double(in.heldBehindEarlierMaxNs) / 1e6,
                double(in.finishToDeliveryMaxNs) / 1e6);
    // Metal keeps the observer's stamp beside its own end time: how late a wait-only observer's wake is, the order of
    // the lateness Vulkan's observer (whose stamp is the end time there) cannot measure.
    if (auto late = testkit::observerLateness(*d); !late.empty()) {
        std::sort(late.begin(), late.end());
        std::printf("[gpu-battery] %s: the observer's stamp less the device's end, %zu submissions: median %.3f ms, "
                    "max %.3f ms, min %.3f ms\n",
                    testkit::executor().c_str(), late.size(), double(late[late.size() / 2]) / 1e6,
                    double(late.back()) / 1e6, double(late.front()) / 1e6);
    }
    EXPECT_GE(in.hookMaxNs, uint64_t(kHoldMs) * 1000000);
    // The hold is measured from the host time the device ended each submission, which every backend reports on this
    // arm (Vulkan through its observer, whose stamp is its wake time: late by the wake latency, so the hold it shows
    // is a lower bound, far above half the hook). The first submission's stamp may lose the race to the completion
    // thread, which then delivers it with no host end; the later ones end during the hook. A backend that reported
    // none (delivery runs on Vulkan's completion thread, which sees a later submission end only after the hook
    // returns) would show no hold, and the case fails by name.
    if (in.endedOnHost == 0) {
        ADD_FAILURE() << "the backend reported no host end time for " << in.delivered - in.endedOnHost << " of "
                      << in.delivered << " deliveries: the hold behind a slow hook is not measured";
        return;
    }
    EXPECT_GE(in.delayedBehindEarlier, 1u) << "the later submissions ended during the hook";
    EXPECT_GE(in.heldBehindEarlierMaxNs, uint64_t(kHoldMs / 2) * 1000000);
    EXPECT_GE(in.finishToDeliveryMaxNs, in.heldBehindEarlierMaxNs);
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
