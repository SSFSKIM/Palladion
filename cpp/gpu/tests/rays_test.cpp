// Acceleration structures (gpu.h, "Rays") on the trace device: who is refused and in what words, what a top-level
// structure names kept true by identity, and lifetimes and charges. What rays meet is the battery's (battery/rays_test.cpp),
// the barriers symcheck_test.cpp's.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "builder.h"

#include <gtest/gtest.h>

#include <cstring>
#include <functional>
#include <thread>

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024;

struct Fixture {
    std::unique_ptr<TraceDevice> t;
    explicit Fixture(DeviceClass c = DeviceClass::VulkanCore, bool open = true, bool supported = true) {
        DeviceOptions o;
        o.rays = open;
        o.reclaimThread = false;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = 256 * KiB;
        DeviceFacts f = trace::factsFor(c);
        f.rays.supported = supported;
        t = TraceDevice::create(c, f, o);
    }
    ~Fixture() {
        t->completeAll();
        EXPECT_EQ(t->badFrees(), 0u);
        EXPECT_EQ(t->lifetimeViolations(), 0u) << t->lastLifetimeViolation();
        EXPECT_EQ(detail::budgetUnderruns(t->device()), 0u);
    }
    Device& d() { return t->device(); }
    std::shared_ptr<Frame> admit() {
        Reservation r;
        r.scratch = 32 * KiB, r.stream = 4 * KiB;
        Admission a = d().admit(d().frameBudget(), r);
        EXPECT_TRUE(a.frame) << a.what;
        return a.frame;
    }
    std::shared_ptr<Product> structureProduct(const std::string& label, uint64_t bytes) {
        auto p = d().product(d().derivedBudget(), {{SlotKind::Structure, bytes, {}, "structure"}}, label);
        EXPECT_EQ(p->state(), ProductState::Empty) << p->refusal();
        return p;
    }
    bool submit(const std::shared_ptr<Recording>& r) {
        for (uint32_t l = 0; l < r->lists(); ++l) r->list(l)->end();
        const SegmentRef ref{r, 0};
        return d().submit({&ref, 1}) != 0;
    }
};

const StructureDesc kBottom{.triangles = {{.vertices = 8, .triangles = 10, .stride = 24}}, .refit = true, .compact = true};
const StructureDesc kTop{.instances = 4, .top = true};

// A graph's slots, and what one structure's build, or a top-level one's over it, needs beside them. The mesh is a pin.
struct Work {
    Device& d;
    StructureSizes b = d.structureSizes(kBottom), t = d.structureSizes(kTop);
    std::shared_ptr<ResidentRange> mesh = d.allocate(d.residentBudget(), 512, "mesh", {}, ResidentUsage::Index);
    Builder g;
    explicit Work(Device& d) : d(d) { mesh->publish(); }
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>& f, const Bindings& bind = {}) {
        const PassGraph graph = g.build();
        for (const SlotDecl& s : graph.slots)
            if (s.memory == Memory::Stream && !s.recorded) f->stream(s.key, s.bytes);
        Bindings b = bind;
        b.slots.resize(graph.slots.size());
        auto r = d.record(f, graph, b);
        pin = r->pin(mesh);
        return r;
    }
    Pin pin;
    TriangleData from() const { return {BuildSource::pinned(pin), BuildSource::pinned(pin, 256), {}}; }
    // The pass's uses: the structure, scratch.
    void bottom(PassEncoder* e, std::optional<StructurePlace> refit = {}) const {
        const TriangleData tri[1] = {from()};
        const BottomBuild one[1] = {{&kBottom, tri, {0, 0, b.structure}, refit, 1, 0}};
        e->buildBottom(one);
    }
    // The pass's uses: the structure, the one it names, scratch, records.
    void top(PassEncoder* e) const {
        Instance in[1];
        in[0].structure = {1, 0, b.structure};
        e->buildTop({&kTop, 0, 2, 0, 3, 0, in});
    }
    uint32_t bottomPass(uint32_t s) {
        return g.build({{s, W, kStageStructure}, {g.scratch(b.build), W, kStageStructure}}, kPassBuildPinned);
    }
    uint32_t topPass(uint32_t s, uint32_t names) {
        return g.build({{s, W, kStageStructure}, {names, R, kStageStructure}, {g.scratch(t.build), W, kStageStructure},
                        {g.recorded(4 * d.facts().rays.instanceBytes), R, kStageStructure}});
    }
};
// Opens each pass of the recording's one list by its kind, calls `what` for it, and ends it.
void each(Recording& r, const PassGraph& g, const std::function<void(PassEncoder*, uint32_t)>& what) {
    for (uint32_t p = 0; p < g.passes.size(); ++p) {
        PassEncoder* e = g.passes[p].kind == PassKind::BuildStructures ? r.list(0)->build(p) : r.list(0)->compute(p);
        if (!e) return;
        what(e, p), e->end();
    }
}

// ---- Refused by name ----------------------------------------------------------------------------------------------------

TEST(Rays, ADeviceWithoutThemOrNotOpenedForThemRefusesByName) {
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
        for (bool supported : {false, true}) {
            Fixture f(c, !supported, supported);
            Device& d = f.d();
            const std::string why = supported ? "the device was not opened for rays" : "the device has no ray queries";
            EXPECT_FALSE(d.facts().rays.enabled);
            EXPECT_EQ(d.structureSizes(kBottom).refusal.find(why), 0u) << d.structureSizes(kBottom).refusal;
            const auto refused = [&](const std::string& said, const std::string& name) {
                EXPECT_NE(said.find(why), std::string::npos) << said;
                EXPECT_NE(said.find(name), std::string::npos) << said;
            };
            Builder slot;  // a graph that holds one and never builds
            slot.slot(slot.structure()).carried = true;
            slot.compute({{0, R, kStageCompute}});
            refused(d.record(f.admit(), slot.build())->refusal(), "slot 0");
            Builder pass;
            pass.build({{pass.scratch(), W, kStageStructure}});
            refused(d.record(f.admit(), pass.build())->refusal(), "pass 0");
            refused(d.product(d.derivedBudget(), {{SlotKind::Structure, 256, {}, "limb"}}, "p")->refusal(), "'limb'");
            auto m = std::make_shared<ShaderModule>(*trace::module("asks"));
            const uint32_t words[] = {0x07230203, 0x10600, 0, 1, 0, 2u << 16 | 17, 1, 2u << 16 | 17, 4472, 0};
            m->spirv.assign(reinterpret_cast<const uint8_t*>(words), reinterpret_cast<const uint8_t*>(words) + sizeof words);
            const uint64_t before = d.errorCount();
            EXPECT_FALSE(d.computePipeline({m, "main", "asks"}));
            ASSERT_EQ(d.errors(before).incidents.size(), 1u);
            refused(d.errors(before).incidents[0].text, "'asks'");
            // Nothing else of the device is refused for it.
            Builder plain;
            plain.compute({{plain.scratch(), W, kStageCompute}});
            EXPECT_EQ(d.record(f.admit(), plain.build())->refusal(), "");
            EXPECT_TRUE(d.computePipeline({trace::module("plain"), "main", "plain"}));
        }
}

