// Acceleration structures (gpu.h, "Rays") on the trace device: who is refused and in what words, what a top-level
// structure names kept true by identity, and lifetimes and charges. What rays meet is the battery's (battery/rays_test.cpp),
// the barriers symcheck_test.cpp's.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "builder.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <functional>
#include <thread>

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024;

struct Fixture {
    std::unique_ptr<TraceDevice> t;
    explicit Fixture(DeviceClass c = DeviceClass::VulkanCore, bool open = true, bool supported = true, uint64_t budget = 256 * KiB) {
        DeviceOptions o;
        o.rays = open;
        o.reclaimThread = false;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = budget;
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
        {"how few hold it is known once that has run", {}, [](PassEncoder* e, Work& w) { e->compact({1, 0, w.b.structure}, {0, 0, w.b.structure - 1}); }},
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

// Metal builds anew what it is asked to refit, which takes the room of a build, also where a compacted copy is refitted.
TEST(Rays, ARefitIntoACompactedCopysRoomIsVulkansAlone) {
    for (const DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        Fixture f(c);
        Work w(f.d());
        const uint32_t s = w.g.structure(w.b.structure);
        w.bottomPass(s);
        w.g.build({{s, RW, kStageStructure}, {w.g.scratch(w.b.build), W, kStageStructure}}, kPassBuildPinned);
        const PassGraph graph = w.g.build();
        auto r = w.record(f.d().admit(f.d().frameBudget(), f.d().need(graph)).frame);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        each(*r, graph, [&](PassEncoder* e, uint32_t p) {
            if (!p) return w.bottom(e);
            const TriangleData tri[1] = {w.from()};
            const StructurePlace small{0, 0, w.b.structure - 1};
            const BottomBuild one[1] = {{&kBottom, tri, small, small, 1, 0}};
            e->buildBottom(one);
        });
        const bool metal = c == DeviceClass::AppleTile;
        EXPECT_EQ(f.submit(r), !metal) << r->refusal();
        EXPECT_EQ(r->refusal().find("bytes and takes") != std::string::npos, metal) << r->refusal();
    }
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

// ---- Time -----------------------------------------------------------------------------------------------------------------

// What submit costs the processor grows with the graph's uses and by no product of its numbers. It works under the device's
// lock, for which every thread that records waits, and a frame that shares light with the frames beside it brings all that
// they show: its passes, its slots and what its structures name each grow with them. The time is taken, not a count of steps:
// a count sees the walks that count themselves, and what made submit dear was one that nobody had thought of.
TEST(Rays, SubmitCostsByTheUsesOfAGraph) {
    struct Cost {
        double uses = 0, ns = 1e18;
    };
    // `n` structures, each a product made here, one above that names them all, and `n` passes that ask rays of it.
    const auto submit = [](uint32_t n, Cost& out) {
        for (int again = 0; again < 5; ++again) {
            Fixture f(DeviceClass::VulkanCore, true, true, 64 * 1024 * KiB);
            const StructureDesc over{.instances = n, .top = true};
            const StructureSizes size = f.d().structureSizes(over);
            Work w(f.d());
            std::vector<std::shared_ptr<Product>> made;
            Bindings bind;
            std::vector<U> build, ask;
            const uint32_t top = w.g.structure(size.structure);
            bind.slots.emplace_back();
            build.push_back({top, W, kStageStructure}), ask.push_back({top, R, kStageCompute});
            for (uint32_t k = 0; k < n; ++k) {
                made.push_back(f.structureProduct("limb " + std::to_string(k), w.b.structure));
                const uint32_t s = w.g.structureProduct(true, w.b.structure);
                bind.slots.push_back({made.back(), 0, nullptr, 0});
                w.bottomPass(s), bind.slots.emplace_back();  // and its scratch
                build.push_back({s, R, kStageStructure}), ask.push_back({s, R, kStageCompute});
            }
            build.push_back({w.g.scratch(size.build), W, kStageStructure});
            build.push_back({w.g.recorded(n * f.d().facts().rays.instanceBytes), R, kStageStructure});
            ask.push_back({w.g.scratch(), W, kStageCompute});
            w.g.pass(PassKind::BuildStructures, build);
            for (uint32_t k = 0; k < n; ++k) w.g.pass(PassKind::Compute, ask);
            const PassGraph g = w.g.build();
            Reservation r;
            r.scratch = 16 * 1024 * KiB, r.stream = 1024 * KiB;
            Admission a = f.d().admit(f.d().frameBudget(), r);
            ASSERT_TRUE(a.frame) << a.what;
            auto rec = w.record(a.frame, bind);
            each(*rec, g, [&](PassEncoder* e, uint32_t p) {
                if (p < n) return w.bottom(e);
                if (p > n) return;
                std::vector<Instance> in(n);
                for (uint32_t k = 0; k < n; ++k) in[k].structure = {1 + k, 0, w.b.structure};
                e->buildTop({&over, 0, n + 1, 0, n + 2, 0, in});
            });
            for (uint32_t l = 0; l < rec->lists(); ++l) rec->list(l)->end();
            const SegmentRef ref{rec, 0};
            timespec from{}, to{};
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &from);
            const Serial serial = f.d().submit({&ref, 1});
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &to);
            ASSERT_TRUE(serial) << rec->refusal();
            out.uses = double(g.uses.size()), out.ns = std::min(out.ns, double(to.tv_sec - from.tv_sec) * 1e9 + double(to.tv_nsec - from.tv_nsec));
        }
    };
    Cost few, many;
    ASSERT_NO_FATAL_FAILURE(submit(32, few));
    ASSERT_NO_FATAL_FAILURE(submit(96, many));
    const double uses = many.uses / few.uses, ns = many.ns / few.ns;
    std::printf("[gpu] submit: %.0f uses in %.0f us, %.0f in %.0f us: %.1f times the uses in %.1f times the time\n", few.uses, few.ns / 1000, many.uses,
                many.ns / 1000, uses, ns);
    EXPECT_LT(ns, 2 * uses);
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
