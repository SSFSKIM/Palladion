// A steady frame frees nothing and creates nothing (the plan's NX3 Budget, binding; M3's test; residue 39). Every
// backend call that makes, frees or destroys a driver object or device memory, or changes Metal's residency set, is
// counted by its class and the calling thread's role; Metal under its API validation layer makes one argument table for
// each encoder by design, which is counted as its own class and asserted equal to the encoders (steady.h). After a
// burst and the warm-up its shapes need, a pipelined loop whose every frame carries a staged upload and a texture slot
// reads zero of each on the admitting, recording, committing, submitting and delivering threads, and zero frees made to
// relieve pressure; after the idle point the pools read back at their bound. A second arm alternates two frame shapes,
// whose images share ranges of the frame pool's chunks, and reads zero once both are warm.
#include "steady.h"

#include <chrono>
#include <thread>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kDepth = 3;  // frames in flight in the pipelined loop
constexpr uint64_t kFloor = uint64_t(16) << 20;

// The idle point: the reclaim step has run since `runs` with no frame in flight. False after 10 s.
bool reclaimedSince(Device& d, uint64_t runs) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < until) {
        const testkit::Reclaim r = testkit::reclaim(d);
        if (r.runs > runs && r.framesInFlight == 0 && r.retired == 0) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

void report(const char* arm, const testkit::DriverCounts& c, const testkit::Reclaim& r) {
    std::printf("[gpu-battery] %s: %s: on a frame's path %llu driver calls (%s); %llu pressure frees; %llu images kept, "
                "staging %.1f MB held\n",
                testkit::executor().c_str(), arm, (unsigned long long)c.onFramePath(), c.describe().c_str(),
                (unsigned long long)r.pressureFrees, (unsigned long long)r.keptImages, double(r.stagingBytes) / 1e6);
}

DeviceOptions steadyOptions() {
    DeviceOptions o = testkit::options();
    o.reclaimIdleMs = 300;  // the idle point after the held frame's release comes due within the test's patience
    return o;
}

TEST(SteadyFrame, APipelinedLoopAfterABurstFreesAndCreatesNothingOnAFramesPath) {
    PLD_GPU_OPEN(d, steadyOptions());
    if (testkit::guards(*d)) GTEST_SKIP() << testkit::kGuarded;
    Kernels k(*d);
    auto mix = k.compute(shaders::differential(), "csMix");
    ASSERT_TRUE(mix);
    Loop L(*d, *mix);
    const Shape A;
    std::shared_ptr<Frame> open = holdOpen(*d);  // no idle point before the loop's counts are read (flow.h)
    ASSERT_TRUE(open);
    L.burst(A, 8);
    L.run({A}, 8, kDepth);  // the warm-up
    ASSERT_FALSE(L.failed) << L.why;

    testkit::resetDriverCounts();
    const testkit::Reclaim before = testkit::reclaim(*d);
    L.run({A}, 64, kDepth);
    ASSERT_FALSE(L.failed) << L.why;
    const testkit::DriverCounts c = testkit::driverCounts();
    const testkit::Reclaim after = testkit::reclaim(*d);
    report("one shape", c, after);
    printSteadyCounts("one shape", c);
    expectSteadyCounts(*d, c, "one shape");
    EXPECT_EQ(after.pressureFrees, before.pressureFrees) << "frees made to relieve pressure in the steady loop";

    // The idle point: the pools read back at their bound.
    open->release();
    open.reset();
    ASSERT_TRUE(reclaimedSince(*d, after.runs)) << "the reclaim step did not run at the idle point";
    const testkit::FramePool p = testkit::framePool(*d);
    const testkit::Reclaim idle = testkit::reclaim(*d);
    EXPECT_LE(p.idleBytes, kFloor) << "the frame pool after the idle point";
    EXPECT_EQ(p.bytes, p.idleBytes) << "no frame holds a chunk";
    EXPECT_LE(idle.stagingIdleBytes, kFloor) << "the staging pool after the idle point";
    EXPECT_EQ(idle.stagingBytes, idle.stagingIdleBytes) << "no copy holds staging memory";

    // Between two idle points, every validation table and every validation command buffer made is released (Metal
    // under its validation; zero elsewhere): none is kept or leaked. It rests on a list being destroyed when its submission's recording goes,
    // after its delivery, so ~MtlList lets go of each list's last table before the idle point; a list kept alive past
    // it holding a table would read here as a table unreleased, which is not a leak.
    testkit::resetDriverCounts();
    L.run({A}, 8, kDepth);
    ASSERT_FALSE(L.failed) << L.why;
    ASSERT_TRUE(reclaimedSince(*d, idle.runs)) << "the reclaim step did not run at the second idle point";
    const testkit::DriverCounts v = testkit::driverCounts();
    const size_t vt = size_t(testkit::DriverClass::ValidationArgumentTable);
    const size_t vc = size_t(testkit::DriverClass::ValidationCommandBuffer);
    uint64_t made = 0, released = 0, encoders = 0, cmdMade = 0, cmdReleased = 0;
    for (size_t r = 0; r < testkit::kRoles; ++r) {
        made += v.madeOf[vt][r], released += v.releasedOf[vt][r], encoders += v.encoders[r];
        cmdMade += v.madeOf[vc][r], cmdReleased += v.releasedOf[vc][r];
    }
    std::printf("[gpu-battery] %s: between two idle points: validation argument tables made %llu, released %llu; "
                "encoders %llu; validation command buffers made %llu, released %llu\n",
                testkit::executor().c_str(), (unsigned long long)made, (unsigned long long)released,
                (unsigned long long)encoders, (unsigned long long)cmdMade, (unsigned long long)cmdReleased);
    EXPECT_EQ(released, made) << v.describe();
    EXPECT_EQ(cmdReleased, cmdMade) << v.describe();
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(SteadyFrame, TwoAlternatingShapesFreeAndCreateNothingOnceBothAreWarm) {
    PLD_GPU_OPEN(d, steadyOptions());
    if (testkit::guards(*d)) GTEST_SKIP() << testkit::kGuarded;
    Kernels k(*d);
    auto mix = k.compute(shaders::differential(), "csMix");
    ASSERT_TRUE(mix);
    Loop L(*d, *mix);
    Shape A, B;
    B.format = Format::RGBA8Unorm, B.width = 96, B.height = 40, B.scratchWords = kN / 2;
    const std::shared_ptr<Frame> open = holdOpen(*d);  // no idle point while the counts are made and read (flow.h)
    ASSERT_TRUE(open);
    L.burst(A, 4);
    L.burst(B, 4);
    L.run({A, B}, 12, kDepth);  // both warm
    ASSERT_FALSE(L.failed) << L.why;

    testkit::resetDriverCounts();
    const testkit::Reclaim before = testkit::reclaim(*d);
    L.run({A, B}, 64, kDepth);
    ASSERT_FALSE(L.failed) << L.why;
    const testkit::DriverCounts c = testkit::driverCounts();
    const testkit::Reclaim after = testkit::reclaim(*d);
    report("two shapes", c, after);
    printSteadyCounts("two shapes", c);
    expectSteadyCounts(*d, c, "two shapes");
    EXPECT_EQ(after.pressureFrees, before.pressureFrees) << "frees made to relieve pressure in the steady loop";
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