TEST(Rays, ASetsOwnTransformIsRefusedWhereTheDeviceTakesNone) {
    const StructureDesc moved{.triangles = {{.vertices = 8, .triangles = 10, .stride = 24, .transformed = true}}};
    EXPECT_EQ(Fixture(DeviceClass::VulkanCore).d().structureSizes(moved).refusal, "");
    const std::string why = Fixture(DeviceClass::AppleTile).d().structureSizes(moved).refusal;
    EXPECT_NE(why.find("RayFacts::setTransforms"), std::string::npos) << why;
}

TEST(Rays, AMisuseIsRefusedByName) {
    struct Case {
        const char* says;
        std::function<void(PassEncoder*, Work&)> bottom;           // instead of the bottom-level build
        std::function<void(PassEncoder*, Work&)> top = {};         // instead of the top-level one
    };
    const auto one = [](PassEncoder* e, Work& w, std::function<void(BottomBuild&, TriangleData&)> change) {
        TriangleData tri[1] = {w.from()};
        BottomBuild b[1] = {{&kBottom, tri, {0, 0, w.b.structure}, {}, 1, 0}};
        change(b[0], tri[0]);
        e->buildBottom(b);
    };
    const auto above = [](PassEncoder* e, Work& w, std::function<void(TopBuild&, Instance&)> change) {
        Instance in[1];
        in[0].structure = {1, 0, w.b.structure};
        TopBuild b{&kTop, 0, 2, 0, 3, 0, in};
        change(b, in[0]);
        e->buildTop(b);
    };
    const auto say = [&](const char* says, std::function<void(BottomBuild&, TriangleData&)> change) {
        return Case{says, [=](PassEncoder* e, Work& w) { one(e, w, change); }};
    };
    const auto sayTop = [&](const char* says, std::function<void(TopBuild&, Instance&)> change) {
        return Case{says, {}, [=](PassEncoder* e, Work& w) { above(e, w, change); }};
    };
    using B = BottomBuild;
    using T = TriangleData;
    using U = TopBuild;
    using I = Instance;
    static const StructureDesc plain{.triangles = kBottom.triangles}, big{.triangles = {{.vertices = 400, .triangles = 10, .stride = 24}}};
    static const StructurePlace above1[1] = {{1, 0, 256}}, itself[1] = {{0, 0, 256}};
    const Case cases[] = {
        say("no description of a bottom-level structure", [](B& b, T&) { b.desc = &kTop; }),
        say("0 sets of triangles where its description has 1", [](B& b, T&) { b.triangles = {}; }),
        say("its description does not say it may be", [](B& b, T&) { b.desc = &plain, b.from = b.into; }),
        say("bytes and takes", [](B& b, T&) { b.into.bytes -= 256; }),
        say("not a multiple of 256", [](B& b, T&) { b.into.offset = 64; }),
        say("is not within slot", [](B& b, T&) { b.into.offset = 256; }),
        say("which holds no structures", [](B& b, T&) { b.into.use = 1; }),
        say("names no use of the pass", [](B& b, T&) { b.into.use = 9; }),
        say("which the pass does not read", [](B& b, T&) { b.from = b.into; }),
        say("scratch: slot", [](B& b, T&) { b.scratch = 0; }),
        say("is not a multiple of 128", [](B& b, T&) { b.scratchOffset = 64; }),
        say("run past slot", [](B& b, T&) { b.scratchOffset = 128; }),
        say("its Pin is not one this recording took", [](B&, T& t) { t.vertices.pin.location.buffer += 100; }),
        say("vertices: ", [](B& b, T&) { b.desc = &big, b.into.bytes += 0; }),
        say("are not within range 'mesh'", [](B&, T& t) { t.indices.offset = 400; }),
        say("at a multiple of 4", [](B&, T& t) { t.vertices.offset = 2; }),
        {"nothing orders its builds",
         [](PassEncoder* e, Work& w) {
             const TriangleData tri[1] = {w.from()};
             const BottomBuild b[2] = {{&kBottom, tri, {0, 0, w.b.structure}, {}, 1, 0}, {&kBottom, tri, {0, 0, w.b.structure}, {}, 1, 0}};
             e->buildBottom(b);
         }},
        {"buildTop", [](PassEncoder* e, Work& w) { e->buildTop({&kTop, 0, 1, 0, 1, 0, {}}), (void)w; }},
        {"a pass that is not a Build pass", {}, {}},
        {"more than 1024 compacted sizes", {}, [](PassEncoder* e, Work& w) {
             const std::vector<StructurePlace> of(1025, {1, 0, w.b.structure});
             e->compactedSizes(of, 5, 0);
         }},
        {"which feeds no build", {}, [](PassEncoder* e, Work& w) {
             TriangleData tri[1] = {w.from()};
             tri[0].vertices = BuildSource::slot(6);
             const BottomBuild b[1] = {{&kBottom, tri, {0, 0, w.b.structure}, {}, 2, 0}};
             e->buildBottom(b);
         }},
        sayTop("no description of a top-level structure", [](U& b, I&) { b.desc = &kBottom; }),
        sayTop("past 24 bits", [](U&, I& i) { i.index = 1u << 24; }),
        sayTop("instance 0's structure names no use", [](U&, I& i) { i.structure.use = 8; }),
        sayTop("instance 0's structure is in slot", [](U&, I& i) { i.structure.use = 0; }),
        sayTop("are not in a Stream slot", [](U& b, I&) { b.records = 4; }),
        sayTop("not a multiple of 16", [](U& b, I&) { b.recordsOffset = 8; }),
        sayTop("records are written as it is recorded, into a slot that is not", [](U& b, I&) { b.records = 7; }),
        {"references are written as it is recorded, into a slot that is not", {}, [](PassEncoder* e, Work& w) {
             const StructurePlace of[1] = {{1, 0, w.b.structure}};
             e->references(of, 7, 0);
         }},
        // Records that the graph's passes wrote.
        sayTop("both instances and a count", [](U& b, I&) { b.count = 1, b.named = above1; }),
        sayTop("no structure they name", [](U& b, I&) { b.instances = {}, b.count = 1; }),
        sayTop("instances where its description allows", [](U& b, I&) { b.instances = {}, b.count = kTop.instances + 1, b.named = above1; }),
        sayTop("named structure 0 is in slot", [](U& b, I&) { b.instances = {}, b.count = 1, b.named = itself; }),
        sayTop("records: 64 bytes at 256 run past slot", [](U& b, I&) { b.instances = {}, b.count = 1, b.named = above1, b.recordsOffset = 4 * 64; }),
        {"structure 0 names no use", {}, [](PassEncoder* e, Work& w) {
             const StructurePlace of[1] = {{9, 0, w.b.structure}};
             e->references(of, 3, 0);
         }},
        {"their references are not in a Stream slot", {}, [](PassEncoder* e, Work& w) {
             const StructurePlace of[1] = {{1, 0, w.b.structure}};
             e->references(of, 4, 0);
         }},
        {"is not a multiple of 8", {}, [](PassEncoder* e, Work& w) {
             const StructurePlace of[1] = {{1, 0, w.b.structure}};
             e->references(of, 3, 4);
         }},
    };
    for (const Case& c : cases) {
        Fixture f;
        Work w(f.d());
        const uint32_t bottom = w.g.structure(w.b.structure), top = w.g.structure(w.t.structure);
        w.bottomPass(bottom);
        const uint32_t above_ = w.topPass(top, bottom);
        // More uses of the top's pass: byte memory that is no Stream slot, room for sizes, and Readback memory.
        (void)above_;
        const uint32_t bytes = w.g.scratch(256), read = w.g.readback(512);
        w.g.compute({{bytes, W, kStageCompute}, {read, W, kStageCompute}});
        w.g.build({{w.g.structure(std::max(w.t.structure, w.b.structure)), W, kStageStructure}, {bottom, R, kStageStructure},
                   {w.g.scratch(std::max(w.t.build, w.b.build)), W, kStageStructure},
                   {w.g.recorded(4 * f.d().facts().rays.instanceBytes), R, kStageStructure}, {bytes, R, kStageStructure},
                   {w.g.scratch(1025 * 8), W, kStageCopy}, {read, R, kStageStructure}, {w.g.stream(256), R, kStageStructure}});
        const PassGraph graph = w.g.build();
        Reservation need = f.d().need(graph);
        auto r = w.record(f.d().admit(f.d().frameBudget(), need).frame);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const bool compute = !c.bottom && !c.top;
        each(*r, graph, [&](PassEncoder* e, uint32_t p) {
            if (p == 0) c.bottom ? c.bottom(e, w) : w.bottom(e);
            else if (p == 1) w.top(e);
            else if (p == 2 && compute) w.bottom(e);
            else if (p == 3) c.top ? c.top(e, w) : w.top(e);
        });
        EXPECT_EQ(r->state(), RecordingState::Refused) << c.says;
        EXPECT_NE(r->refusal().find(c.says), std::string::npos) << "want '" << c.says << "': " << r->refusal();
        EXPECT_EQ(f.d().errorCount(), 1u) << c.says << ": counted once";
    }
}

