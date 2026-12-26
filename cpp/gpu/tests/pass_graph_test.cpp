// The pass graph's rules (pass_graph.h, `validate`): a refusal for each of the ten, naming it, and an accepted graph
// for each row of the plan's table of cases ("How the cases the composite lists map onto it").
#include "builder.h"

#include <gtest/gtest.h>

#include <string>

namespace palladion::gpu {
namespace {

using namespace testing;

// The verdict starts with "rule <n>:".
void expectRule(const PassGraph& g, int rule) {
    const std::string v = validate(g);
    EXPECT_EQ(v.rfind("rule " + std::to_string(rule) + ":", 0), 0u) << "verdict: " << (v.empty() ? "(accepted)" : v);
}
void expectValid(const PassGraph& g) { EXPECT_EQ(validate(g), "") << "the graph is refused"; }

// ---- Each rule refused ----------------------------------------------------------------------------------------------

TEST(Validate, Rule1ListsAndSegmentsCoverEverythingOnceInOrder) {
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}});
    PassGraph g = b.build();
    expectValid(g);
    PassGraph gap = g;
    gap.lists = {{0, 1}};  // pass 1 in no list
    expectRule(gap, 1);
    PassGraph overlap = g;
    overlap.lists = {{0, 2}, {1, 1}};
    overlap.segments = {{0, 2}};
    expectRule(overlap, 1);
    PassGraph empty = g;
    empty.lists = {{0, 2}, {2, 0}};
    empty.segments = {{0, 2}};
    expectRule(empty, 1);
    PassGraph segs = g;
    segs.segments = {};
    expectRule(segs, 1);
    PassGraph segOrder = g;
    segOrder.lists = {{0, 1}, {1, 1}};
    segOrder.segments = {{1, 1}, {0, 1}};
    expectRule(segOrder, 1);
}

TEST(Validate, Rule2ASlotAppearsOnceInAPass) {
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}, {s, R, kStageCompute}});
    expectRule(b.build(), 2);
}

TEST(Validate, Rule3AFrameLocalSlotNotCarriedIsWrittenFirst) {
    for (Memory m : {Memory::Scratch, Memory::Readback}) {
        Builder b;
        const uint32_t s = b.frame(m, 256, ~0u);
        b.compute({{s, R, kStageCompute}});
        expectRule(b.build(), 3);
        Builder rw;
        const uint32_t t = rw.frame(m, 256, ~0u);
        rw.compute({{t, RW, kStageCompute}});
        expectRule(rw.build(), 3);
    }
    Builder t;
    const uint32_t tex = t.texture();
    t.render({{tex, RW, kStageColorTarget}});
    expectRule(t.build(), 3);
    // Carried: its first use may read.
    Builder c;
    const uint32_t k = c.scratch();
    c.slot(k).carried = true;
    c.compute({{k, R, kStageCompute}});
    expectValid(c.build());
}

TEST(Validate, Rule4AStreamSlotIsOnlyRead) {
    Builder b;
    const uint32_t s = b.stream();
    b.compute({{s, W, kStageCompute}});
    expectRule(b.build(), 4);
    Builder ok;
    const uint32_t t = ok.stream();
    ok.compute({{t, R, kStageCompute}});
    expectValid(ok.build());
}

TEST(Validate, Rule5CarriedAndKeptOnlyOnFrameLocalNonStreamSlots) {
    {
        Builder b;  // a stream slot is neither
        const uint32_t s = b.stream();
        b.slot(s).kept = true;
        b.compute({{s, R, kStageCompute}});
        expectRule(b.build(), 5);
    }
    {
        Builder b;  // a product is neither
        const uint32_t p = b.product(false);
        b.slot(p).carried = true;
        b.compute({{p, R, kStageCompute}});
        expectRule(b.build(), 5);
    }
    {
        Builder b;  // only a slot both carried and kept may have no use
        const uint32_t s = b.scratch();
        b.slot(s).kept = true;
        const uint32_t t = b.scratch();
        b.compute({{t, W, kStageCompute}});
        expectRule(b.build(), 5);
        b.slot(s).carried = true;
        expectValid(b.build());
    }
}

