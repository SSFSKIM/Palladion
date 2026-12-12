// The on-demand gpu-hang cases (ci/jobs.d/n2.toml, gpu-hang; run_battery.sh with PALLADION_GPU_HANG_TESTS=1): Metal
// only, without validation, never in gpu-battery (which does not set the variable). A command buffer is kept busy past
// Metal's release of a queued wait (about 4 s), with a timestamp after it, inside a submission and at its end. The
// timestamp must be refused if the work after it started early (the bracket check, src/brackets.h) and read otherwise,
// spanning the long work, with no error counted either way. Each case busies the GPU for over 5 s, so they run on the
// mini only, on the Phase 1 writer's word; again on any change to the timestamp chain and on an OS change on the mini.
#include "battery.h"

#include <algorithm>
#include <cstdlib>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

bool hangTestsOn() {
    const char* v = std::getenv("PALLADION_GPU_HANG_TESTS");
    return v && std::string(v) == "1";
}

constexpr uint32_t kThreads = 1u << 16;

// One csWrite of `iters` over a slot of its own, `count` times in one pass.
void load(List& l, uint32_t pass, Pipeline& write, uint32_t iters, uint32_t count) {
    PassEncoder* e = l.compute(pass);
    ASSERT_TRUE(e);
    WritePush w;
    w.dst = e->address(0), w.n = kThreads, w.iters = iters;
    for (uint32_t i = 0; i < count; ++i) e->dispatch(&write, &w, sizeof w, kThreads / 64);
    e->end();
}

struct LongLoad {
    std::unique_ptr<Device> d;
    testkit::Drained drained{d};  // before the device closes (the case's recordings are gone by then)
    std::shared_ptr<Pipeline> write;
    uint32_t iters = 0, count = 0;
    uint64_t each = 0;  // ns, one dispatch alone

    // A dispatch's GPU time alone.
    uint64_t timeOne(uint32_t it) {
        Builder b;
        const uint32_t s = b.scratch(kThreads * 4);
        b.compute({{s, W, kStageCompute}});
        const PassGraph g = b.build();
        auto f = testkit::admit(*d, g);
        if (!f) return 0;
        auto r = d->record(f, g);
        load(*r->list(0), 0, *write, it, 1);
        r->list(0)->end();
        const SegmentRef ref{r, 0};
        const Completion c = d->wait(d->submit({&ref, 1}));
        f->release();
        return c.gpuEndNs - c.gpuStartNs;
    }
    // Calibrated: one dispatch about 50 ms, enough of them for 5.5 s.
    void setUp() {
        DeviceOptions o = testkit::options();
        if (o.backend != Backend::Metal) GTEST_SKIP() << "Metal's queued wait";
        o.validation = false;
        o.submissionTiming = true;  // timeOne reads a submission's interval
        std::string why;
        d = testkit::open(o, &why);
        if (!d) {
            if (testkit::required()) FAIL() << "no device: " << why;
            GTEST_SKIP() << "no device: " << why;
        }
        ASSERT_TRUE(testkit::unvalidated(*d));  // the cases are timed without validation, as the device reports it
        if (!d->facts().timestamps) GTEST_SKIP() << "no timestamps";
        write = d->computePipeline({shaders::basics(), "csWrite", "load"});
        ASSERT_TRUE(write);
        uint32_t it = 1024;
        uint64_t t = 0;
        while (it <= (1u << 26) && (t = timeOne(it)) < 10'000'000) it *= 2;
        ASSERT_GE(t, 10'000'000u) << "no load up to " << (1u << 26) << " iterations read 10 ms";
        iters = uint32_t(double(it) * 50e6 / double(t));
        each = timeOne(iters);
        ASSERT_GT(each, 20'000'000u);
        count = std::min<uint32_t>(uint32_t(5.5e9 / double(each)) + 1, 200);
        ASSERT_EQ(d->errorCount(), 0u);
    }
    void record(const std::string& name, const std::string& key, const std::string& value) {
        ::testing::Test::RecordProperty("gpu-hang." + name + "." + key, value);
        std::printf("[gpu-hang] %s: %s = %s\n", name.c_str(), key.c_str(), value.c_str());
    }
    void recordRun(const std::string& name, double longStart, double longEnd, double nextStart) {
        record(name, "validation", testkit::validationTag(*d));
        record(name, "loads", std::to_string(count) + " of " + std::to_string(double(each) / 1e6) + " ms");
        record(name, "long-commit-s", std::to_string(longEnd - longStart));
        record(name, "release-s", nextStart > 0 && longStart > 0 ? std::to_string(nextStart - longStart) : "unknown");
    }
    // The contract either way: a broken bracket (work after timestamp 1 started before the long work ended) is
    // refused; a held one is read and spans the long work.
    void checkBracket(const std::string& name, bool broke, std::optional<uint64_t> ts0, std::optional<uint64_t> ts1,
                      double longSeconds) {
        record(name, "bracket", broke ? "broken: the queued wait released" : "held: the queued wait did not release");
        EXPECT_TRUE(ts0) << "a timestamp whose bracket held was refused";
        EXPECT_NE(ts1, kTimestampNotYet) << "read after its submission and every later one completed";
        if (broke) {
            EXPECT_FALSE(ts1) << "a timestamp whose bracket broke was given out";
        } else {
            ASSERT_TRUE(ts1 && ts0) << "a timestamp whose bracket held was refused";
            EXPECT_GE(double(*ts1 - *ts0) / 1e9, 0.9 * longSeconds) << "the pair does not span the long work";
        }
    }
};

