// The derivation (src/derive.h) without a device: what each pass needs before it, by the obligation model, on each
// API; the memo against a fresh derivation over random graphs; and the shape against the derivation's inputs.
#include "../src/derive.h"
#include "builder.h"
#include "random_graph.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <random>

namespace palladion::gpu {
namespace {

using namespace testing;
using detail::Api;
using detail::Dep;
using detail::Derivation;

const Derivation& derived(const PassGraph& g, Api api) {
    static std::vector<std::shared_ptr<const Derivation>> keep;
    keep.push_back(detail::derive(g, api));
    EXPECT_EQ(keep.back()->invalid, "");
    return *keep.back();
}
Dep all(const detail::PassSync& p) {
    Dep d;
    for (const Dep& x : p.dep) d.merge(x);
    return d;
}

TEST(Derive, ReadAfterWriteInAListIsOneDependencyAndAReadAtTheSameStageIsCovered) {
    Builder b;
    const uint32_t a = b.scratch(), c = b.scratch();
    b.compute({{a, W, kStageCompute}});
    b.compute({{a, R, kStageCompute}, {c, W, kStageCompute}});
    b.compute({{a, R, kStageCompute}});
    b.copy(a, c);
    for (Api api : {Api::Vulkan, Api::Metal}) {
        const Derivation& d = derived(b.build(), api);
        EXPECT_FALSE(all(d.passes[0]).any());
        const Dep d1 = all(d.passes[1]);
        EXPECT_EQ(d1.srcStages, uint32_t(kStageCompute));
        EXPECT_TRUE(d1.srcAccess & detail::kAccShaderWrite);
        EXPECT_FALSE(all(d.passes[2]).any()) << "covered by the dependency before pass 1";
        // The copy reads a at another stage (not covered) and writes c after pass 1 wrote it.
        const Dep d3 = all(d.passes[3]);
        EXPECT_EQ(d3.dstStages, uint32_t(kStageCopy));
        EXPECT_TRUE(d3.srcAccess & detail::kAccShaderWrite);
    }
}

TEST(Derive, AWriteFollowsEveryEarlierReadAndWriteAndNeverReplacesThem) {
    Builder c;
    const uint32_t s = c.scratch(), t = c.scratch();
    c.compute({{s, W, kStageCompute}});          // 0: a write
    c.copy(s, t);                                // 1: a read
    c.fill(s);                                   // 2: a write, after the write and the read
    c.compute({{s, R, kStageCompute}});          // 3: a read, which must see both writes (either may not have run)
    const Derivation& d = derived(c.build(), Api::Vulkan);
    const Dep d2 = all(d.passes[2]);
    EXPECT_EQ(d2.srcStages, uint32_t(kStageCompute | kStageCopy));
    const Dep d3 = all(d.passes[3]);
    EXPECT_EQ(d3.srcStages, uint32_t(kStageCompute | kStageCopy)) << "the earlier write is still an obligation";
}

TEST(Derive, OnMetalCoverageIsPerEncoderAndARenderPassIsAnEncoderOfItsOwn) {
    Builder b;
    const uint32_t a = b.scratch(), t = b.texture();
    b.compute({{a, W, kStageCompute}});                                   // encoder 1
    b.render({{t, W, kStageColorTarget}, {a, R, kStageFragment}});       // encoder 2: a consumer barrier
    b.compute({{a, R, kStageCompute}});                                   // encoder 3: again, coverage reset
    b.compute({{a, R, kStageCompute}});                                   // encoder 3: covered
    const Derivation& m = derived(b.build(), Api::Metal);
    EXPECT_TRUE(m.passes[0].beginsEncoder);
    EXPECT_TRUE(m.passes[1].beginsEncoder);
    EXPECT_TRUE(m.passes[2].beginsEncoder);
    EXPECT_FALSE(m.passes[3].beginsEncoder);
    EXPECT_TRUE(m.passes[1].dep[detail::kEarlierEncoder].any());
    EXPECT_TRUE(m.passes[2].dep[detail::kEarlierEncoder].any());
    EXPECT_FALSE(all(m.passes[3]).any());
    // On Vulkan a barrier's scope runs on: the compute read after the fragment read needs its own (another stage), and
    // the last is covered.
    const Derivation& v = derived(b.build(), Api::Vulkan);
    EXPECT_TRUE(all(v.passes[2]).any());
    EXPECT_FALSE(all(v.passes[3]).any());
}

TEST(Derive, OnVulkanOneBarrierServesEverySlotWhoseObligationsItNames) {
    constexpr uint32_t both = kStageCompute | kStageIndirect;
    Builder b;
    const uint32_t a = b.scratch(), c = b.scratch(), e = b.scratch(), out = b.scratch();
    b.compute({{a, W, kStageCompute}});           // 0, 1: two chains of passes, side by side
    b.compute({{c, W, kStageCompute}});
    b.compute({{a, RW, kStageCompute}});          // 2: waits for both writes
    b.compute({{c, RW, kStageCompute}});          // 3: has nothing left to wait for
    b.compute({{a, R, both}, {e, W, kStageCompute}});  // 4: a stage no barrier has reached
    b.compute({{c, R, both}, {e, RW, kStageCompute}}); // 5: c is served by 4's, but 4 wrote e since
    b.compute({{a, W, kStageCompute}});           // 6: after 4's reads of a, one at a stage 5's barrier does not name
    b.copy(c, out);                               // 7: another stage again
    const Derivation& v = derived(b.build(), Api::Vulkan);
    EXPECT_TRUE(all(v.passes[2]).any());
    EXPECT_FALSE(all(v.passes[3]).any());
    EXPECT_TRUE(all(v.passes[4]).any());
    EXPECT_TRUE(all(v.passes[5]).any());
    EXPECT_EQ(all(v.passes[5]).dstStages, uint32_t(kStageCompute)) << "c's reads were served";
    EXPECT_TRUE(all(v.passes[6]).srcStages & kStageIndirect) << "5's barrier names compute alone";
    EXPECT_TRUE(all(v.passes[7]).dstStages & kStageCopy);
    // A copy on Vulkan has a barrier of its own, even where the one before the pass before it does as much (#343's rule).
    Builder t;
    const uint32_t m = t.scratch(), n = t.scratch(), to = t.scratch(), other = t.scratch();
    t.compute({{m, W, kStageCompute}});
    t.compute({{n, W, kStageCompute}});
    t.copy(m, to);
    t.copy(n, other);
    const Derivation& w = derived(t.build(), Api::Vulkan);
    EXPECT_TRUE(all(w.passes[2]).any());
    EXPECT_TRUE(all(w.passes[3]).any());
    const Derivation& mtl = derived(t.build(), Api::Metal);
    EXPECT_TRUE(all(mtl.passes[2]).any());
    EXPECT_FALSE(all(mtl.passes[3]).any());
    // A slot an earlier graph left something on keeps its own: what that was is known when the graph is recorded.
    Builder s;
    const uint32_t x = s.scratch(), y = s.scratch(), carried = s.scratch();
    s.slot(carried).carried = true;
    s.compute({{x, W, kStageCompute}});
    s.compute({{y, W, kStageCompute}, {carried, R, kStageCompute}});
    s.compute({{x, R, kStageCompute}});
    s.compute({{y, R, kStageCompute}, {carried, W, kStageCompute}});
    const Derivation& k = derived(s.build(), Api::Vulkan);
    EXPECT_TRUE(all(k.passes[2]).any());
    EXPECT_EQ(k.passes[3].seedCount, 1u);
}

TEST(Derive, ADependencyOnAnEarlierListIsKeptApart) {
    Builder b;
    const uint32_t a = b.scratch();
    b.compute({{a, W, kStageCompute}});
    b.compute({{a, R, kStageCompute}});
    const Derivation& d = derived(b.lists({1}).build(), Api::Vulkan);
    EXPECT_FALSE(d.passes[1].dep[detail::kSameEncoder].any());
    EXPECT_TRUE(d.passes[1].dep[detail::kEarlierList].any());
}

TEST(Derive, WhatAnEarlierGraphLeftIsASeedResolvedWhenRecorded) {
    Builder b;
    const uint32_t carried = b.scratch(), product = b.product(false), out = b.scratch();
    b.slot(carried).carried = true;
    b.compute({{carried, R, kStageCompute}, {product, R, kStageCompute}, {out, W, kStageCompute}});
    b.compute({{carried, W, kStageCompute}});
    const Derivation& d = derived(b.build(), Api::Vulkan);
    ASSERT_EQ(d.passes[0].seedCount, 2u);
    EXPECT_TRUE(d.seeds[d.passes[0].firstSeed].writes);
    EXPECT_FALSE(d.seeds[d.passes[0].firstSeed].reads);
    // The write after the read names the seed's writes and reads: it must follow the earlier graph's readers.
    ASSERT_EQ(d.passes[1].seedCount, 1u);
    EXPECT_TRUE(d.seeds[d.passes[1].firstSeed].writes && d.seeds[d.passes[1].firstSeed].reads);
    // And the in-graph read before it.
    EXPECT_TRUE(all(d.passes[1]).srcStages & kStageCompute);
}

TEST(Derive, AReadbackSlotIsMadeVisibleToTheHostAtItsSegmentsEndOnVulkan) {
    Builder b;
    const uint32_t r = b.readback(), s = b.scratch();
    b.compute({{r, W, kStageCompute}});
    b.compute({{s, W, kStageCompute}});
    const Derivation& v = derived(b.lists({1}).segments({1}).build(), Api::Vulkan);
    EXPECT_TRUE(v.segmentHost[0].any());
    EXPECT_EQ(v.segmentHost[0].dstStages, detail::kStageHost);
    EXPECT_FALSE(v.segmentHost[1].any());
    const Derivation& m = derived(b.lists({1}).segments({1}).build(), Api::Metal);
    EXPECT_FALSE(m.segmentHost[0].any());
}

TEST(Lowering, OracleHasAFullDependencyBeforeEveryPass) {
    Builder b;
    const uint32_t a = b.scratch(), c = b.scratch();
    b.compute({{a, W, kStageCompute}});
    b.compute({{c, W, kStageCompute}});
    b.compute({{c, R, kStageCompute}});
    const PassGraph g = b.lists({2}).build();
    for (Api api : {Api::Vulkan, Api::Metal}) {
        const Derivation& d = derived(g, api);
        std::vector<detail::Seed> seeds(g.slots.size());
        for (uint32_t l = 0; l < g.lists.size(); ++l) {
            std::vector<detail::Command> cmds;
            detail::lowerList(cmds, g, d, l, SyncMode::Oracle, Mutation::None, seeds);
            uint32_t passes = 0, full = 0;
            for (const auto& c : cmds) {
                if (c.kind == detail::Command::Pass) ++passes;
                if (c.kind == detail::Command::Barrier && c.barrier.full) ++full;
            }
            EXPECT_GE(full, passes);
        }
        // Derived records no full barrier for it.
        std::vector<detail::Command> cmds;
        for (uint32_t l = 0; l < g.lists.size(); ++l)
            detail::lowerList(cmds, g, d, l, SyncMode::Derived, Mutation::None, seeds);
        for (const auto& c : cmds) EXPECT_FALSE(c.kind == detail::Command::Barrier && c.barrier.full);
    }
}

// Every stage bit the layer defines (pass_graph.h's, to kStagesPhase1, and the host's) is classified here as a transfer
// stage or not, and kTransferStages is exactly the transfer ones: a stage bit added later fails here until it is
// classified, so a new transfer stage cannot miss issue #343's rule (derive.cpp, computeSrc), nor its structural test.
TEST(Lowering, EveryStageBitIsClassifiedAsTransferOrNot) {
    const struct {
        uint32_t bit;
        bool transfer;
    } classified[] = {
        {kStageCompute, false},     {kStageVertex, false}, {kStageFragment, false}, {kStageColorTarget, false},
        {kStageDepthTarget, false}, {kStageCopy, true},    {kStageIndirect, false}, {kStageTile, false},
        {detail::kStageHost, false}, {kStageIndex, false},  {kStageStructure, false},
    };
    uint32_t all = 0, transfer = 0;
    for (const auto& c : classified) {
        EXPECT_EQ(all & c.bit, 0u) << "stage bit " << c.bit << " classified twice";
        all |= c.bit;
        if (c.transfer) transfer |= c.bit;
    }
    EXPECT_EQ(all, kStagesPhase1 | detail::kStageHost | kStageIndex | kStageStructure)
        << "a stage bit is defined and not classified here: classify it as a transfer stage or not, and add a transfer "
           "stage to kTransferStages (derive.h)";
    EXPECT_EQ(transfer, detail::kTransferStages);
}

// Issue #343's rule (derive.cpp, computeSrc): on Vulkan under Derived, a barrier whose source names only the transfer
// stage gains the compute stage with shader-write access; one whose source names another stage is as derived; Metal,
// the Oracle, the upload batch's barrier and a segment's host barrier are unchanged. The masks are written out here.
TEST(Lowering, OnVulkanATransferOnlySourceGainsTheComputeStage) {
    Builder b;
    const uint32_t s0 = b.scratch(), s1 = b.scratch(), s2 = b.scratch(), r = b.readback();
    b.fill(s0);                                            // 0
    b.copy(s0, s1);                                        // 1: after a fill (transfer only)
    b.compute({{s1, R, kStageCompute}, {s2, W, kStageCompute}});  // 2: after a copy (transfer only)
    b.copy(s2, r);                                         // 3: after a kernel (compute only)
    const PassGraph g = b.build();
    const std::vector<detail::Seed> seeds(g.slots.size());
    std::vector<bool> marks;  // the last lowering's widened marks, per barrier
    const auto barriersOf = [&](Api api, SyncMode mode) {
        std::vector<detail::Command> cmds;
        detail::lowerList(cmds, g, derived(g, api), 0, mode, Mutation::None, seeds);
        std::vector<Dep> out;
        marks.clear();
        for (const auto& c : cmds)
            if (c.kind == detail::Command::Barrier) out.push_back(c.barrier.dep), marks.push_back(c.barrier.widened);
        return out;
    };
    using namespace detail;
    const std::vector<Dep> v = barriersOf(Api::Vulkan, SyncMode::Derived);
    ASSERT_EQ(v.size(), 3u);
    EXPECT_EQ(v[0], (Dep{kStageCopy | kStageCompute, kAccCopyWrite | kAccShaderWrite, kStageCopy, kAccCopyRead}));
    EXPECT_EQ(v[1].srcStages, kStageCopy | kStageCompute);
    EXPECT_EQ(v[1].srcAccess, kAccCopyWrite | kAccShaderWrite);
    EXPECT_EQ(v[1].dstStages, kStageCompute);
    EXPECT_EQ(v[2].srcStages, kStageCompute) << "a source naming a stage other than the transfer stage is as derived";
    EXPECT_EQ(v[2].srcAccess, kAccShaderWrite);
    EXPECT_EQ(marks, (std::vector<bool>{true, true, false})) << "the widened marks";
    const std::vector<Dep> m = barriersOf(Api::Metal, SyncMode::Derived);
    EXPECT_TRUE(std::any_of(m.begin(), m.end(), [](const Dep& x) { return x.srcStages == kStageCopy; }))
        << "Metal's transfer-only source is as derived";
    EXPECT_TRUE(std::none_of(marks.begin(), marks.end(), [](bool w) { return w; })) << "Metal marked widened";
    for (const Dep& o : barriersOf(Api::Vulkan, SyncMode::Oracle)) EXPECT_EQ(o, kFullDep);
    std::vector<Command> up;
    lowerUploadBatch(up, Api::Vulkan, SyncMode::Derived, Mutation::None);
    ASSERT_EQ(up.size(), 1u);
    EXPECT_EQ(up[0].barrier.dep.srcStages, kStageCopy) << "the upload batch's barrier is unchanged";
    std::vector<Command> end;
    lowerSegmentEnd(end, derived(g, Api::Vulkan), 0, SyncMode::Derived);
    ASSERT_EQ(end.size(), 1u);
    EXPECT_EQ(end[0].barrier.dep.srcStages, kStageCopy) << "the segment's host barrier is unchanged";
}

// ---- The memo, and the shape against the derivation's inputs --------------------------------------------------------

GenOptions sweepOptions(std::mt19937& rng, bool metal) {
    GenOptions o;
    o.metal = metal;
    std::uniform_int_distribution<int> d(0, 3);
    for (int i = d(rng); i > 0; --i) {
        GenSlot s;
        const int r = d(rng);
        s.role = r == 0 ? GenSlot::Carried : r == 1 ? GenSlot::ProductRead : r == 2 ? GenSlot::ProductMade : GenSlot::Carried;
        s.carriedTexture = s.role == GenSlot::Carried && d(rng) == 0;
        s.key = 500 + uint32_t(i);
        o.required.push_back(s);
    }
    return o;
}

// The derivation's encoder boundaries, pass by pass, are what the public query (pass_graph.h, encoderUseOf) says: per
// list, a SharesCompute pass joins an encoder a SharesCompute pass opened, an Own* pass opens its own, a timestamp ends
// the open one, a hand-off leaves it.
std::vector<bool> beginsByTheQuery(const PassGraph& g) {
    std::vector<bool> out(g.passes.size(), false);
    for (const ListDecl& l : g.lists) {
        bool open = false, openShares = false;
        for (uint32_t p = l.firstPass; p < l.firstPass + l.passCount; ++p) {
            const EncoderUse u = encoderUseOf(g, p, DeviceClass::AppleTile);
            if (u == EncoderUse::Nothing) continue;
            if (u == EncoderUse::EndsEncoder) {
                open = false;
                continue;
            }
            const bool shares = u == EncoderUse::SharesCompute;
            if (!(open && shares && openShares)) out[p] = true, open = true, openShares = shares;
        }
    }
    return out;
}

TEST(Derive, EncoderBoundariesAreThePublicQuerysPassByPass) {
    Builder b;
    const uint32_t a = b.scratch(), t = b.texture(), u = b.texture();
    b.compute({{a, W, kStageCompute}});                                      // 0: opens a compute encoder
    b.copy(a, b.scratch());                                                  // 1: joins it
    b.pass(PassKind::Native, {{a, R, kStageCompute}});                       // 2: a compute encoder of its own
    b.fill(a);                                                               // 3: opens a compute encoder
    b.timestamp();                                                           // 4: ends it
    b.fill(a);                                                               // 5: opens one
    b.pass(PassKind::Native, {{t, W, kStageColorTarget}});                   // 6: a render encoder of its own
    b.render({{u, W, kStageColorTarget}});                                   // 7: another
    b.compute({{a, R, kStageCompute}});                                      // 8: opens a compute encoder
    b.lists({8});                                                            // and is a list's first pass
    const PassGraph g = b.build();
    ASSERT_EQ(validate(g), "");
    const EncoderUse want[] = {EncoderUse::SharesCompute, EncoderUse::SharesCompute, EncoderUse::OwnCompute,
                               EncoderUse::SharesCompute, EncoderUse::EndsEncoder,   EncoderUse::SharesCompute,
                               EncoderUse::OwnRender,     EncoderUse::OwnRender,     EncoderUse::SharesCompute};
    for (uint32_t p = 0; p < g.passes.size(); ++p) {
        EXPECT_EQ(encoderUseOf(g, p, DeviceClass::AppleTile), want[p]) << "pass " << p;
        EXPECT_EQ(encoderUseOf(g, p, DeviceClass::VulkanCore), EncoderUse::NoEncoders) << "pass " << p;
    }
    const Derivation& m = derived(g, Api::Metal);
    const std::vector<bool> begins = beginsByTheQuery(g);
    const bool expected[] = {true, false, true, true, false, true, true, true, true};
    for (uint32_t p = 0; p < g.passes.size(); ++p) {
        EXPECT_EQ(begins[p], expected[p]) << "pass " << p;
        EXPECT_EQ(m.passes[p].beginsEncoder, begins[p]) << "pass " << p;
    }
    // And over the generator's graphs, hand-offs and timestamps among them.
    for (uint32_t seed = 1; seed <= 2000; ++seed) {
        std::mt19937 rng(seed);
        const GenGraph gg = randomGraph(rng, sweepOptions(rng, true));
        const auto d = detail::derive(gg.graph, Api::Metal);
        const std::vector<bool> q = beginsByTheQuery(gg.graph);
        for (uint32_t p = 0; p < gg.graph.passes.size(); ++p)
            ASSERT_EQ(d->passes[p].beginsEncoder, q[p]) << "seed " << seed << ", pass " << p;
    }
}

// What submit asks of a slot (SlotFacts::stages, writes) is what a walk over every use says.
TEST(Derive, ASlotsStagesAndWritesAreThoseOfItsUses) {
    for (uint32_t seed = 1; seed <= 200; ++seed) {
        std::mt19937 rng(seed);
        const GenGraph gg = randomGraph(rng, sweepOptions(rng, false));
        const PassGraph& g = gg.graph;
        const auto of = detail::derive(g, Api::Vulkan);
        const auto& d = *of;
        ASSERT_EQ(d.invalid, "");
        for (uint32_t s = 0; s < g.slots.size(); ++s) {
            std::map<uint32_t, detail::SlotFacts::Stages> stages;
            std::vector<uint32_t> writes;
            for (uint32_t p = 0; p < g.passes.size(); ++p)
                for (uint32_t u = g.passes[p].firstUse; u < g.passes[p].firstUse + g.passes[p].useCount; ++u) {
                    if (g.uses[u].slot != s) continue;
                    detail::SlotFacts::Stages& at = stages[d.segmentOfList[d.listOfPass[p]]];
                    at.all |= g.uses[u].stages;
                    if (g.uses[u].access != Access::Write) at.reads |= g.uses[u].stages;
                    if (g.uses[u].access != Access::Read && (writes.empty() || writes.back() != p)) writes.push_back(p);
                }
            const detail::SlotFacts& f = d.slots[s];
            ASSERT_EQ(f.stages.size(), f.segments.size());
            ASSERT_EQ(f.segments.size(), stages.size());
            for (size_t i = 0; i < f.segments.size(); ++i) EXPECT_EQ(f.stages[i], stages.at(f.segments[i]));
            EXPECT_EQ(f.writes, writes);
        }
    }
}

TEST(Memo, EqualsAFreshDerivationOverRandomGraphs) {
    detail::Memo memo;
    for (uint32_t seed = 1; seed <= 2000; ++seed) {
        std::mt19937 rng(seed);
        for (Api api : {Api::Vulkan, Api::Metal}) {
            const GenGraph gg = randomGraph(rng, sweepOptions(rng, api == Api::Metal));
            ASSERT_EQ(validate(gg.graph), "") << "seed " << seed;
            const auto fresh = detail::derive(gg.graph, api);
            const auto first = memo.get(gg.graph, api);
            const auto again = memo.get(gg.graph, api);
            ASSERT_EQ(*first, *fresh) << "seed " << seed;
            ASSERT_EQ(again.get(), first.get()) << "a shape seen before is one lookup";
        }
    }
    EXPECT_EQ(memo.hits(), 2u * 2000u);
}

// The shape's inputs: everything but sizes, extents, formats and keys (a texture's transient bit is in).
PassGraph projection(PassGraph g) {
    for (SlotDecl& s : g.slots) {
        s.bytes = 0, s.key = 0;
        const uint32_t transient = s.kind == SlotKind::Texture ? s.texture.usage & kTexTransient : 0;
        s.texture = TextureDesc{};
        s.texture.usage = transient;
    }
    return g;
}

TEST(Shape, EqualExactlyWhenTheDerivationsInputsAre) {
    // Pairs drawn so that about half share a shape: the second is the first with its sizes, extents, formats and keys
    // redrawn, then, half the time, one shape field changed. shapeOf agrees with the projection, and graphs of equal
    // shape derive the same.
    uint32_t equal = 0, unequal = 0;
    for (uint32_t seed = 1; seed <= 3000; ++seed) {
        std::mt19937 rng(seed);
        const bool metal = seed % 2;
        const GenGraph gg = randomGraph(rng, sweepOptions(rng, metal));
        PassGraph a = gg.graph, b = gg.graph;
        std::uniform_int_distribution<uint32_t> any(0, 1u << 30);
        for (SlotDecl& s : b.slots) {
            s.key = any(rng), s.bytes = any(rng);
            if (s.kind == SlotKind::Texture) s.texture.width = any(rng) % 4096 + 1, s.texture.layers = any(rng) % 4 + 1;
        }
        if (any(rng) % 2) {
            const uint32_t which = any(rng) % 7;
            if (which == 0 && !b.uses.empty()) b.uses[any(rng) % b.uses.size()].stages ^= kStageFragment;
            if (which == 1 && !b.uses.empty()) {
                UseDecl& u = b.uses[any(rng) % b.uses.size()];
                u.access = Access((uint32_t(u.access) + 1) % 3);
            }
            if (which == 2) b.slots[any(rng) % b.slots.size()].kept ^= true;
            if (which == 3 && !b.passes.empty()) b.passes[any(rng) % b.passes.size()].flags ^= kPassNoAddress;
            if (which == 4) b.segments.push_back({uint32_t(b.lists.size()), 0});
            if (which == 6 && !b.passes.empty()) b.passes[any(rng) % b.passes.size()].tileWidth ^= 16;
            if (which == 5) b.slots[any(rng) % b.slots.size()].texture.usage ^= kTexTransient;
        }
        const bool sameInputs = projection(a) == projection(b);
        const bool sameShape = shapeOf(a) == shapeOf(b);
        ASSERT_EQ(sameShape, sameInputs) << "seed " << seed;
        if (sameShape) {
            ++equal;
            const Api api = metal ? Api::Metal : Api::Vulkan;
            ASSERT_EQ(*detail::derive(a, api), *detail::derive(b, api)) << "seed " << seed;
            ASSERT_EQ(validate(a), validate(b));
        } else {
            ++unequal;
        }
    }
    EXPECT_GT(equal, 1000u);
    EXPECT_GT(unequal, 1000u);
}

// The upload dependency of a range allocated ResidentUsage::Index reaches the index fetch, and only its: without the
// mark the dependency is, on both APIs and in both modes, what it was before the usage existed (written out here), and
// the Oracle's full dependency is the same either way. Under Mutation::Upload there is none either way.
TEST(Lowering, OnlyAnIndexRangesUploadReachesTheIndexFetch) {
    using namespace detail;
    const Dep before{kStageCopy, kAccCopyWrite, kStagesAll, kAccDevice & ~kAccWrites};
    for (Api api : {Api::Vulkan, Api::Metal}) {
        std::vector<Command> bytes, index, oracleBytes, oracleIndex, mutBytes, mutIndex;
        lowerUploadBatch(bytes, api, SyncMode::Derived, Mutation::None);
        lowerUploadBatch(index, api, SyncMode::Derived, Mutation::None, true);
        lowerUploadBatch(oracleBytes, api, SyncMode::Oracle, Mutation::None);
        lowerUploadBatch(oracleIndex, api, SyncMode::Oracle, Mutation::None, true);
        lowerUploadBatch(mutBytes, api, SyncMode::Derived, Mutation::Upload);
        lowerUploadBatch(mutIndex, api, SyncMode::Derived, Mutation::Upload, true);
        ASSERT_EQ(bytes.size(), 1u);
        ASSERT_EQ(index.size(), 1u);
        EXPECT_EQ(bytes[0].barrier.dep, before) << "a Bytes range's upload dependency changed";
        EXPECT_EQ(index[0].barrier.dep,
                  (Dep{kStageCopy, kAccCopyWrite, kStagesAll | kStageIndex, (kAccDevice & ~kAccWrites) | kAccIndexRead}));
        EXPECT_EQ(bytes[0].barrier.kind, index[0].barrier.kind);
        EXPECT_EQ(oracleBytes, oracleIndex);
        ASSERT_EQ(oracleBytes.size(), 1u);
        EXPECT_EQ(oracleBytes[0].barrier.dep, kFullDep);
        EXPECT_TRUE(mutBytes.empty() && mutIndex.empty());
    }
    EXPECT_EQ(transferWaitStages(false), kStagesAll) << "a wait for Bytes ranges' copies changed";
    EXPECT_EQ(transferWaitStages(true), kStagesAll | kStageIndex);
    EXPECT_EQ(accessOf(kStageIndex, true, false), kAccIndexRead);
    EXPECT_EQ(accessOf(kStageIndex, false, true), 0u) << "an index fetch writes nothing";
}

// A pass at which a recording begins to use the queue's memory (gpu.h): one full dependency before the pass and its own
// from outside its encoder gone into it, while what it waits for inside its encoder stays. On Metal it stands at the head
// of the encoder that the pass begins. Dropped, it is an empty mark and the pass keeps what it had.
TEST(Lowering, AQueueHeadIsOneFullDependencyBeforeThePassInPlaceOfItsOwn) {
    using namespace detail;
    Builder b;
    const uint32_t s = b.scratch(), t = b.scratch(), u = b.scratch();
    b.compute({{s, W, kStageCompute}});
    b.render({{s, R, kStageVertex}, {b.texture(), W, kStageColorTarget}});
    b.compute({{s, R, kStageCompute}, {t, W, kStageCompute}});
    b.compute({{t, R, kStageCompute}, {u, W, kStageCompute}});
    const PassGraph g = b.build();
    for (Api api : {Api::Vulkan, Api::Metal}) {
        const Derivation& d = derived(g, api);
        for (uint32_t p = 0; p < g.passes.size(); ++p) {
            std::vector<Command> own, head, dropped;
            const Command before{};  // what the list holds already is not touched
            for (auto* v : {&own, &head, &dropped}) v->push_back(before), lowerPass(*v, d, p, SyncMode::Derived, Mutation::None, {});
            lowerQueueHead(head, 1, api, Mutation::None), lowerQueueHead(dropped, 1, api, Mutation::QueueMemory);
            size_t full = 0, at = 0;
            for (size_t i = 1; i < head.size(); ++i)
                if (head[i].kind == Command::Barrier && head[i].barrier.queue) ++full, at = i;
            ASSERT_EQ(full, 1u);
            EXPECT_EQ(head[0], before);
            EXPECT_EQ(head[at].barrier.dep, kFullDep);
            for (size_t i = 1; i < at; ++i) EXPECT_EQ(head[i].kind, Command::BeginEncoder) << "something runs before it";
            const Barrier::Kind outside = api == Api::Vulkan ? Barrier::Pipeline : Barrier::Consumer;
            for (const Command& c : own)
                if (c.kind != Command::Barrier || c.barrier.kind != outside)
                    EXPECT_NE(std::find(head.begin(), head.end(), c), head.end()) << "the pass lost what it waits for in its encoder";
            for (size_t i = 1; i < head.size(); ++i)
                if (i != at && head[i].kind == Command::Barrier) EXPECT_NE(head[i].barrier.kind, outside) << "a second barrier of its kind";
            EXPECT_EQ(dropped.size(), own.size() + 1);
            for (const Command& c : own) EXPECT_NE(std::find(dropped.begin(), dropped.end(), c), dropped.end());
            for (const Command& c : dropped)
                if (c.kind == Command::Barrier && c.barrier.queue) EXPECT_FALSE(c.barrier.dep.any());
        }
    }
}

}  // namespace
}  // namespace palladion::gpu