// ---- Clusters -----------------------------------------------------------------------------------------------------------

const ClusterDesc kTemplates{.work = ClusterWork::Templates, .count = 3, .triangles = 8, .vertices = 9},
    kFill{.work = ClusterWork::Fill, .count = 3, .triangles = 8, .vertices = 9, .fastBuild = true},
    kUnder{.work = ClusterWork::Bottom, .count = 1, .clusters = 3, .fastBuild = true};

// A shape of three clusters of its frame: the passes that name where things go, that write what tells how to make them,
// that make templates, clusters and the structure over them, and that ask it, with each pass's uses in this order.
struct Clusters {
    Device& d;
    ClusterSizes t = d.clusterSizes(kTemplates), f = d.clusterSizes(kFill), b = d.clusterSizes(kUnder);
    uint64_t each = d.facts().rays.instanceBytes;
    StructureSizes top = d.structureSizes(kTop);
    Builder g;
    uint32_t templates, filled, bottom, set, names, lists, points, scratch, out;
    explicit Clusters(Device& d) : d(d) {
        templates = g.structure(3 * t.each), filled = g.structure(3 * f.each), bottom = g.structure(std::max<uint64_t>(b.each, 512)), set = g.structure(top.structure);
        names = g.recorded(4 * each), lists = g.scratch(1024), points = g.scratch(1024);
        scratch = g.scratch(std::max({t.scratch, f.scratch, b.scratch, top.build})), out = g.scratch(1024);
        const uint32_t told = kStageStructure | kStageIndirect;
        g.compute({{lists, W, kStageCompute}, {points, W, kStageCompute}});
        g.build({{templates, W, kStageStructure}, {scratch, W, kStageStructure}, {lists, R, told}, {points, R, kStageStructure}});
        g.build({{filled, W, kStageStructure}, {scratch, W, kStageStructure}, {lists, R, told}, {points, R, kStageStructure}, {templates, R, kStageStructure}});
        g.build({{bottom, W, kStageStructure}, {scratch, W, kStageStructure}, {lists, R, told}, {filled, R, kStageStructure}});
        g.build({{set, W, kStageStructure}, {bottom, R, kStageStructure}, {scratch, W, kStageStructure}, {names, R, kStageStructure}});
        g.compute({{set, R, kStageCompute}, {bottom, R, kStageCompute}, {filled, R, kStageCompute}, {out, W, kStageCompute}});
    }
    StructurePlace of(uint32_t use, uint64_t bytes) const { return {use, 0, bytes, true}; }
    void make(PassEncoder* e, uint32_t pass, const std::function<void(ClusterBuild&)>& change = {}) {
        const ClusterDesc* const what[] = {nullptr, &kTemplates, &kFill, &kUnder};
        const StructurePlace into[1] = {of(0, pass == 1 ? 3 * t.each : pass == 2 ? 3 * f.each : b.each)};
        const StructurePlace from[1] = {pass == 2 ? of(4, 3 * t.each) : of(3, 3 * f.each)};
        ClusterBuild one[1];
        one[0].desc = what[pass];
        one[0].records = BuildSource::slot(2), one[0].count = BuildSource::slot(2, 512), one[0].places = BuildSource::slot(2, 256);
        one[0].into = into, one[0].scratch = 1;
        if (pass > 1) one[0].from = from;
        if (change) change(one[0]);
        e->buildClusters(one);
    }
    void over(PassEncoder* e, bool clusters = true) {
        Instance in[1];
        in[0].structure = {1, 0, b.each, clusters};
        e->buildTop({&kTop, 0, 2, 0, 3, 0, in, 0, {}});
    }
    std::shared_ptr<Recording> run(const std::function<bool(PassEncoder*, uint32_t)>& instead = {}) {
        const PassGraph graph = g.build();
        auto r = d.record(d.admit(d.frameBudget(), d.need(graph)).frame, graph);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        each_(*r, graph, instead);
        return r;
    }
    void each_(Recording& r, const PassGraph& graph, const std::function<bool(PassEncoder*, uint32_t)>& instead) {
        gpu::each(r, graph, [&](PassEncoder* e, uint32_t p) {
            if (instead && instead(e, p)) return;
            if (p >= 1 && p <= 3) make(e, p);
            else if (p == 4) over(e);
        });
    }
};

TEST(Clusters, ADeviceWithoutThemRefusesByName) {
    Fixture apple(DeviceClass::AppleTile), closed(DeviceClass::VulkanCore, false);
    EXPECT_FALSE(apple.d().facts().rays.clusters.enabled || closed.d().facts().rays.clusters.enabled);
    EXPECT_EQ(apple.d().clusterSizes(kFill).refusal, "the device has no structures over clusters (DeviceFacts::rays.clusters)");
    EXPECT_EQ(closed.d().clusterSizes(kFill).refusal, rayRefusal(closed.d().facts()));
    Builder g;
    const uint32_t s = g.structure();
    g.build({{s, W, kStageStructure}, {g.scratch(), W, kStageStructure}});
    auto r = apple.d().record(apple.admit(), g.build());
    each(*r, g.build(), [&](PassEncoder* e, uint32_t) {
        ClusterBuild one[1];
        one[0].desc = &kFill;
        e->buildClusters(one);
    });
    EXPECT_NE(r->refusal().find("no structures over clusters"), std::string::npos) << r->refusal();
}