TEST(Validate, Rule6AProductIsReadHereOrWrittenFirstByItsProducer) {
    {
        Builder b;
        const uint32_t p = b.product(false);
        b.compute({{p, W, kStageCompute}});
        expectRule(b.build(), 6);
    }
    {
        Builder b;
        const uint32_t p = b.product(true);
        b.compute({{p, R, kStageCompute}});
        expectRule(b.build(), 6);
    }
    {
        Builder b;  // only a product is produced
        const uint32_t s = b.scratch();
        b.slot(s).produced = true;
        b.compute({{s, W, kStageCompute}});
        expectRule(b.build(), 6);
    }
    {
        Builder b;
        const uint32_t p = b.product(true);
        b.compute({{p, W, kStageCompute}});
        b.compute({{p, RW, kStageCompute}});
        expectValid(b.build());
    }
}

TEST(Validate, Rule7AnEncoderSurfaceIsWrittenFirstHandedOffOnceAndNotUsedAfter) {
    {
        Builder b;  // read first
        const uint32_t s = b.surface();
        b.compute({{s, R, kStageCompute}});
        b.handOff({s});
        expectRule(b.build(), 7);
    }
    {
        Builder b;  // no hand-off
        const uint32_t s = b.surface();
        b.compute({{s, W, kStageCompute}});
        expectRule(b.build(), 7);
    }
    {
        Builder b;  // two
        const uint32_t s = b.surface();
        b.compute({{s, W, kStageCompute}});
        b.handOff({s});
        b.handOff({s});
        expectRule(b.build(), 7);
    }
    {
        Builder b;  // used after
        const uint32_t s = b.surface();
        b.compute({{s, W, kStageCompute}});
        b.handOff({s});
        b.compute({{s, W, kStageCompute}});
        expectRule(b.build(), 7);
    }
}

TEST(Validate, Rule8StagesByKind) {
    auto one = [](PassKind k, Access a, uint32_t stages, bool texture = false) {
        Builder b;
        const uint32_t s = texture ? b.texture() : b.scratch();
        const uint32_t t = b.scratch();
        b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
        b.pass(k, {{s, a, stages}});
        return b.build();
    };
    expectRule(one(PassKind::Compute, R, kStageFragment), 8);
    expectRule(one(PassKind::Compute, R, kStageTile), 8);
    expectRule(one(PassKind::Render, R, kStageCompute), 8);
    expectRule(one(PassKind::Render, R, kStageTile), 8);                    // a Render pass's gives a tile size
    expectRule(one(PassKind::Copy, R, kStageTile), 8);
    expectRule(one(PassKind::Copy, R, kStageCompute), 8);
    expectRule(one(PassKind::Fill, W, kStageCompute), 8);
    expectRule(one(PassKind::Compute, W, kStageIndirect), 8);                // indirect arguments are read
    expectRule(one(PassKind::Render, RW, kStageColorTarget), 8);             // a target is a texture
    expectRule(one(PassKind::Compute, R, kStageCompute | (1u << 8)), 8);    // a stage Phase 1 does not have
    expectRule(one(PassKind::Render, R, kStageIndex), 8);                   // the index stage's slot source: not built
    expectRule(one(PassKind::Compute, R, 0), 8);                            // a use names a stage
    {
        Builder b;  // a timestamp has no use
        const uint32_t s = b.scratch();
        b.compute({{s, W, kStageCompute}});
        b.pass(PassKind::Timestamp, {{s, R, kStageCompute}});
        expectRule(b.build(), 8);
    }
    {
        Builder b;  // a hand-off names surfaces only, as a Read with no stage
        const uint32_t s = b.scratch();
        b.compute({{s, W, kStageCompute}});
        b.handOff({s});
        expectRule(b.build(), 8);
    }
    {
        Builder b;  // a copy is a Read and a Write
        const uint32_t s = b.scratch(), t = b.scratch();
        b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
        b.pass(PassKind::Copy, {{s, W, kStageCopy}, {t, W, kStageCopy}});
        expectRule(b.build(), 8);
    }
    {
        Builder b;  // which keeps nothing of bytes; of a texture the levels it doesn't write
        const uint32_t s = b.scratch(), t = b.scratch(), x = b.texture(kTexCopyDst | kTexStorage);
        b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}, {x, W, kStageCompute}});
        b.pass(PassKind::Copy, {{s, R, kStageCopy}, {x, RW, kStageCopy}});
        EXPECT_FALSE(verify(b.build())) << "a texture may be a ReadWrite";
        b.pass(PassKind::Copy, {{s, R, kStageCopy}, {t, RW, kStageCopy}});
        expectRule(b.build(), 8);
    }
    {
        Builder b;  // not between two textures
        const uint32_t s = b.texture(kTexCopySrc | kTexStorage), t = b.texture(kTexCopyDst | kTexStorage);
        b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
        b.copy(s, t);
        expectRule(b.build(), 8);
    }
    {
        Builder b;  // a fill is one Write of bytes
        const uint32_t s = b.texture();
        b.fill(s);
        expectRule(b.build(), 8);
    }
}

