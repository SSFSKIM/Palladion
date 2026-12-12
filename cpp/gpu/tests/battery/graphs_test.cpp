// The battery's graphs on the CPU (no GPU): every graph the differential generator makes, under every option the
// battery and the negative controls use, is valid (NX4) and records whole on the trace device of each class, every
// pass accepted. A generator that made a graph the layer refuses would fail on a GPU host, after its time was spent.
#include "palladion/gpu/trace.h"

#include "differential.h"

namespace palladion::gpu::battery {
namespace {

// Declared after its trace device: what a case left undelivered, at a failed assertion, completes before the device
// closes, as the close's contract asks (gpu.h, Device).
struct Completed {
    trace::TraceDevice& t;
    ~Completed() { t.completeAll(); }
};

void recordsWhole(DeviceClass cls, const GenOptions& o, uint32_t firstSeed, uint32_t seeds) {
    DeviceOptions opts;
    opts.budgets.frame = opts.budgets.resident = opts.budgets.derived = opts.budgets.surface = 1ull << 30;
    auto t = trace::TraceDevice::create(cls, opts);
    const Completed completed{*t};
    Device& d = t->device();
    GenPipelines P(d);
    uint64_t passes = 0, kinds[5] = {};
    for (uint32_t seed = firstSeed; seed < firstSeed + seeds; ++seed) {
        const GenGraph G = generate(seed, o);
        ASSERT_EQ(validate(G.g), "") << "seed " << seed;
        passes += G.g.passes.size();
        for (const Op& op : G.ops) ++kinds[op.kind];
        auto f = testkit::admit(d, G.g);
        ASSERT_TRUE(f) << "seed " << seed;
        writeStreamArgs(G, *f);
        auto r = d.record(f, G.g);
        ASSERT_EQ(r->state(), RecordingState::Recording) << "seed " << seed << ": " << r->refusal();
        for (uint32_t l = 0; l < G.g.lists.size(); ++l) {
            List* list = r->list(l);
            for (uint32_t p = G.g.lists[l].firstPass; p < G.g.lists[l].firstPass + G.g.lists[l].passCount; ++p)
                ASSERT_TRUE(recordOp(G, P, *list, p)) << "seed " << seed << ", pass " << p << ": " << r->refusal();
            ASSERT_TRUE(list->end()) << "seed " << seed << ": " << r->refusal();
        }
        for (uint32_t s = 0; s < G.g.segments.size(); ++s) {
            const SegmentRef ref{r, s};
            ASSERT_NE(d.submit({&ref, 1}), 0u) << "seed " << seed << ": " << r->refusal();
        }
        t->completeAll();
        f->release();
        ASSERT_EQ(d.errorCount(), 0u) << "seed " << seed;
    }
    // The vocabulary is exercised: every kind of pass appears.
    EXPECT_GT(passes, uint64_t(seeds) * 4);
    for (int k = 0; k < 5; ++k)
        if (k != Op::Args || o.gpuArgs) EXPECT_GT(kinds[k], 0u) << "no op of kind " << k;
}

TEST(BatteryGraphs, TheDifferentialsGraphsRecordWhole) {
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        GenOptions o;
        o.vertexWrites = true;
        recordsWhole(c, o, 1, 300);
        // The negative controls' graphs (mutations_test.cpp): larger, and without GPU-written arguments on Apple GPUs.
        GenOptions m;
        m.width = 64, m.maxIters = 64, m.gpuArgs = c != DeviceClass::AppleTile;
        recordsWhole(c, m, 1000, 64);
    }
}

// A row measured without validation refuses a device that validates, by what the device reports it set up, not by
// the options asked for (design section 17); its tag names what was read.
// A mutated run that captured nothing, or less, is incomplete and never a difference; a complete one that differs is.
TEST(BatteryGraphs, OnlyCompleteCapturesCountAsADifference) {
    const testkit::Captures one = {{1, 2, 3, 4}, {5, 6, 7, 8}};
    testkit::Captures changed = one;
    changed[1][2] = 9;
    testkit::Captures shortCapture = one;
    shortCapture[0].pop_back();
    const std::vector<testkit::Captures> want = {one, one, one, one};
    uint32_t incomplete = 9;
    EXPECT_EQ(differingCaptures(want, {one, changed, {}, shortCapture}, incomplete), 1u);
    EXPECT_EQ(incomplete, 2u) << "an empty capture set and a short capture";
    EXPECT_EQ(differingCaptures(want, {one}, incomplete), 0u);
    EXPECT_EQ(incomplete, 3u) << "graphs the run did not return";
}

TEST(TimedRows, ADeviceThatValidatesIsRefusedByWhatItReports) {
    auto t = trace::TraceDevice::create(DeviceClass::VulkanCore);
    const Completed completed{*t};
    Device& d = t->device();
    EXPECT_TRUE(testkit::unvalidated(d));
    EXPECT_EQ(testkit::validationTag(d), "validation off");
    t->setValidationState({true, false, "instance layers [VK_LAYER_KHRONOS_validation]"});
    const auto refused = testkit::unvalidated(d);
    EXPECT_FALSE(refused);
    EXPECT_NE(std::string(refused.message()).find("VK_LAYER_KHRONOS_validation"), std::string::npos) << refused.message();
    t->setValidationState({false, true, "MTL_SHADER_VALIDATION=1"});
    EXPECT_FALSE(testkit::unvalidated(d)) << "shader validation alone";
    EXPECT_EQ(testkit::validationTag(d), "validation ON (shader: MTL_SHADER_VALIDATION=1)");
}

}  // namespace
}  // namespace palladion::gpu::battery