TEST(Clusters, SizesOfWhatCannotBeMadeAreRefusedByName) {
    Fixture f;
    const auto why = [&](ClusterDesc d) {
        const ClusterSizes z = f.d().clusterSizes(d);
        if (!z.refusal.empty()) EXPECT_EQ(z.each + z.scratch + z.measure, 0u);
        return z.refusal;
    };
    EXPECT_EQ(why(kTemplates) + why(kFill) + why(kUnder), "");
    EXPECT_EQ(why({.work = ClusterWork::Build, .count = 1, .triangles = 256, .vertices = 256}), "");
    EXPECT_NE(why({.count = 0, .triangles = 1, .vertices = 3}).find("nothing to make"), std::string::npos);
    EXPECT_NE(why({.count = 1, .triangles = 0, .vertices = 3}).find("no triangles"), std::string::npos);
    EXPECT_NE(why({.count = 1, .triangles = 257, .vertices = 3}).find("more than the device's 256"), std::string::npos);
    EXPECT_NE(why({.count = 1, .triangles = 1, .vertices = 257}).find("more than the device's"), std::string::npos);
    EXPECT_NE(why({.count = 1, .triangles = 1, .vertices = 3, .geometry = 1u << 24}).find("a geometry index of"), std::string::npos);
    EXPECT_NE(why({.count = 1u << 25, .triangles = 256, .vertices = 256}).find("32 bits"), std::string::npos);
    EXPECT_NE(why({.work = ClusterWork::Bottom, .count = 1}).find("over no clusters"), std::string::npos);
    EXPECT_NE(why({.work = ClusterWork::Bottom, .count = 1, .triangles = 1, .clusters = 4}).find("is given triangles"), std::string::npos);
    EXPECT_NE(why({.work = ClusterWork::Fill, .count = 1, .triangles = 1, .vertices = 3, .clusters = 4}).find("is given clusters"), std::string::npos);
    const ClusterFacts& c = f.d().facts().rays.clusters;
    EXPECT_EQ(f.d().clusterSizes(kTemplates).each % c.templateAlign + f.d().clusterSizes(kFill).each % c.clusterAlign + f.d().clusterSizes(kUnder).each % c.bottomAlign, 0u);
}

TEST(Clusters, AFramesPassesMakeThemAndRaysAskThem) {
    Fixture f;
    Clusters c(f.d());
    auto r = c.run();
    EXPECT_TRUE(f.submit(r)) << r->refusal();
    f.t->completeAll();
    EXPECT_EQ(f.d().errorCount(), 0u);
    // Sizes alone: nothing is made and no place is read.
    Builder g;
    const uint32_t lists = g.scratch(1024), t = g.structure(3 * c.t.each);
    g.compute({{lists, W, kStageCompute}});
    g.build({{t, W, kStageStructure}, {g.scratch(c.t.scratch), W, kStageStructure}, {lists, R, kStageStructure | kStageIndirect}}, kPassBuildPinned);
    g.build({{t, R, kStageStructure}, {g.readback(64), W, kStageStructure}, {lists, R, kStageStructure | kStageIndirect}, {g.scratch(c.f.measure), W, kStageStructure}});
    auto m = f.d().record(f.admit(), g.build());
    each(*m, g.build(), [&](PassEncoder* e, uint32_t p) {
        if (p == 1) c.make(e, 1);
        if (p != 2) return;
        const StructurePlace from[1] = {c.of(0, 3 * c.t.each)};
        ClusterBuild one[1];
        one[0].desc = &kFill, one[0].records = BuildSource::slot(2), one[0].sizes = ClusterBuild::Sizes{1, 4}, one[0].from = from, one[0].scratch = 3;
        e->buildClusters(one);
    });
    EXPECT_EQ(m->refusal(), "");
}

TEST(Clusters, AMisuseIsRefusedByName) {
    static const StructurePlace unsaid[1] = {{0, 0, 256}}, past[1] = {{0, 256, 1u << 20, true}}, askew[1] = {{0, 64, 256, true}},
                                unread[1] = {{0, 0, 256, true}};
    struct Case {
        const char* says;
        uint32_t pass;
        std::function<void(ClusterBuild&)> change;
    };
    const Case cases[] = {
        {"build 0 has no description", 1, [](ClusterBuild& b) { b.desc = nullptr; }},
        {"clusters of no triangles", 1, [](ClusterBuild& b) { static const ClusterDesc none{.count = 1}; b.desc = &none; }},
        {"says nothing of where its places lie", 1, [](ClusterBuild& b) { b.into = {}; }},
        {"asks for sizes and says where to build", 1, [](ClusterBuild& b) { b.sizes = ClusterBuild::Sizes{1, 0}; }},
        {"says nothing of where they lie", 2, [](ClusterBuild& b) { b.from = {}; }},
        {"reads neither templates nor clusters", 1, [](ClusterBuild& b) { b.from = unread; }},
        {"a place that does not say it holds clusters", 1, [](ClusterBuild& b) { b.into = unsaid; }},
        {", is not within slot", 1, [](ClusterBuild& b) { b.into = past; }},
        {"place 0 is at 64 of slot", 1, [](ClusterBuild& b) { b.into = askew; }},
        {"which the pass does not read", 2, [](ClusterBuild& b) { b.from = unread; }},
        {"build 0's records: 216 bytes at 1000 run past", 1, [](ClusterBuild& b) { b.records.offset = 1000; }},
        {"where the command reads it", 1, [](ClusterBuild& b) { b.records = BuildSource::slot(3); }},
        {"build 0's count: offset 2", 1, [](ClusterBuild& b) { b.count->offset = 2; }},
        {"build 0's places: offset 1020", 1, [](ClusterBuild& b) { b.places.offset = 1020; }},
        {"build 0's scratch: slot", 1, [](ClusterBuild& b) { b.scratch = 0; }},
        {"is not a multiple of 256", 1, [](ClusterBuild& b) { b.scratchOffset = 128; }},
        {"no Write of a byte slot at kStageStructure", 2, [](ClusterBuild& b) { b.into = {}, b.sizes = ClusterBuild::Sizes{2, 0}; }},
        {"sizes: 12 bytes at", 2, [](ClusterBuild& b) { b.into = {}, b.sizes = ClusterBuild::Sizes{1, 1u << 20}; }},
        {"overlap, and nothing orders its builds", 2, [](ClusterBuild& b) { b.into = {}, b.sizes = ClusterBuild::Sizes{1, 0}; }},
    };
    for (const Case& c : cases) {
        Fixture f;
        Clusters w(f.d());
        auto r = w.run([&](PassEncoder* e, uint32_t p) {
            if (p != c.pass) return false;
            w.make(e, p, c.change);
            return true;
        });
        EXPECT_EQ(r->state(), RecordingState::Refused) << c.says;
        EXPECT_NE(r->refusal().find(c.says), std::string::npos) << "want '" << c.says << "': " << r->refusal();
        EXPECT_EQ(f.d().errorCount(), 1u) << c.says << ": counted once";
    }
    // What the calls for structures of triangles say of one over clusters.
    const auto other = [](const char* says, uint32_t pass, const std::function<void(Clusters&, PassEncoder*)>& what) {
        Fixture f;
        Clusters w(f.d());
        auto r = w.run([&](PassEncoder* e, uint32_t p) { return p == pass && (what(w, e), true); });
        EXPECT_NE(r->refusal().find(says), std::string::npos) << "want '" << says << "': " << r->refusal();
    };
    other("nothing refits, measures or compacts", 3, [](Clusters& w, PassEncoder* e) {
        const TriangleData tri[1] = {{BuildSource::slot(2), BuildSource::slot(2), {}}};
        static const StructureDesc small{.triangles = {{.vertices = 3, .triangles = 1, .stride = 12}}};
        const BottomBuild one[1] = {{&small, tri, w.of(0, 512), {}, 1, 0}};
        e->buildBottom(one);
    });
    other("buildClusters: ", 0, [](Clusters& w, PassEncoder* e) { w.make(e, 1); });
}