TEST(Validate, ARenderPassGivesATileSizeExactlyWhenItHasATileStage) {
    const auto pass = [](uint32_t stages, uint32_t w, uint32_t h, PassKind k = PassKind::Render) {
        Builder b;
        const uint32_t t = b.texture(), s = b.scratch();
        const uint32_t p = b.pass(k, {{t, W, kStageColorTarget}, {s, W, stages}});
        b.g.passes[p].tileWidth = w, b.g.passes[p].tileHeight = h;
        return b.build();
    };
    expectValid(pass(kStageTile, 16, 16));
    expectValid(pass(kStageFragment | kStageTile, 32, 16));
    expectRule(pass(kStageTile, 0, 0), 8);
    expectRule(pass(kStageTile, 32, 32), 8);  // not measured
    expectRule(pass(kStageTile, 16, 32), 8);
    expectRule(pass(kStageFragment, 16, 16), 8);
    expectRule(pass(kStageTile, 16, 16, PassKind::Native), 8);  // a native pass's tiles are its caller's
    EXPECT_NE(shapeOf(pass(kStageTile, 16, 16)), shapeOf(pass(kStageTile, 32, 16)));
}

TEST(Validate, ANativePassWithATileStageIsValid) {
    // A tile stage in a native pass, which gives no tile size.
    Builder b;
    const uint32_t t = b.texture();
    b.pass(PassKind::Native, {{t, W, kStageColorTarget | kStageTile}});
    expectValid(b.build());
    PassGraph g = b.build();
    EXPECT_TRUE(nativeIsRender(g, 0));
    Builder c;
    const uint32_t s = c.scratch();
    c.pass(PassKind::Native, {{s, W, kStageCompute}});
    EXPECT_FALSE(nativeIsRender(c.build(), 0));
}

TEST(Validate, Rule9APassHandedNoAddressUsesNoBytes) {
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}}, kPassNoAddress);
    expectRule(b.build(), 9);
}

TEST(Validate, Rule10EveryPassWritesATransientTextureAnewARenderOrNativeOne) {
    const uint32_t usage = kTexColorTarget | kTexTransient;
    {
        Builder b;  // kept
        const uint32_t t = b.texture(usage);
        b.slot(t).kept = true;
        b.render({{t, W, kStageColorTarget}});
        expectRule(b.build(), 10);
    }
    {
        Builder b;  // two passes, the second of which reads what the first left
        const uint32_t t = b.texture(usage);
        b.render({{t, W, kStageColorTarget}});
        b.render({{t, RW, kStageColorTarget}});
        expectRule(b.build(), 10);
    }
    {
        Builder b;  // and two that each begin anew
        const uint32_t t = b.texture(usage);
        b.render({{t, W, kStageColorTarget}});
        b.render({{t, W, kStageColorTarget}});
        expectValid(b.build());
    }
    {
        Builder b;  // a compute pass
        const uint32_t t = b.texture(usage | kTexStorage);
        b.compute({{t, W, kStageCompute}});
        expectRule(b.build(), 10);
    }
    {
        Builder b;  // a product's texture
        SlotDecl p;
        p.own = Ownership::SharedDerived, p.kind = SlotKind::Texture, p.produced = true;
        p.texture.format = Format::RGBA8Unorm, p.texture.width = p.texture.height = 8, p.texture.usage = usage;
        const uint32_t t = b.add(p);
        b.render({{t, W, kStageColorTarget}});
        expectRule(b.build(), 10);
    }
}

TEST(Validate, Rule0StructureIsChecked) {
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    PassGraph g = b.build();
    PassGraph badSlot = g;
    badSlot.uses[0].slot = 7;
    expectRule(badSlot, 0);
    PassGraph badRun = g;
    badRun.passes[0].useCount = 2;
    expectRule(badRun, 0);
    PassGraph badMemory = g;
    badMemory.slots.push_back(SlotDecl{});
    badMemory.slots.back().own = Ownership::SharedDerived;
    badMemory.slots.back().memory = Memory::Stream;
    expectRule(badMemory, 0);
}

