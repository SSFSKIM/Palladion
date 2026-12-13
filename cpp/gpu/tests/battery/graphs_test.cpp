// The battery's graphs on the CPU (no GPU): every graph the differential generator makes, under every option the
// battery and the negative controls use, is valid (NX4) and records whole on the trace device of each class, every
// pass accepted. A generator that made a graph the layer refuses would fail on a GPU host, after its time was spent.
#include "palladion/gpu/trace.h"

#include "differential.h"

#include <cstdlib>

namespace shaders = palladion::gpu::battery;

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
        // The negative controls' graphs (mutations_test.cpp): larger, and without GPU-written arguments (the hang rule).
        GenOptions m;
        m.width = 64, m.maxIters = 64, m.gpuArgs = false;
        recordsWhole(c, m, 1000, 64);
    }
}

// The plan's M3 extensions on the CPU: every successive graph a cut makes, and every graph of a product scenario (the
// readers in both forms and the producer), is valid; a cut keeps what a later graph carries and passes through the
// graphs between; and a product scenario's runs, in each of the three states, and the cut graphs' packs run whole on a
// trace device whose submissions complete on their own, under Derived and Oracle, with no error and every capture
// read in a hook.
TEST(BatteryGraphs, SuccessiveGraphsAndProductScenariosAreValidAndRunWhole) {
    uint32_t cut = 0, parts = 0, carried = 0, passThrough = 0;
    for (uint32_t seed = 1; seed <= 200; ++seed) {
        GenOptions o;
        o.vertexWrites = true;
        GenGraph G = generate(seed, o);
        cutIntoGraphs(G, seed);
        if (G.parts.empty()) continue;
        ++cut, parts += uint32_t(G.parts.size());
        uint32_t passes = 0;
        for (const GenPart& p : G.parts) {
            ASSERT_EQ(validate(p.g), "") << "seed " << seed;
            passes += uint32_t(p.g.passes.size());
            for (uint32_t s = 0; s < p.g.slots.size(); ++s) {
                carried += p.g.slots[s].carried;
                bool used = false;
                for (const UseDecl& u : p.g.uses) used |= u.slot == s;
                passThrough += !used;
            }
        }
        ASSERT_EQ(passes, G.g.passes.size()) << "seed " << seed;
    }
    EXPECT_GT(cut, 50u);
    EXPECT_GT(carried, 50u);
    EXPECT_GT(passThrough, 0u) << "no slot passed through a graph that does not use it";
    std::printf("[graphs] %u of 200 graphs cut, into %u graphs; %u carried slots, %u passed through\n", cut, parts,
                carried, passThrough);
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        const ProductScenario sc = productScenario(seed, GenOptions{});
        ASSERT_EQ(validate(sc.producer.g), "") << "seed " << seed;
        for (const auto* forms : {&sc.miss, &sc.hit})
            for (const GenGraph& G : *forms) {
                ASSERT_EQ(validate(G.g), "") << "seed " << seed;
                for (const GenPart& p : G.parts) ASSERT_EQ(validate(p.g), "") << "seed " << seed;
            }
    }
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
        for (SyncMode sync : {SyncMode::Derived, SyncMode::Oracle})
            for (uint32_t seed = 1; seed <= 12; ++seed) {
                DeviceOptions opts;
                opts.sync = sync;
                auto d = trace::TraceDevice::running(c, opts, 50);
                ASSERT_TRUE(d);
                const ProductScenario sc = productScenario(seed, GenOptions{});
                PackOptions po;
                po.packSeed = seed;
                size_t captures = ~size_t(0);
                for (Produced when : {Produced::Here, Produced::InFlight, Produced::Complete}) {
                    const auto out = runProductScenario(*d, sc, when, po);
                    ASSERT_EQ(out.size(), sc.hit.size()) << producedName(when);
                    size_t n = 0;
                    for (const auto& g : out)
                        for (const auto& cap : g) {
                            ASSERT_EQ(cap.size(), 16u * 16u * 4u) << "a capture not read in its hook";
                            ++n;
                        }
                    if (captures == ~size_t(0)) captures = n;
                    ASSERT_EQ(n, captures) << producedName(when);
                }
                std::vector<GenGraph> graphs;
                for (uint32_t k = 0; k < 6; ++k) {
                    graphs.push_back(generate(seed * 8 + k, GenOptions{}));
                    cutIntoGraphs(graphs.back(), seed * 8 + k);
                }
                for (bool threads : {false, true}) {
                    po.threads = threads;
                    const auto out = runPacks(*d, graphs, po);
                    ASSERT_EQ(out.size(), graphs.size());
                    for (size_t i = 0; i < out.size(); ++i) ASSERT_EQ(out[i].size(), graphs[i].captures.size());
                }
                d->wait(d->mark());
                ASSERT_EQ(d->errorCount(), 0u) << "seed " << seed;
                ASSERT_EQ(d->frameBudget().used(), 0u) << "seed " << seed;
            }
}