// Within a submission: [timestamp 0 | the long work, timestamp 1 | work after it, timestamp 2], three commits.
// Timestamp 1 is refused if the work after it started early; timestamp 0 never is.
TEST(GpuHang, ATimestampAfterWorkPastTheReleaseIsGivenOutOnlyIfItsBracketHeld) {
    if (!hangTestsOn()) GTEST_SKIP() << "on demand: PALLADION_GPU_HANG_TESTS=1 (gpu-hang)";
    LongLoad L;
    L.setUp();
    if (::testing::Test::IsSkipped() || ::testing::Test::HasFatalFailure()) return;
    Device& d = *L.d;
    Builder b;
    const uint32_t A = b.scratch(kThreads * 4), B = b.scratch(kThreads * 4);
    b.timestamp();
    b.compute({{A, W, kStageCompute}});
    b.timestamp();
    b.compute({{B, W, kStageCompute}});
    b.timestamp();
    const PassGraph g = b.build();
    auto f = testkit::admit(d, g);
    ASSERT_TRUE(f);
    auto r = d.record(f, g);
    List& l = *r->list(0);
    ASSERT_TRUE(l.timestamp(0));
    load(l, 1, *L.write, L.iters, L.count);
    ASSERT_TRUE(l.timestamp(2));
    load(l, 3, *L.write, L.iters, 1);
    ASSERT_TRUE(l.timestamp(4));
    ASSERT_TRUE(l.end());
    const SegmentRef ref{r, 0};
    const Serial s = d.submit({&ref, 1});
    try {
        d.wait(s);
    } catch (const SubmissionFailed& e) {
        L.record("within", "failed", e.what());
        f->release();
        return;  // a GPU error ends the case: nothing to judge
    }
    const auto p = testkit::commitTimes(d, s);
    ASSERT_EQ(p.size(), 3u);
    L.recordRun("within", p[1].first, p[1].second, p[2].first);
    L.checkBracket("within", p[2].first < p[1].second, r->timestamp(0), r->timestamp(2), p[1].second - p[1].first);
    // Timestamp 4 may be refused too: the work after timestamp 2 starts once its wait times out, maybe still before the
    // long work ended, and timestamp 4 is written after that work.
    f->release();
    EXPECT_EQ(d.errorCount(), 0u) << "a refused timestamp counted as an error";
}

// Across submissions: the first is [timestamp 0 | the long work, timestamp 1], the next [work, timestamp, timestamp].
// If the wait after timestamp 1 times out before the long work ends, the next submission's work starts early and
// timestamp 1 is refused by its start, read only once the next has completed.
TEST(GpuHang, ATimestampAtTheEndOfItsSubmissionAfterWorkPastTheReleaseIsGivenOutOnlyIfItsBracketHeld) {
    if (!hangTestsOn()) GTEST_SKIP() << "on demand: PALLADION_GPU_HANG_TESTS=1 (gpu-hang)";
    LongLoad L;
    L.setUp();
    if (::testing::Test::IsSkipped() || ::testing::Test::HasFatalFailure()) return;
    Device& d = *L.d;
    Builder b1;
    const uint32_t A = b1.scratch(kThreads * 4);
    b1.timestamp();
    b1.compute({{A, W, kStageCompute}});
    b1.timestamp();
    const PassGraph g1 = b1.build();
    Builder b2;
    const uint32_t B = b2.scratch(kThreads * 4);
    b2.compute({{B, W, kStageCompute}});
    b2.timestamp();
    b2.timestamp();
    const PassGraph g2 = b2.build();
    auto f1 = testkit::admit(d, g1);
    auto f2 = testkit::admit(d, g2);
    ASSERT_TRUE(f1 && f2);
    auto r1 = d.record(f1, g1);
    ASSERT_TRUE(r1->list(0)->timestamp(0));
    load(*r1->list(0), 1, *L.write, L.iters, L.count);
    ASSERT_TRUE(r1->list(0)->timestamp(2));
    ASSERT_TRUE(r1->list(0)->end());
    auto r2 = d.record(f2, g2);
    load(*r2->list(0), 0, *L.write, L.iters, 1);
    ASSERT_TRUE(r2->list(0)->timestamp(1) && r2->list(0)->timestamp(2));
    ASSERT_TRUE(r2->list(0)->end());
    const SegmentRef ref1{r1, 0}, ref2{r2, 0};
    const Serial first = d.submit({&ref1, 1});
    const Serial next = d.submit({&ref2, 1});
    try {
        d.wait(next);
    } catch (const SubmissionFailed& e) {
        L.record("boundary", "failed", e.what());
        f1->release(), f2->release();
        return;
    }
    const auto p = testkit::commitTimes(d, first), q = testkit::commitTimes(d, next);
    ASSERT_EQ(p.size(), 2u);
    ASSERT_FALSE(q.empty());
    L.recordRun("boundary", p[1].first, p[1].second, q[0].first);
    L.checkBracket("boundary", q[0].first < p[1].second, r1->timestamp(0), r1->timestamp(2), p[1].second - p[1].first);
    f1->release(), f2->release();
    EXPECT_EQ(d.errorCount(), 0u) << "a refused timestamp counted as an error";
}

}  // namespace
}  // namespace palladion::gpu::battery