TEST(Validate, LabelsNameSlotsAndPasses) {
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, R, kStageCompute}});
    GraphLabels labels{{"node pool"}, {"build"}};
    const std::string v = validate(b.build(), labels);
    EXPECT_NE(v.find("'node pool'"), std::string::npos) << v;
}

// ---- The table of cases: each row accepted -------------------------------------------------------------------------

TEST(Cases, RepetitionIsFlattened) {
    // Per shutter step and band: the same three passes, flattened.
    Builder b;
    const uint32_t uniforms = b.stream();
    const uint32_t accum = b.texture(kTexStorage);
    b.compute({{accum, W, kStageCompute}});
    for (int step = 0; step < 3; ++step) {
        const uint32_t pool = b.scratch(4096);
        b.compute({{uniforms, R, kStageCompute}, {pool, W, kStageCompute}});
        b.compute({{pool, R, kStageCompute}, {accum, RW, kStageCompute}});
    }
    expectValid(b.lists({0, 3, 5}).build());
}

TEST(Cases, PartsOfOneSlotAreOrderedWrites) {
    Builder b;
    // Bands writing rows of one product.
    const uint32_t product = b.product(true, 1 << 16);
    b.compute({{product, W, kStageCompute}});
    b.compute({{product, W, kStageCompute}});
    // Counters copied to increasing offsets of one buffer.
    const uint32_t counter = b.scratch(16), counters = b.readback(64);
    for (int i = 0; i < 3; ++i) {
        b.compute({{counter, W, kStageCompute}});
        b.copy(counter, counters);
    }
    // A texture written layer by layer.
    const uint32_t layered = b.texture(kTexStorage);
    b.slot(layered).texture.layers = 4;
    for (int i = 0; i < 4; ++i) b.compute({{layered, W, kStageCompute}});
    // One render target in parts: a Write, then ReadWrite uses that load.
    const uint32_t target = b.texture(kTexColorTarget);
    b.render({{target, W, kStageColorTarget}});
    b.render({{target, RW, kStageColorTarget}});
    expectValid(b.build());
}

TEST(Cases, ASlotTheGpuFillsAndWhetherItSufficed) {
    Builder b;
    const uint32_t pool = b.scratch(1 << 20), demand = b.readback(16);
    b.fill(pool);
    b.compute({{pool, RW, kStageCompute}, {demand, W, kStageCompute}});
    expectValid(b.build());
}

TEST(Cases, APoolOverflowedIsANewGraphCarryingWhatWasKept) {
    Builder first;
    const uint32_t overlay = first.texture(kTexStorage, Format::RGBA8Unorm, 16, 16, 100);
    first.slot(overlay).kept = true;
    const uint32_t pool = first.scratch(1024, 101), demand = first.readback(16, 102);
    first.compute({{overlay, W, kStageCompute}});
    first.compute({{pool, W, kStageCompute}, {demand, W, kStageCompute}});
    expectValid(first.lists({1}).segments({1}).build());
    Builder retry;  // the pool at a new size, not carried; the overlay carried
    const uint32_t o = retry.texture(kTexStorage, Format::RGBA8Unorm, 16, 16, 100);
    retry.slot(o).carried = true;
    const uint32_t p = retry.scratch(4096, 101), d = retry.readback(16, 102);
    retry.compute({{p, W, kStageCompute}, {d, W, kStageCompute}});
    retry.compute({{p, R, kStageCompute}, {o, RW, kStageCompute}});
    expectValid(retry.build());
}

TEST(Cases, AFrameOverManySubmissions) {
    // Known count: several segments in one graph.
    Builder one;
    const uint32_t acc = one.scratch(1024);
    one.compute({{acc, W, kStageCompute}});
    for (int i = 0; i < 3; ++i) one.compute({{acc, RW, kStageCompute}});
    expectValid(one.lists({1, 2, 3}).segments({1, 2, 3}).build());
    // Unknown count: successive graphs, the accumulator kept and carried, a Readback the CPU reads between them.
    Builder g1;
    const uint32_t a1 = g1.scratch(1024, 7), r1 = g1.readback(16, 8);
    g1.slot(a1).kept = true;
    g1.compute({{a1, W, kStageCompute}, {r1, W, kStageCompute}});
    expectValid(g1.build());
    Builder g2;
    const uint32_t a2 = g2.scratch(1024, 7), r2 = g2.readback(16, 8);
    g2.slot(a2).kept = g2.slot(a2).carried = true;
    g2.compute({{a2, RW, kStageCompute}, {r2, W, kStageCompute}});
    expectValid(g2.build());
}