// A structure over clusters holds their addresses: the slots that they lie in are asked for as those that a top-level one names.
TEST(Clusters, RaysReadTheSlotsOfTheClustersToo) {
    for (bool read : {true, false}) {
        Fixture f;
        Clusters c(f.d());
        Builder& g = c.g;
        const uint32_t more = g.scratch(256);
        if (read) g.compute({{c.set, R, kStageCompute}, {c.bottom, R, kStageCompute}, {c.filled, R, kStageCompute}, {more, W, kStageCompute}});
        else g.compute({{c.set, R, kStageCompute}, {c.bottom, R, kStageCompute}, {more, W, kStageCompute}});
        auto r = c.run([&](PassEncoder* e, uint32_t p) {
            if (p == 6) EXPECT_NE(e->handle(0), 0u);
            return false;
        });
        EXPECT_EQ(f.submit(r), read);
        if (read) EXPECT_EQ(r->refusal(), "");
        else EXPECT_NE(r->refusal().find("which names clusters in slot 1: the pass does not Read them"), std::string::npos) << r->refusal();
    }
    // Written again after the structure over them was built.
    Fixture f;
    Clusters c(f.d());
    c.g.build({{c.filled, W, kStageStructure}, {c.scratch, W, kStageStructure}, {c.lists, R, kStageStructure | kStageIndirect}, {c.points, R, kStageStructure}, {c.templates, R, kStageStructure}});
    c.g.compute({{c.set, R, kStageCompute}, {c.bottom, R, kStageCompute}, {c.filled, R, kStageCompute}, {c.g.scratch(256), W, kStageCompute}});
    auto r = c.run([&](PassEncoder* e, uint32_t p) {
        if (p == 6) c.make(e, 2);
        return p >= 6;
    });
    EXPECT_FALSE(f.submit(r));
    EXPECT_NE(r->refusal().find("which names clusters in slot 1: pass 6 wrote that slot since"), std::string::npos) << r->refusal();
}

// Which clusters structures of one slot are over: two of them, A and B, and the slots that their clusters lie in. A pass
// builds in the first use with the second as scratch and the third to tell it, over what the rest hold.
struct TwoOver {
    Fixture& f;
    std::shared_ptr<Frame> frame = f.admit();
    ClusterSizes z = f.d().clusterSizes(kUnder);
    uint64_t each = (z.each + 255) / 256 * 256, of = 256;
    StructureSizes top = f.d().structureSizes(kTop);
    using Step = std::function<void(PassEncoder*)>;
    struct Graph {
        TwoOver& w;
        Builder g;
        uint32_t both = g.structure(2 * w.each, 700), first = g.structure(w.of, 701), second, lists = g.scratch(1024);
        std::vector<Step> steps{{}};
        explicit Graph(TwoOver& w, bool two = true, bool carried = false) : w(w), second(two ? g.structure(w.of, 702) : first) {
            for (uint32_t s : {both, first, second}) g.slot(s).kept = true, g.slot(s).carried = carried;
            g.compute({{lists, W, kStageCompute}});
        }
        uint32_t scratch() { return g.scratch(std::max(w.z.scratch, w.top.build)); }
        void fill(uint32_t s) { g.build({{s, W, kStageStructure}, {scratch(), W, kStageStructure}}), steps.push_back({}); }
        // Each structure by its place, over the clusters in the use `over`: 3 the first given slot, 4 the other. A call each.
        void build(std::vector<std::pair<uint32_t, uint32_t>> what, uint32_t a, uint32_t b = ~0u, Access how = W) {
            const uint32_t told = kStageStructure | kStageIndirect, x = scratch();
            if (b == ~0u) g.build({{both, how, kStageStructure}, {x, W, kStageStructure}, {lists, R, told}, {a, R, kStageStructure}});
            else g.build({{both, how, kStageStructure}, {x, W, kStageStructure}, {lists, R, told}, {a, R, kStageStructure}, {b, R, kStageStructure}});
            steps.push_back([this, what](PassEncoder* e) {
                for (const auto& [at, over] : what) {
                    const StructurePlace into[1] = {{0, at * w.each, w.each, true}}, from[1] = {{over, 0, w.of, true}};
                    ClusterBuild one[1];
                    one[0].desc = &kUnder, one[0].records = BuildSource::slot(2), one[0].places = BuildSource::slot(2, 256);
                    one[0].into = into, one[0].from = from, one[0].scratch = 1;
                    e->buildClusters(one);
                }
            });
        }
        // A structure over both, and rays that ask it with these clusters' slots beside.
        void ask(std::vector<uint32_t> clusters) {
            const uint32_t set = g.structure(w.top.structure);
            g.build({{set, W, kStageStructure}, {both, R, kStageStructure}, {scratch(), W, kStageStructure}, {g.recorded(4 * w.f.d().facts().rays.instanceBytes), R, kStageStructure}});
            steps.push_back([this](PassEncoder* e) {
                Instance in[2];
                for (uint32_t k : {0u, 1u}) in[k].structure = {1, k * w.each, w.each, true};
                e->buildTop({&kTop, 0, 2, 0, 3, 0, in, 0, {}});
            });
            const uint32_t out = g.scratch();
            if (clusters.size() == 2) g.compute({{set, R, kStageCompute}, {both, R, kStageCompute}, {clusters[0], R, kStageCompute}, {clusters[1], R, kStageCompute}, {out, W, kStageCompute}});
            else g.compute({{set, R, kStageCompute}, {both, R, kStageCompute}, {clusters[0], R, kStageCompute}, {out, W, kStageCompute}});
            steps.push_back({});
        }
        std::string run() {
            const PassGraph graph = g.build();
            for (const SlotDecl& s : graph.slots)
                if (s.memory == Memory::Stream && !s.recorded) w.frame->stream(s.key, s.bytes);
            auto r = w.f.d().record(w.frame, graph);
            EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
            each_(*r, graph);
            w.f.submit(r);
            return r->refusal();
        }
        void each_(Recording& r, const PassGraph& graph) {
            gpu::each(r, graph, [&](PassEncoder* e, uint32_t p) { if (steps[p]) steps[p](e); });
        }
    };
};
constexpr char kLeftOut[] = "the pass does not Read them";

