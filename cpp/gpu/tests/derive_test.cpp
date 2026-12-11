// The derivation (src/derive.h) without a device: what each pass needs before it, by the obligation model, on each
// API; the memo against a fresh derivation over random graphs; and the shape against the derivation's inputs.
#include "../src/derive.h"
#include "builder.h"
#include "random_graph.h"

#include <gtest/gtest.h>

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
                if (c.kind == detail::Command::Barrier && c.barrier.dep == detail::kFullDep) ++full;
            }
            EXPECT_GE(full, passes);
        }
        // Derived records no full barrier for it.
        std::vector<detail::Command> cmds;
        for (uint32_t l = 0; l < g.lists.size(); ++l)
            detail::lowerList(cmds, g, d, l, SyncMode::Derived, Mutation::None, seeds);
        for (const auto& c : cmds) EXPECT_FALSE(c.kind == detail::Command::Barrier && c.barrier.dep == detail::kFullDep);
    }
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
            const uint32_t which = any(rng) % 6;
            if (which == 0 && !b.uses.empty()) b.uses[any(rng) % b.uses.size()].stages ^= kStageFragment;
            if (which == 1 && !b.uses.empty()) {
                UseDecl& u = b.uses[any(rng) % b.uses.size()];
                u.access = Access((uint32_t(u.access) + 1) % 3);
            }
            if (which == 2) b.slots[any(rng) % b.slots.size()].kept ^= true;
            if (which == 3 && !b.passes.empty()) b.passes[any(rng) % b.passes.size()].flags ^= kPassNoAddress;
            if (which == 4) b.segments.push_back({uint32_t(b.lists.size()), 0});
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

}  // namespace
}  // namespace palladion::gpu
