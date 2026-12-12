// A steady frame frees nothing and creates nothing (the plan's NX3 Budget, binding; M3's test; residue 39). Every
// backend call that makes, frees or destroys a driver object or device memory, or changes Metal's residency set, is
// counted by the calling thread's role. After a burst and the warm-up its shapes need, a pipelined loop whose every
// frame carries a staged upload and a texture slot reads zero of each on the admitting, recording, committing,
// submitting and delivering threads, and zero frees made to relieve pressure; after the idle point the pools read back
// at their bound. A second arm alternates two frame shapes, whose images share ranges of the frame pool's chunks, and
// reads zero once both are warm.
#include "flow.h"

#include <chrono>
#include <cstring>
#include <deque>
#include <thread>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
// Words of a frame's upload, and of the larger shape's scratch slot and readback: a burst of eight frames holds more
// than the pools' 16 MiB floors, so the idle point has something to trim.
constexpr uint32_t kN = 1u << 20;
constexpr uint32_t kDepth = 3;  // frames in flight in the pipelined loop
constexpr uint64_t kFloor = uint64_t(16) << 20;

struct Shape {
    Format format = Format::R32Uint;
    uint32_t width = 64, height = 64;
    uint64_t scratchWords = kN;
};

// A frame: one compute pass that reads the frame's upload (pinned) and writes a scratch slot and a storage texture,
// then a copy of the scratch slot to a readback slot.
PassGraph frameGraph(const Shape& s) {
    Builder b;
    const uint32_t S = b.scratch(s.scratchWords * 4);
    const uint32_t T = b.texture(kTexStorage | kTexSampled, s.format, s.width, s.height);
    const uint32_t R = b.readback(s.scratchWords * 4);
    b.compute({{S, W, kStageCompute}, {T, W, kStageCompute}});
    b.copy(S, R);
    return b.build();
}

struct Loop {
    Loop(Device& d, Pipeline& mix) : d(d), mix(mix) {}
    Device& d;
    Pipeline& mix;
    std::deque<Serial> inFlight;
    uint32_t salt = 1;
    bool failed = false;
    std::string why;

    void fail(std::string w) {
        if (!failed) why = std::move(w);
        failed = true;
    }
    // One frame of `s`, submitted; its frame released as soon as it is (it finishes when its recording is done).
    Serial frame(const Shape& s) {
        const PassGraph g = frameGraph(s);
        Admission a = d.admit(d.frameBudget(), d.need(g));
        if (!a.frame) return fail("a frame was not admitted: " + a.what), 0;
        // The upload: a range of its own, staged and committed.
        auto range = d.allocate(d.residentBudget(), kN * 4, "upload");
        auto staged = d.stage(range);
        if (!staged || staged->bytes().empty()) return fail("no staging memory"), 0;
        std::memset(staged->bytes().data(), int(salt & 0xFF), staged->bytes().size());
        if (!staged->commit()) return fail("the staged copy was not committed"), 0;
        auto rec = d.record(a.frame, g);
        const Pin pin = rec->pin(range);
        List* l = rec->list(0);
        PassEncoder* e = l ? l->compute(0) : nullptr;
        if (!e) return fail("the pass did not open: " + rec->refusal()), 0;
        DiffPush p;
        p.n = uint32_t(s.scratchWords), p.width = s.width, p.salt = salt++;
        p.src0 = pin.address, p.dst = e->address(0), p.texOut = e->handle(1);
        p.flags = kReadSrc0 | kWriteDst | kWriteTex;
        e->dispatch(&mix, &p, sizeof p, (p.n + 63) / 64);
        e->end();
        if (!l->copy(1, 0, 0, s.scratchWords * 4) || !l->end()) return fail("the copy failed: " + rec->refusal()), 0;
        const SegmentRef ref{rec, 0};
        const Serial serial = d.submit({&ref, 1});
        if (!serial) return fail("not submitted: " + rec->refusal()), 0;
        a.frame->release();
        return serial;
    }
    // `n` frames, cycling through `shapes`, with at most `depth` in flight.
    void run(const std::vector<Shape>& shapes, uint32_t n, uint32_t depth) {
        for (uint32_t i = 0; i < n && !failed; ++i) {
            while (inFlight.size() >= depth) {
                if (outcomeOf(d, inFlight.front()) != Outcome::Completed) fail("a frame did not complete");
                inFlight.pop_front();
            }
            if (const Serial s = frame(shapes[i % shapes.size()])) inFlight.push_back(s);
        }
        drain();
    }
    // `n` frames at once (a burst), then every one waited for.
    void burst(const Shape& s, uint32_t n) {
        for (uint32_t i = 0; i < n && !failed; ++i)
            if (const Serial x = frame(s)) inFlight.push_back(x);
        drain();
    }
    void drain() {
        while (!inFlight.empty()) {
            if (outcomeOf(d, inFlight.front()) != Outcome::Completed) fail("a frame did not complete");
            inFlight.pop_front();
        }
    }
};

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
    o.reclaimIdleMs = 300;  // longer than any gap between the loop's frames, shorter than the test's patience
    return o;
}

TEST(SteadyFrame, APipelinedLoopAfterABurstFreesAndCreatesNothingOnAFramesPath) {
    PLD_GPU_OPEN(d, steadyOptions());
    Kernels k(*d);
    auto mix = k.compute(shaders::differential(), "csMix");
    ASSERT_TRUE(mix);
    Loop L(*d, *mix);
    const Shape A;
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
    EXPECT_EQ(c.onFramePath(), 0u) << c.describe();
    EXPECT_EQ(after.pressureFrees, before.pressureFrees) << "frees made to relieve pressure in the steady loop";

    // The idle point: the pools read back at their bound.
    ASSERT_TRUE(reclaimedSince(*d, after.runs)) << "the reclaim step did not run at the idle point";
    const testkit::FramePool p = testkit::framePool(*d);
    const testkit::Reclaim idle = testkit::reclaim(*d);
    EXPECT_LE(p.idleBytes, kFloor) << "the frame pool after the idle point";
    EXPECT_EQ(p.bytes, p.idleBytes) << "no frame holds a chunk";
    EXPECT_LE(idle.stagingIdleBytes, kFloor) << "the staging pool after the idle point";
    EXPECT_EQ(idle.stagingBytes, idle.stagingIdleBytes) << "no copy holds staging memory";
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(SteadyFrame, TwoAlternatingShapesFreeAndCreateNothingOnceBothAreWarm) {
    PLD_GPU_OPEN(d, steadyOptions());
    Kernels k(*d);
    auto mix = k.compute(shaders::differential(), "csMix");
    ASSERT_TRUE(mix);
    Loop L(*d, *mix);
    Shape A, B;
    B.format = Format::RGBA8Unorm, B.width = 96, B.height = 40, B.scratchWords = kN / 2;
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
    EXPECT_EQ(c.onFramePath(), 0u) << c.describe();
    EXPECT_EQ(after.pressureFrees, before.pressureFrees) << "frees made to relieve pressure in the steady loop";
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