TEST(Clusters, EveryCallOfAPassIsRemembered) {
    for (const bool all : {true, false}) {
        Fixture f;
        TwoOver w{f};
        TwoOver::Graph g(w);
        g.fill(g.first), g.fill(g.second);
        g.build({{0, 3}, {1, 4}}, g.first, g.second);
        if (all) g.ask({g.first, g.second});
        else g.ask({g.second});
        const std::string said = g.run();
        if (all) EXPECT_EQ(said, "");
        else EXPECT_NE(said.find(kLeftOut), std::string::npos) << said;
        w.frame.reset();
    }
}

TEST(Clusters, WhatWasBuiltAgainIsJudgedByItsLastBuild) {
    for (const bool again : {true, false}) {
        Fixture f;
        TwoOver w{f};
        TwoOver::Graph g(w, false);
        g.fill(g.first);
        g.build({{0, 3}, {1, 3}}, g.first);
        g.ask({g.first});
        g.fill(g.first);
        // One of the two alone leaves the other over clusters that are gone.
        if (again) g.build({{0, 3}, {1, 3}}, g.first);
        else g.build({{0, 3}}, g.first, ~0u, RW);
        g.ask({g.first});
        const std::string said = g.run();
        if (again) EXPECT_EQ(said, "");
        else EXPECT_NE(said.find("wrote that slot since"), std::string::npos) << said;
        w.frame.reset();
    }
    // Over others now: those that it was over are nothing to it.
    Fixture f;
    TwoOver w{f};
    TwoOver::Graph g(w);
    g.fill(g.first), g.fill(g.second);
    g.build({{0, 3}, {1, 3}}, g.first);
    g.build({{0, 3}, {1, 3}}, g.second);
    g.ask({g.second});
    EXPECT_EQ(g.run(), "");
    w.frame.reset();
}

// A graph that builds one structure of a kept slot anew leaves the other, whose clusters are asked for as before: by its own
// passes and by the graphs after it.
TEST(Clusters, AStructureLeftInAKeptSlotKeepsItsClusters) {
    for (const bool all : {true, false})
        for (const bool later : {true, false}) {
            Fixture f;
            TwoOver w{f};
            {
                TwoOver::Graph g(w);
                g.fill(g.first), g.fill(g.second);
                g.build({{0, 3}, {1, 4}}, g.first, g.second);
                ASSERT_EQ(g.run(), "");
            }
            std::string said;
            for (const bool last : {false, true}) {
                if (last && !later) break;
                TwoOver::Graph g(w, true, true);
                g.build({{0, 3}}, g.first, ~0u, RW);
                if (all || last != later) g.ask({g.first, g.second});
                else g.ask({g.first});
                said = g.run();
                if (last != later) ASSERT_EQ(said, "");
            }
            if (all) EXPECT_EQ(said, "");
            else EXPECT_NE(said.find(kLeftOut), std::string::npos) << said;
            w.frame.reset();
        }
}

// Kept structures over kept clusters, asked by a later graph, and a product's.
TEST(Clusters, AProductsStructureIsOverProductsOnly) {
    Fixture f;
    Device& d = f.d();
    const ClusterSizes z = d.clusterSizes(kUnder), c = d.clusterSizes(kFill);
    auto product = f.structureProduct("shape", z.each);
    Builder g;
    const uint32_t made = g.structureProduct(true, z.each), under = g.structure(3 * c.each), scratch = g.scratch(std::max(z.scratch, c.scratch)), lists = g.scratch(1024);
    g.compute({{lists, W, kStageCompute}});
    g.build({{under, W, kStageStructure}, {scratch, W, kStageStructure}});
    g.build({{made, W, kStageStructure}, {scratch, W, kStageStructure}, {lists, R, kStageStructure | kStageIndirect}, {under, R, kStageStructure}});
    Bindings bind;
    bind.slots.resize(4);
    bind.slots[made].product = product;
    auto r = d.record(f.admit(), g.build(), bind);
    each(*r, g.build(), [&](PassEncoder* e, uint32_t p) {
        if (p != 2) return;
        const StructurePlace into[1] = {{0, 0, z.each, true}}, from[1] = {{3, 0, 3 * c.each, true}};
        ClusterBuild one[1];
        one[0].desc = &kUnder, one[0].records = BuildSource::slot(2), one[0].places = BuildSource::slot(2, 256), one[0].into = into, one[0].from = from, one[0].scratch = 1;
        e->buildClusters(one);
    });
    EXPECT_NE(r->refusal().find("a product's structure is over clusters in slot 1, which is the frame's own"), std::string::npos) << r->refusal();
}

// ---- What a top-level structure names, by identity ----------------------------------------------------------------------

// One frame's graph that asks rays of the kept top-level product `top`, binding `bottom` beside it (none: left out).
std::string asking(Fixture& f, const std::shared_ptr<Product>& top, const std::shared_ptr<Product>& bottom, uint64_t topBytes,
                   uint64_t bottomBytes, bool reads = true) {
    Builder g;
    const uint32_t t = g.structureProduct(false, topBytes), out = g.scratch();
    Bindings b;
    b.slots = {{top, 0, nullptr, 0}, {}};
    if (bottom) {
        const uint32_t s = g.structureProduct(false, bottomBytes), other = g.scratch();
        b.slots.push_back({bottom, 0, nullptr, 0}), b.slots.push_back({});
        if (reads) g.compute({{t, R, kStageCompute}, {s, R, kStageCompute}, {out, W, kStageCompute}});
        else g.compute({{t, R, kStageCompute}, {out, W, kStageCompute}}), g.compute({{s, R, kStageCompute}, {other, W, kStageCompute}});
        if (reads) g.compute({{other, W, kStageCompute}});
    } else g.compute({{t, R, kStageCompute}, {out, W, kStageCompute}});
    auto frame = f.admit();
    auto r = f.d().record(frame, g.build(), b);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    each(*r, g.build(), [](PassEncoder* e, uint32_t p) {
        if (p == 0) EXPECT_NE(e->handle(0), 0u);
    });
    f.submit(r);
    frame->release();
    f.t->completeAll();
    return r->refusal();
}
void produce(Fixture& f, const std::shared_ptr<Product>& p) {
    Work w(f.d());
    w.bottomPass(w.g.structureProduct(true, w.b.structure));
    auto r = w.record(f.admit(), {.slots = {{p, 0, nullptr, 0}}});
    each(*r, w.g.build(), [&](PassEncoder* e, uint32_t) { w.bottom(e); });
    EXPECT_TRUE(f.submit(r)) << r->refusal();
    f.t->completeAll();
    EXPECT_EQ(p->state(), ProductState::Complete);
}

