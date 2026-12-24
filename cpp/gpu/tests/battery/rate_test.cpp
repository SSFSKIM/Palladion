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
#include <utility>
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
    if (testkit::guards(*d)) GTEST_SKIP() << testkit::kGuarded;
    Kernels k(*d);
    auto mix = k.compute(shaders::differential(), "csMix");
    ASSERT_TRUE(mix);
    Loop L(*d, *mix);
    const Shape A;
    const uint32_t frames = framesPerPoint();
    std::printf("[gpu-battery] %s: pipelined rate, %u frames a point (fps; submit us/frame cpu, of it the queue "
                "submission; lock waits on recording threads, us/frame; end-to-delivery us mean/max, held behind an "
                "earlier; hook us mean/max; admissions waited; on a frame's path made/released, pressure frees; Metal "
                "feedback hold us mean/max)\n",
                testkit::executor().c_str(), frames);
    for (uint32_t workers : workerArms())
    for (uint32_t depth : {1u, 2u, 3u, 4u, 6u, 8u}) {
        // The point's own burst: what its frames hold all at once, whatever the device's speed. One burst before the row
        // would not do: a row longer than DeviceOptions::reclaimKeptMs gives back what its first points do not use.
        L.burst(A, depth);
        ASSERT_FALSE(L.failed) << L.why;
        // The warm-up this depth needs: blocks of 2 * depth + 4 frames until one makes no driver object on a frame's
        // path, at most 8. The burst provisioned the point (its frames held at once), and a frame's command sets go back
        // before its slot does, so the first block makes none; a pool that keeps growing never settles and fails here, a
        // bound reached late shows as the frames the warm-up took.
        uint32_t warmed = 0;
        uint64_t lastBlock = ~0ull;
        for (uint32_t block = 0; block < 8 && lastBlock != 0; ++block) {
            testkit::resetDriverCounts();
            L.runWorkers({A}, 2 * depth + 4, depth, workers);
            ASSERT_FALSE(L.failed) << L.why;
            warmed += 2 * depth + 4;
            lastBlock = testkit::driverCounts().onFramePathExceptValidation();
        }
        EXPECT_EQ(lastBlock, 0u) << "depth " << depth << ", workers " << workers << ": the warm-up never settled ("
                                 << warmed << " frames)";
        std::printf("[gpu-battery] %s: workers %u, depth %u: warmed in %u frames\n", testkit::executor().c_str(), workers,
                    depth, warmed);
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
        const auto kind = [](const uint64_t(&by)[testkit::kMemoryKinds], testkit::MemoryKind k) {
            return (unsigned long long)by[size_t(k)];
        };
        std::printf("[gpu-battery] %s: workers %u, depth %u: memory on any thread, made/freed: staging %llu/%llu, ranges "
                    "%llu/%llu, all %llu/%llu\n",
                    testkit::executor().c_str(), workers, depth, kind(in.backendAllocs, testkit::MemoryKind::Staging),
                    kind(in.backendFrees, testkit::MemoryKind::Staging), kind(in.backendAllocs, testkit::MemoryKind::Resident),
                    kind(in.backendFrees, testkit::MemoryKind::Resident), (unsigned long long)in.backendAllocsTotal(),
                    (unsigned long long)in.backendFreesTotal());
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
        const std::string point = "workers " + std::to_string(workers) + ", depth " + std::to_string(depth);
        printSteadyCounts(point.c_str(), c);
        expectSteadyCounts(*d, c, point);
        EXPECT_EQ(r1.pressureFrees, r0.pressureFrees) << "depth " << depth;
        EXPECT_EQ(in.submits, frames) << "depth " << depth;
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The row's untimed pass (synthetic workload, untimed): every arm of the row, on a device with the observer of submission
// ends off and on another with it on, every frame's readback checked against the CPU model, so every arm computed the
// same frames whatever its depth, its recording threads and the observer. Each arm prints its figures beside the
// observer's state: whether the observer moves delivery shows here first, and the timed row (a quiet host) measures it.
// On a trace device the frames are counted, not checked.
TEST(PipelinedRate, EveryArmsFramesAreTheModelsWithTheObserverOffAndOn) {
    const uint32_t frames = framesPerPoint();
    for (const bool observer : {false, true}) {
        DeviceOptions o = testkit::options();
        o.reclaimIdleMs = 2000;
        PLD_GPU_OPEN(d, o);
        if (observer) testkit::observeDeviceEnds(*d);
        Kernels k(*d);
        auto mix = k.compute(shaders::differential(), "csMix");
        ASSERT_TRUE(mix);
        Loop L(*d, *mix);
        FrameCheck check;
        L.check = &check;
        const Shape A;
        const uint64_t words = testkit::runsKernels(*d) ? A.scratchWords : 0;
        L.burst(A, 8);
        ASSERT_FALSE(L.failed) << L.why;
        EXPECT_EQ(check.wrong(words), (std::pair<uint64_t, uint64_t>{0, 8})) << "the burst";
        for (uint32_t workers : workerArms())
        for (uint32_t depth : {1u, 2u, 3u, 4u, 6u, 8u}) {
            testkit::resetInstruments();
            L.runWorkers({A}, frames, depth, workers);
            ASSERT_FALSE(L.failed) << L.why;
            const testkit::Instruments in = testkit::instruments();
            const auto [bad, seen] = check.wrong(words);
            std::printf("[gpu-battery] %s: synthetic workload, untimed: observer %s, workers %u, depth %u: %llu frames "
                        "%s, %llu wrong; end-to-delivery %.1f/%.1f us, %llu held; hooks %.1f/%.1f us\n",
                        testkit::executor().c_str(), observer ? "on" : "off", workers, depth, (unsigned long long)seen,
                        testkit::runsKernels(*d) ? "checked" : "counted (no kernels)", (unsigned long long)bad,
                        in.delivered ? double(in.finishToDeliveryNs) / 1e3 / double(in.delivered) : 0.0,
                        double(in.finishToDeliveryMaxNs) / 1e3, (unsigned long long)in.delayedBehindEarlier,
                        in.hooks ? double(in.hookNs) / 1e3 / double(in.hooks) : 0.0, double(in.hookMaxNs) / 1e3);
            EXPECT_EQ(seen, uint64_t(frames)) << "observer " << observer << ", workers " << workers << ", depth " << depth;
            EXPECT_EQ(bad, 0u) << "observer " << observer << ", workers " << workers << ", depth " << depth;
        }
        EXPECT_TRUE(testkit::noErrors(*d));
    }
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
    // The hold is measured from the host time the device ended each submission, which every backend reports for every
    // delivery on this arm: Vulkan's is the earlier of its observer's stamp and the completion thread's first sight of
    // the end, both no earlier than the device's end, so the hold it shows is a lower bound (far above half the hook).
    // A delivery with no host end would show no hold, and the case fails by name.
    EXPECT_EQ(in.endedOnHost, in.delivered) << "deliveries with no host end time: the hold behind a slow hook is not "
                                               "measured for them";
    EXPECT_GE(in.delayedBehindEarlier, 1u) << "the later submissions ended during the hook";
    EXPECT_GE(in.heldBehindEarlierMaxNs, uint64_t(kHoldMs / 2) * 1000000);
    EXPECT_GE(in.finishToDeliveryMaxNs, in.heldBehindEarlierMaxNs);
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