TEST(Cases, AMemoisedProductAndItsHit) {
    Builder producer;
    const uint32_t p = producer.product(true, 4096), s = producer.scratch();
    producer.compute({{s, W, kStageCompute}});
    producer.compute({{s, R, kStageCompute}, {p, W, kStageCompute}});
    expectValid(producer.build());
    Builder hit;  // no producer passes: the product read-only
    const uint32_t q = hit.product(false, 4096), out = hit.scratch();
    hit.compute({{q, R, kStageCompute}, {out, W, kStageCompute}});
    expectValid(hit.build());
}

TEST(Cases, FusedAndUnfusedAreTwoGraphs) {
    Builder fused, unfused;
    const uint32_t a = fused.texture(kTexStorage);
    fused.compute({{a, W, kStageCompute}});
    const uint32_t b1 = unfused.texture(kTexStorage), b2 = unfused.scratch();
    unfused.compute({{b2, W, kStageCompute}});
    unfused.compute({{b2, R, kStageCompute}, {b1, W, kStageCompute}});
    expectValid(fused.build());
    expectValid(unfused.build());
    EXPECT_NE(shapeOf(fused.build()), shapeOf(unfused.build()));
}

TEST(Cases, APassPerBackendIsANativePass) {
    Builder b;
    const uint32_t target = b.texture(kTexColorTarget | kTexStorage), resolved = b.texture(kTexStorage);
    const uint32_t samples = b.texture(kTexColorTarget | kTexTransient);
    b.slot(samples).texture.samples = 4;
    b.pass(PassKind::Native, {{samples, W, kStageColorTarget | kStageTile},
                              {target, W, kStageColorTarget},
                              {resolved, W, kStageTile}});
    expectValid(b.build());
}

TEST(Cases, AttachmentsInTileMemoryAreTransient) {
    Builder b;
    const uint32_t depth = b.texture(kTexDepthTarget | kTexTransient, Format::Depth32Float);
    const uint32_t color = b.texture(kTexColorTarget);
    b.render({{depth, W, kStageDepthTarget}, {color, W, kStageColorTarget}});
    expectValid(b.build());
}

TEST(Cases, APackageKernelIsHandedNoAddress) {
    Builder b;
    const uint32_t in = b.texture(kTexSampled | kTexStorage), out = b.texture(kTexStorage);
    b.compute({{in, W, kStageCompute}});
    b.compute({{in, R, kStageCompute}, {out, W, kStageCompute}}, kPassNoAddress);
    expectValid(b.build());
}

TEST(Cases, TheFusedOutputIntoAnEncodersPlanes) {
    Builder b;
    const uint32_t y = b.surface(Format::R8Unorm), uv = b.surface(Format::RG8Unorm, 8, 8);
    b.compute({{y, W, kStageCompute}, {uv, W, kStageCompute}});
    b.handOff({y, uv});
    expectValid(b.build());
}

TEST(Cases, TimingAPassIsAnotherShape) {
    Builder untimed, timed;
    const uint32_t s = untimed.scratch();
    untimed.compute({{s, W, kStageCompute}});
    const uint32_t t = timed.scratch();
    timed.timestamp();
    timed.compute({{t, W, kStageCompute}});
    timed.timestamp();
    expectValid(untimed.build());
    expectValid(timed.build());
    EXPECT_NE(shapeOf(untimed.build()), shapeOf(timed.build()));
}

// ---- The shape ------------------------------------------------------------------------------------------------------

TEST(Shape, SizesExtentsAndKeysAreNotInIt) {
    Builder b;
    const uint32_t s = b.scratch(256, 1), t = b.texture(kTexStorage, Format::RGBA8Unorm, 16, 16, 2);
    b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    PassGraph g = b.build();
    PassGraph h = g;
    h.slots[0].bytes = 1 << 20, h.slots[0].key = 99;
    h.slots[1].texture.width = 4096, h.slots[1].texture.format = Format::R32Float, h.slots[1].key = 98;
    EXPECT_NE(g, h);
    EXPECT_EQ(shapeOf(g), shapeOf(h));
    // The transient bit is: a transient texture's memory is another shape's.
    h.slots[1].texture.usage |= kTexTransient;
    EXPECT_NE(shapeOf(g), shapeOf(h));
}