// The case the design turns on: a bottom-level product goes, another takes its very memory, and the kept top-level
// structure, whose address of it still reads as one, is refused.
TEST(Rays, AStructureWhoseMemoryAnotherTookIsNotTheOneNamed) {
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        Fixture f(c);
        Work w(f.d());
        auto first = f.structureProduct("first", w.b.structure), top = f.structureProduct("set", w.t.structure);
        produce(f, first);
        const uint32_t t = w.g.structureProduct(true, w.t.structure), s = w.g.structureProduct(false, w.b.structure);
        w.topPass(t, s);
        auto r = w.record(f.admit(), {.slots = {{top, 0, nullptr, 0}, {first, 0, nullptr, 0}}});
        each(*r, w.g.build(), [&](PassEncoder* e, uint32_t) { w.top(e); });
        ASSERT_TRUE(f.submit(r)) << r->refusal();
        f.t->completeAll();
        r.reset();

        EXPECT_EQ(asking(f, top, first, w.t.structure, w.b.structure), "");
        EXPECT_NE(asking(f, top, nullptr, w.t.structure, 0).find("names structures in product 'first': the graph binds no slot"),
                  std::string::npos);
        EXPECT_NE(asking(f, top, first, w.t.structure, w.b.structure, false).find("product 'first': the pass does not Read them"),
                  std::string::npos);

        const uint64_t memory = first->location(0).buffer;
        first.reset();
        f.d().reclaim();
        auto second = f.structureProduct("second", w.b.structure);
        ASSERT_EQ(second->location(0).buffer, memory);
        produce(f, second);
        const std::string why = asking(f, top, second, w.t.structure, w.b.structure);
        EXPECT_NE(why.find("product 'first'"), std::string::npos) << why;
        EXPECT_NE(why.find("no slot that still holds them"), std::string::npos) << why;
    }
}

// A retry names the structures it built while the recording it replaces has a segment in flight, which reads the
// addresses of its own: each writes a slot of its recording's alone.
TEST(Rays, WhatNamesStructuresIsWrittenForOneRecording) {
    Fixture f;
    auto frame = f.admit();
    const auto record = [&](uint32_t& names) {
        Work w(f.d());
        const uint32_t s = w.g.structure(w.b.structure, 600), out = w.g.scratch();
        w.bottomPass(s);
        names = w.g.recorded(256);
        w.g.build({{names, R, kStageStructure}, {s, R, kStageStructure}});
        w.g.compute({{names, R, kStageCompute}, {out, W, kStageCompute}});
        w.g.compute({{out, RW, kStageCompute}});
        w.g.lists({0, 3}).segments({0, 1});
        const PassGraph g = w.g.build();
        auto r = w.record(frame);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        PassEncoder* e = r->list(0)->build(0);
        w.bottom(e), e->end();
        e = r->list(0)->build(1);
        const StructurePlace of[1] = {{1, 0, w.b.structure}};
        e->references(of, 0, 8);
        e->end();
        r->list(0)->compute(2)->end();
        EXPECT_TRUE(r->list(0)->end()) << r->refusal();
        return r;
    };
    const auto named = [&](Recording& r, uint32_t slot) {
        uint64_t at = 0;
        std::memcpy(&at, f.t->bytes(r, slot).data() + 8, 8);
        return at;
    };
    uint32_t a = 0, b = 0;
    auto first = record(a);
    const SegmentRef ref{first, 0};
    ASSERT_NE(f.d().submit({&ref, 1}), 0u);
    const uint64_t was = named(*first, a);
    EXPECT_NE(was, 0u);
    first->drop();  // the retry's cause: its second segment is never submitted, its first is on the GPU
    auto retry = record(b);
    EXPECT_NE(named(*retry, b), was) << "the first one's structure is still in use, so this is another";
    EXPECT_EQ(named(*first, a), was);
    EXPECT_EQ(f.d().errorCount(), 0u);
    f.t->completeAll();
}

// The same of kept slots: carried unchanged they are the ones named; written by a later graph they are not, until the
// top-level one is built again.
TEST(Rays, AKeptSlotWrittenAgainIsNotTheOneNamed) {
    Fixture f;
    auto frame = f.admit();
    const auto graph = [&](bool refit, bool rebuildTop) {
        Work w(f.d());
        const uint32_t s = w.g.structure(w.b.structure, 500), t = w.g.structure(w.t.structure, 501), out = w.g.scratch();
        for (uint32_t k : {s, t}) w.g.slot(k).carried = w.g.slot(k).kept = true;
        if (refit)
            w.g.build({{s, RW, kStageStructure}, {w.g.scratch(w.b.refit), W, kStageStructure}}, kPassBuildPinned);
        if (rebuildTop) w.topPass(t, s);
        w.g.compute({{t, R, kStageCompute}, {s, R, kStageCompute}, {out, W, kStageCompute}});
        const PassGraph g = w.g.build();
        auto r = w.record(frame);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        each(*r, g, [&](PassEncoder* e, uint32_t p) {
            if (g.passes[p].kind != PassKind::BuildStructures) return;
            if (g.uses[g.passes[p].firstUse].slot == s) w.bottom(e, StructurePlace{0, 0, w.b.structure});
            else w.top(e);
        });
        f.submit(r);
        return r->refusal();
    };
    {
        Work w(f.d());
        const uint32_t s = w.g.structure(w.b.structure, 500), t = w.g.structure(w.t.structure, 501);
        w.g.slot(s).kept = w.g.slot(t).kept = true;
        w.bottomPass(s), w.topPass(t, s);
        auto r = w.record(frame);
        each(*r, w.g.build(), [&](PassEncoder* e, uint32_t p) { p ? w.top(e) : w.bottom(e); });
        ASSERT_TRUE(f.submit(r)) << r->refusal();
    }
    EXPECT_EQ(graph(false, false), "");
    EXPECT_EQ(graph(true, true), "");
    EXPECT_EQ(graph(false, false), "");
    // Its own graph wrote what it names after it was built: whoever asks next is refused, within that graph or after.
    {
        Work w(f.d());
        const uint32_t s = w.g.structure(w.b.structure, 500), t = w.g.structure(w.t.structure, 501);
        w.g.slot(s).kept = w.g.slot(t).kept = true;
        w.bottomPass(s), w.topPass(t, s);
        w.g.build({{s, RW, kStageStructure}, {w.g.scratch(w.b.refit), W, kStageStructure}}, kPassBuildPinned);
        auto r = w.record(frame);
        each(*r, w.g.build(), [&](PassEncoder* e, uint32_t p) {
            if (p == 1) w.top(e);
            else w.bottom(e, p ? std::optional(StructurePlace{0, 0, w.b.structure}) : std::nullopt);
        });
        ASSERT_TRUE(f.submit(r)) << r->refusal();
    }
    const std::string own = graph(false, false);
    EXPECT_NE(own.find("pass 2 of the graph that built it wrote that slot since"), std::string::npos) << own;
    auto fresh = f.admit();
    std::swap(frame, fresh);
    {
        Work w(f.d());
        const uint32_t s = w.g.structure(w.b.structure, 500), t = w.g.structure(w.t.structure, 501);
        w.g.slot(s).kept = w.g.slot(t).kept = true;
        w.bottomPass(s), w.topPass(t, s);
        auto r = w.record(frame);
        each(*r, w.g.build(), [&](PassEncoder* e, uint32_t p) { p ? w.top(e) : w.bottom(e); });
        ASSERT_TRUE(f.submit(r)) << r->refusal();
    }
    const std::string why = graph(true, false);
    EXPECT_NE(why.find("wrote that slot since"), std::string::npos) << why;
}