// A graph whose generation steps all found nothing live (gpu-fuzz's window meets three, Differential's graphs
// seed * 8 + k at seeds 399, 727 and 794) gets one fill and its capture, at each option the battery sets.
TEST(BatteryGraphs, AGraphWhoseStepsFoundNothingLiveGetsOneFill) {
    for (bool vertexWrites : {false, true})
        for (bool oneList : {false, true}) {
            GenOptions o;
            o.vertexWrites = vertexWrites, o.oneList = oneList;
            for (uint32_t s : {399u * 8, 727u * 8, 794u * 8 + 2}) {
                const GenGraph G = generate(s, o);
                ASSERT_EQ(G.ops.size(), 2u) << "graph " << s;
                EXPECT_EQ(G.ops[0].kind, Op::Fill);
                EXPECT_TRUE(G.ops[1].kind == Op::Copy && G.ops[1].capture && G.ops[1].src0 == G.ops[0].dst);
                EXPECT_EQ(G.g.passes.size(), 2u);
            }
        }
}

// The trace device takes a module the shader tool built, code and all, and reads only its description: a compute
// pipeline's threads per group are its entry's and a render pipeline's are 0, and a pushed block is checked against the
// size the tool recorded, as on any device. csWrite reads gWrite; vsFull reads no block and fsValue reads gDraw.
TEST(TraceDevice, MakesPipelinesFromAToolBuiltModuleAndChecksItsPushedBlock) {
    for (DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
        auto t = trace::TraceDevice::create(cls);
        const Completed completed{*t};
        Device& d = t->device();
        Kernels k(d);
        auto write = k.compute(shaders::basics(), "csWrite");
        auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
        ASSERT_TRUE(write && draw);
        uint32_t threads = 0;
        for (const ShaderEntry& e : shaders::basics()->entries)
            if (e.name == "csWrite") threads = e.threads[0] * e.threads[1] * e.threads[2];
        EXPECT_GT(threads, 0u);
        EXPECT_EQ(write->groupThreads(), threads);
        EXPECT_EQ(draw->groupThreads(), 0u);
        EXPECT_EQ(write->pushBytes(), uint32_t(sizeof(WritePush)));
        EXPECT_EQ(draw->pushBytes(), uint32_t(sizeof(DrawPush)));
        auto f = testkit::admit(d, [] {
            Builder b;
            b.scratch(256);
            return b.build();
        }());
        ASSERT_TRUE(f);
        uint8_t push[kPushBytes] = {};
        const auto dispatch = [&](uint32_t bytes) {
            Builder b;
            const uint32_t s = b.scratch(256);
            b.compute({{s, W, kStageCompute}});
            auto r = d.record(f, b.build());
            PassEncoder* e = r->list(0)->compute(0);
            e->dispatch(write.get(), push, bytes, 1);
            const std::string why = r->refusal();
            if (r->state() == RecordingState::Recording) e->end(), r->list(0)->end();
            return why;
        };
        const auto drawWith = [&](uint32_t bytes) {
            Builder b;
            const uint32_t tex = b.texture(kTexColorTarget, Format::R32Uint, 4, 4);
            b.render({{tex, W, kStageColorTarget}});
            auto r = d.record(f, b.build());
            Attachment a;
            PassEncoder* e = r->list(0)->render(0, {&a, 1});
            e->draw(draw.get(), push, bytes, 3);
            const std::string why = r->refusal();
            if (r->state() == RecordingState::Recording) e->end(), r->list(0)->end();
            return why;
        };
        EXPECT_EQ(dispatch(sizeof(WritePush)), "");
        EXPECT_NE(dispatch(sizeof(WritePush) - 4).find("a pushed block of"), std::string::npos);
        EXPECT_EQ(drawWith(sizeof(DrawPush)), "");
        EXPECT_NE(drawWith(sizeof(DrawPush) + 4).find("a pushed block of"), std::string::npos);
        f->release();
    }
}

// The hazard proof on the trace device, which has no validation: on a Vulkan-class one it is not proven, and says
// why; on an Apple-class one there is no hazard tracking to prove. It needs no PALLADION_GPU_MUTATIONS, and does not
// widen the guard: a mutated device asked for outside it is still refused.
TEST(HazardProof, OnTheTraceDeviceItIsNotProvenOrHasNoHazardTrackingAndTheGuardStays) {
    const char* was = std::getenv("PALLADION_GPU_EXECUTOR");
    const std::string saved = was ? was : "";
    unsetenv("PALLADION_GPU_MUTATIONS");
    setenv("PALLADION_GPU_EXECUTOR", "trace-vulkan", 1);
    const testkit::HazardProof v = testkit::hazardProof(testkit::options());
    EXPECT_EQ(v.state, testkit::HazardProof::NotProven);
    EXPECT_NE(v.what.find("no API validation"), std::string::npos) << v.what;
    EXPECT_TRUE(v.id.empty()) << v.id;
    setenv("PALLADION_GPU_EXECUTOR", "trace-apple", 1);
    const testkit::HazardProof a = testkit::hazardProof(testkit::options());
    EXPECT_EQ(a.state, testkit::HazardProof::NoHazardTracking) << a.what;
    DeviceOptions o = testkit::options();
    o.mutation = Mutation::InList;
    std::string why;
    EXPECT_FALSE(testkit::open(o, &why)) << "a mutated device outside the proof";
    EXPECT_NE(why.find("PALLADION_GPU_MUTATIONS=1"), std::string::npos) << why;
    if (was) setenv("PALLADION_GPU_EXECUTOR", saved.c_str(), 1);
    else unsetenv("PALLADION_GPU_EXECUTOR");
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