// The pinned kind of an indexed draw's declared index read (kPassIndexPinned): a flag a Render pass alone may carry
// (rules 0 and 8), and a part of the shape, so a flagged graph is memoised apart from its unflagged twin, while the
// twin's shape is what it was before the flag existed (an unset bit adds nothing to the words hashed).
TEST(Validate, TheIndexPinnedFlagIsARenderPasssOnly) {
    auto graph = [](PassKind k, uint32_t flags) {
        Builder b;
        const uint32_t t = b.texture(kTexColorTarget);
        if (k == PassKind::Render) b.render({{t, W, kStageColorTarget}}, flags);
        else b.pass(k, {{b.scratch(), W, kStageCompute}}, flags);
        return b.build();
    };
    EXPECT_EQ(validate(graph(PassKind::Render, kPassIndexPinned)), "");
    EXPECT_EQ(validate(graph(PassKind::Render, kPassIndexPinned | kPassNoAddress)), "");
    expectRule(graph(PassKind::Compute, kPassIndexPinned), 8);
    expectRule(graph(PassKind::Native, kPassIndexPinned), 8);
    expectRule(graph(PassKind::Render, 1u << 3), 0);  // still an unknown flag
    EXPECT_NE(shapeOf(graph(PassKind::Render, kPassIndexPinned)), shapeOf(graph(PassKind::Render, 0)));
}

TEST(Validate, BuildPassesAndStructureSlots) {
    auto graph = [](PassKind k, std::initializer_list<U> uses, uint32_t flags = 0) {
        Builder b;  // 0, 1: structures; 2, 3: bytes; all written first
        b.structure(), b.structure(), b.scratch(), b.scratch();
        b.build({{0, W, kStageStructure}, {1, W, kStageStructure}, {2, W, kStageStructure}, {3, W, kStageStructure}});
        b.pass(k, uses, flags);
        return b.build();
    };
    expectValid(graph(PassKind::BuildStructures, {{0, W, kStageStructure}, {1, R, kStageStructure}, {2, R, kStageStructure}, {3, RW, kStageStructure}}));
    expectValid(graph(PassKind::BuildStructures, {{0, RW, kStageStructure}}, kPassBuildPinned));
    expectValid(graph(PassKind::BuildStructures, {{0, R, kStageStructure}, {2, W, kStageCopy}}));
    expectValid(graph(PassKind::Compute, {{0, R, kStageCompute}, {2, W, kStageCompute}}));
    expectRule(graph(PassKind::Compute, {{0, W, kStageCompute}}), 8);
    expectRule(graph(PassKind::Compute, {{0, R, kStageCompute}}, kPassBuildPinned), 8);
    expectRule(graph(PassKind::Compute, {{2, R, kStageStructure}}), 8);
    expectRule(graph(PassKind::Render, {{0, R, kStageFragment}}), 8);
    expectRule(graph(PassKind::Copy, {{0, R, kStageCopy}, {2, W, kStageCopy}}), 8);
    expectRule(graph(PassKind::BuildStructures, {{0, W, kStageStructure}, {2, R, kStageCompute}}), 8);
    expectRule(graph(PassKind::BuildStructures, {{0, W, kStageStructure}, {2, R, kStageCopy}}), 8);
    expectRule(graph(PassKind::BuildStructures, {{0, W, kStageCopy}}), 8);
    // A structure is no more read before it was built than a byte slot is before it was written.
    Builder unbuilt;
    unbuilt.compute({{unbuilt.structure(), R, kStageCompute}});
    expectRule(unbuilt.build(), 3);
    PassGraph surface = graph(PassKind::Compute, {{0, R, kStageCompute}});
    surface.slots[1].own = Ownership::EncoderSurface;
    expectRule(surface, 0);
    PassGraph memory = graph(PassKind::Compute, {{0, R, kStageCompute}});
    memory.slots[0].memory = Memory::Readback;
    expectRule(memory, 0);
    PassGraph bytes = graph(PassKind::Compute, {{0, R, kStageCompute}});
    bytes.slots[1].kind = SlotKind::Bytes;
    EXPECT_NE(shapeOf(graph(PassKind::Compute, {{0, R, kStageCompute}})), shapeOf(bytes));
    EXPECT_EQ(encoderUseOf(graph(PassKind::BuildStructures, {{0, W, kStageStructure}}), 1, DeviceClass::AppleTile), EncoderUse::SharesCompute);
}

}  // namespace
}  // namespace palladion::gpu