TEST(Rays, AProductsStructureNamesProductsOnly) {
    Fixture f;
    Work w(f.d());
    auto top = f.structureProduct("set", w.t.structure);
    const uint32_t t = w.g.structureProduct(true, w.t.structure), s = w.g.structure(w.b.structure);
    w.bottomPass(s), w.topPass(t, s);
    auto r = w.record(f.admit(), {.slots = {{top, 0, nullptr, 0}, {}}});
    each(*r, w.g.build(), [&](PassEncoder* e, uint32_t p) { p ? w.top(e) : w.bottom(e); });
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("which is the frame's own and goes with it"), std::string::npos) << r->refusal();
}

// ---- Memory ---------------------------------------------------------------------------------------------------------------

TEST(Rays, AStructuresMemoryIsChargedKeptResizedAndFreedAsBytesAre) {
    Fixture f;
    Work w(f.d());
    const uint64_t used = f.d().derivedBudget().used();
    auto p = f.structureProduct("limb", w.b.structure);
    EXPECT_EQ(f.d().derivedBudget().used(), used + w.b.structure);
    EXPECT_FALSE(p->resize(0, 2 * w.b.structure)) << "an unproduced one's size may change";
    EXPECT_EQ(f.d().derivedBudget().used(), used + 2 * w.b.structure);
    EXPECT_FALSE(p->resize(0, w.b.structure));
    produce(f, p);
    // Dropped with a frame in flight that asks of it: it goes when that ends, not before (the fixture's lifetimes).
    Builder g;
    g.compute({{g.structureProduct(false, w.b.structure), R, kStageCompute}, {g.scratch(), W, kStageCompute}});
    auto frame = f.admit();
    auto r = f.d().record(frame, g.build(), {.slots = {{p, 0, nullptr, 0}, {}}});
    each(*r, g.build(), [](PassEncoder* e, uint32_t) { EXPECT_NE(e->handle(0), 0u); });
    ASSERT_TRUE(f.submit(r)) << r->refusal();
    frame->release(), frame.reset(), r.reset(), p.reset();
    f.d().reclaim();
    f.t->completeAll();
    f.d().reclaim();
    EXPECT_EQ(f.d().derivedBudget().used(), used);
}

// The driver out of memory for a structure's object, in each call that names one: the recording alone is refused, for
// memory, and nothing of it is submitted; the same work goes through next.
TEST(Rays, MemoryRefusedWhileAPassBuildsRefusesItsRecording) {
    for (uint32_t at = 0; at < 6; ++at) {
        Fixture f;
        const auto once = [&](bool refused) {
            Work w(f.d());
            const uint32_t s = w.g.structure(w.b.structure), t = w.g.structure(w.t.structure), small = w.g.structure(w.b.structure);
            w.bottomPass(s);
            w.g.build({{s, RW, kStageStructure}, {w.g.scratch(w.b.refit), W, kStageStructure}}, kPassBuildPinned);
            w.g.build({{s, R, kStageStructure}, {w.g.readback(8), W, kStageCopy}});
            w.g.build({{s, R, kStageStructure}, {small, W, kStageStructure}});
            w.topPass(t, s);
            w.g.compute({{t, R, kStageCompute}, {s, R, kStageCompute}, {w.g.scratch(), W, kStageCompute}});
            Reservation need;
            need.scratch = 32 * KiB, need.stream = 4 * KiB, need.readback = KiB;
            auto frame = f.d().admit(f.d().frameBudget(), need).frame;
            auto r = w.record(frame);
            ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
            each(*r, w.g.build(), [&](PassEncoder* e, uint32_t p) {
                if (refused && p == at)
                    EXPECT_TRUE(detail::backendOf(f.d()).armNext(detail::BackendImpl::Hook::FailStructure));
                const StructurePlace whole{0, 0, w.b.structure};
                const StructurePlace of[1] = {whole};
                if (p == 0) w.bottom(e);
                if (p == 1) w.bottom(e, whole);
                if (p == 2) e->compactedSizes(of, 1, 0);
                if (p == 3) e->compact(whole, {1, 0, w.b.structure});
                if (p == 4) w.top(e);
                if (p == 5) EXPECT_EQ(e->handle(0) == 0, refused);
            });
            EXPECT_EQ(f.submit(r), !refused) << r->refusal();
            if (refused) {
                EXPECT_EQ(r->refusalKind(), RefusalKind::Physical);
                EXPECT_NE(r->refusal().find("pass " + std::to_string(at)), std::string::npos) << r->refusal();
            }
            EXPECT_EQ(f.d().errorCount(), 0u) << "no error: the device had no memory";
        };
        once(true), once(false);
    }
}

// Lists recorded at once on threads of their own, each building a structure another list then asks.
TEST(Rays, ListsRecordedAtOnceBuildAndAsk) {
    Fixture f;
    Work w(f.d());
    constexpr uint32_t kN = 6;
    for (uint32_t i = 0; i < kN; ++i) {
        const uint32_t s = w.g.structure(w.b.structure), t = w.g.structure(w.t.structure);
        w.bottomPass(s), w.topPass(t, s);
        w.g.compute({{t, R, kStageCompute}, {s, R, kStageCompute}, {w.g.scratch(), W, kStageCompute}});
    }
    std::vector<uint32_t> cuts;
    for (uint32_t p = 1; p < 3 * kN; ++p) cuts.push_back(p);
    w.g.lists(cuts);
    const PassGraph graph = w.g.build();
    Reservation need = f.d().need(graph);
    auto frame = f.d().admit(f.d().frameBudget(), need).frame;
    ASSERT_TRUE(frame);
    auto r = w.record(frame);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    std::vector<std::thread> threads;
    for (uint32_t p = 0; p < 3 * kN; ++p)
        threads.emplace_back([&, p] {
            PassEncoder* e = p % 3 == 2 ? r->list(p)->compute(p) : r->list(p)->build(p);
            ASSERT_TRUE(e);
            if (p % 3 == 0) w.bottom(e);
            if (p % 3 == 1) w.top(e);
            if (p % 3 == 2) EXPECT_NE(e->handle(0), 0u);
            e->end();
            r->list(p)->end();
        });
    for (auto& t : threads) t.join();
    const SegmentRef ref{r, 0};
    EXPECT_NE(f.d().submit({&ref, 1}), 0u) << r->refusal();
}

}  // namespace
}  // namespace palladion::gpu
