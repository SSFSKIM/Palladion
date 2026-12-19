// The complex row's fragment bounds (cost.h: kComplexBoundBlends, kComplexBoundCuts), exact on the sweep's patterns: on
// the trace device, the node's own sizes for crossing_full and stripes at n 4, 16 and 48 (the sweep's one-chunk depth
// frames, 512 x 32, every tile complex) against an independent per-pixel model of the kernel's fragments
// (tier0_resolve_common.slang's Fragments, as tier0's resolve.cpp mirrors it), which also gives the exact blends and
// merges; against the CPU mirror's overflow count; and against each pattern's closed form. Then each rule of the bound
// on a hand-built tile.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>

#include "frame_fixture.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/thread_pool.h"
#include "sweep_patterns.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;

/// The model: per pixel of a 4x4-complex sub-tile, every command of its tile in order, scanned pixel by pixel (cost.cpp
/// walks each command over its columns instead). The bound's rule as cost.h states it, and the kernel's fragment masks
/// (a translucent MASK's split and merge read the masks alone; FILL and ALPHA blend all KF).
struct Model {
  std::uint64_t frag_px = 0, bound_blends = 0, bound_cuts = 0, blends = 0, merges = 0;
};
Model model(const tier0::StripBuffer& fb) {
  constexpr int kf = tier0::kFragments;
  Model out;
  for (std::uint32_t tile : fb.complex) {
    const std::uint32_t* tw = &fb.tiles[std::size_t(tier0::kTileWords) * tile];
    const std::uint32_t first = tw[0], count = tw[1], dbase = tw[2], complex4 = tw[3];
    for (int ly = 0; ly < tier0::kTileRows; ++ly)
      for (int lx = 0; lx < fb.wide_w; ++lx) {
        if (!((complex4 >> (lx / 4)) & 1)) continue;
        ++out.frag_px;
        std::uint64_t fm[kf] = {~0ull, 0, 0, 0, 0, 0}, seen[2] = {0, 0};
        int distinct = 0;
        bool any = false;
        for (std::uint32_t ci = first; ci < first + count; ++ci) {
          const std::uint32_t w0 = fb.commands[2 * ci], off = fb.commands[2 * ci + 1];
          const std::uint32_t op = w0 & 15, x0 = (w0 >> 4) & 63, x1 = (w0 >> 10) & 63;
          if (std::uint32_t(lx) < x0 || std::uint32_t(lx) > x1) continue;
          if (op != tier0::kOpMask) {
            out.bound_blends += kf;
            out.blends += kf;
            continue;
          }
          const std::uint32_t* m = &fb.data[dbase + off + ((std::uint32_t(lx) - x0) * 4 + std::uint32_t(ly)) * 2];
          const std::uint64_t M = std::uint64_t(m[0]) | (std::uint64_t(m[1]) << 32);
          if (!M) continue;
          const bool opaque = (fb.paints[w0 >> 16].flags & tier0::kPaintOpaque) != 0, partial = M != ~0ull;
          const bool known = std::find(seen, seen + distinct, M) != seen + distinct;
          out.bound_blends += opaque || any ? kf : partial && known ? 1u << (distinct - 1) : 1u << distinct;
          if (partial && (opaque || any || !known)) ++out.bound_cuts;
          if (partial && opaque) any = true;
          if (partial && !opaque && !known) {
            if (distinct < 2) seen[distinct++] = M;
            else any = true;
          }
          if (opaque) {  // no sweep pattern paints opaque; the model's fragments are the translucent kernel's
            ADD_FAILURE() << "an opaque paint in a sweep pattern";
            continue;
          }
          std::uint32_t taken = 0;
          for (int f = 0; f < kf; ++f) taken |= (fm[f] ? 1u : 0u) << f;
          const std::uint32_t occupied = taken;
          for (int f = 0; f < kf; ++f) {
            if (!((occupied >> f) & 1)) continue;
            const std::uint64_t in = fm[f] & M, rest = fm[f] & ~M;
            if (!in) continue;
            ++out.blends;
            if (!rest) continue;
            const int g = std::countr_one(taken);
            if (g < kf) {
              taken |= 1u << g;
              fm[g] = in;
              fm[f] = rest;
            } else {
              ++out.merges;
            }
          }
        }
      }
  }
  return out;
}

const Count* count_named(const Sizes& s, const char* name) {
  for (const Count& c : s.counts)
    if (c.name == name) return &c;
  return nullptr;
}

TEST(Overlay2dFragmentBounds, TheNodesBoundsAreExactOnTheSweepsCrossingAndStripes) {
  PathStore res;
  tier0::ThreadPool pool(4);
  for (const char* kind : {"crossing_full", "stripes"})
    for (const std::uint32_t n : {4u, 16u, 48u}) {
      SCOPED_TRACE(std::string(kind) + " n" + std::to_string(n));
      const auto d = pattern(kind, n, 512, 32);
      auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
      FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Keep, 1, 512, 32);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Node* node = nullptr;
      for (const Node& x : f.graph->nodes())
        if (x.kind->id == kKind) node = &x;
      ASSERT_NE(node, nullptr);
      const Implementation& impl = *f.reg->implementation(kKind, kImplementation);
      NodeShape shape;
      shape.kind = kKind;
      shape.ids = true;
      const Fragment frag = impl.exec.plan(std::span<const NodeShape>(&shape, 1), PlanContext{});
      const Node* const nodes[] = {node};
      SizeContext sc{nodes, frag, 512, 32, 0, 0, {}, f.ctx->context()};
      const Sizes s = impl.exec.sizes(sc);
      ASSERT_TRUE(s.error.empty()) << s.error;
      const Count* blends = count_named(s, kComplexBoundBlends);
      const Count* cuts = count_named(s, kComplexBoundCuts);
      ASSERT_TRUE(blends && cuts && blends->worst && cuts->worst);
      EXPECT_FALSE(blends->per_dispatch || cuts->per_dispatch) << "volume counts, a chunk's groups";
      const Section* sec = f.data->find(d->overlay[0]->hash);
      ASSERT_NE(sec, nullptr);
      const tier0::StripBuffer& strips = sec->strips;
      const std::uint64_t px = 512 * 32, groups = 64;
      ASSERT_TRUE(strips.simple.empty()) << "every tile of the pattern is complex";
      ASSERT_EQ(strips.complex.size(), groups);
      const Model m = model(strips);
      EXPECT_EQ(m.frag_px, px) << "every pixel is in a 4x4-complex sub-tile";
      // The node's counts are the model's, and a uniform frame's heaviest group is its 64th.
      EXPECT_EQ(blends->total, m.bound_blends);
      EXPECT_EQ(cuts->total, m.bound_cuts);
      EXPECT_EQ(*blends->worst * groups, blends->total);
      EXPECT_EQ(*cuts->worst * groups, cuts->total);
      // The model's merges are the mirror's.
      tier0::Overlay ov;
      tier0::resolve(strips, pool, ov);
      EXPECT_EQ(m.merges, ov.overflows);
      // The bound bounds: the blends, and the merges an application that can cut makes (at most KF).
      EXPECT_GE(m.bound_blends, m.blends);
      EXPECT_GE(m.bound_cuts * tier0::kFragments, m.merges);
      if (std::string(kind) == "stripes") {
        // Every layer is one path: its mask at a pixel is the same partial mask each time, cutting the one fragment
        // into two at the first layer and covering one of them whole after (one blend an application, no merge).
        EXPECT_EQ(m.bound_blends, n * px);
        EXPECT_EQ(m.bound_cuts, px);
        EXPECT_EQ(m.blends, n * px) << "the bound is exact on stripes";
        EXPECT_EQ(m.merges, 0u);
      } else {
        // Layers alternate rows and columns of shifted stripes, a new partial mask each: 1, 2 and 4 cells meet by the
        // first three, KF from the third distinct mask on; every application can cut.
        EXPECT_EQ(m.bound_blends, (6 * std::uint64_t(n) - 11) * px);
        EXPECT_EQ(m.bound_cuts, n * px);
        EXPECT_GT(m.merges, 0u);
      }
      // Every wide-tile width counts the same pixels: the bound is per pixel.
      tier0::StripBuffer narrow;
      {
        StepList list;
        PathCache cache;
        display_list(*d->overlay[0], 0, d->view->frame_size, 512, 32,
                     [](const ir::Hash&) { return std::span<const std::uint8_t>{}; }, cache, tier0::kFlattenTolerance,
                     list);
        tier0::Config cfg;
        cfg.wide_w = 8;
        tier0::StripBuilder(pool).build(list.list, cfg, narrow);
      }
      const Work w8 = work_of(narrow);
      EXPECT_EQ(w8.complex.bound_blends, blends->total);
      EXPECT_EQ(w8.complex.bound_cuts, cuts->total);
    }
}

// Each rule on one hand-built wide tile whose first 4x4 sub-tile alone is complex. Column 0's four pixels take, in
// order: a translucent partial mask A (1 blend, a cut: a new mask), A again (one of the two cells: 1, no cut), the full
// mask (both cells: 2), a second partial mask B (2, a cut), A again (2 of the 4 cells: 2, no cut), then an opaque A
// (KF, a cut: an opaque mask may merge) and a translucent A (KF, a cut: anything may cut after an opaque partial mask),
// and an empty mask (applyMask returns: nothing). A FILL over columns 0 to 7 blends KF at each pixel of the complex
// sub-tile's four columns and nothing over the simple sub-tile's.
TEST(Overlay2dFragmentBounds, EachRuleOfTheBoundOnAHandBuiltTile) {
  tier0::StripBuffer s;
  s.width = 64;
  s.height = 4;
  s.wide_w = 64;
  s.tiles_x = 1;
  s.tiles_y = 1;
  s.complex = {0};
  s.paints.resize(2);
  s.paints[1].flags = tier0::kPaintOpaque;
  const std::uint64_t A = 0x00000000FFFFFFFFull, B = 0x0F0F0F0F0F0F0F0Full;
  const auto mask = [&](std::uint64_t M, std::uint32_t paint) {
    const std::uint32_t off = std::uint32_t(s.data.size());
    for (int ly = 0; ly < 4; ++ly) {
      s.data.push_back(std::uint32_t(M));
      s.data.push_back(std::uint32_t(M >> 32));
    }
    s.commands.push_back(tier0::kOpMask | (0u << 4) | (0u << 10) | (paint << 16));
    s.commands.push_back(off);
  };
  mask(A, 0);
  mask(A, 0);
  mask(~0ull, 0);
  mask(B, 0);
  mask(A, 0);
  s.commands.push_back(tier0::kOpFill | (0u << 4) | (7u << 10));
  s.commands.push_back(0);
  mask(A, 1);
  mask(A, 0);
  mask(0, 0);
  s.tiles = {0, std::uint32_t(s.commands.size() / 2), 0, 1u};
  const Work w = work_of(s);
  const std::uint64_t kf = tier0::kFragments;
  EXPECT_EQ(w.complex.bound_blends, 4 * (1 + 1 + 2 + 2 + 2 + kf + kf) + 4 * 4 * kf);
  EXPECT_EQ(w.complex.bound_cuts, 4u * 4u);
  EXPECT_EQ(w.complex.worst_bound_blends, w.complex.bound_blends) << "one group";
  // The model agrees on the bound (it fails on the opaque paint by design: the sweep paints none; drop it here).
  s.paints[1].flags = 0;
  const Work wt = work_of(s);
  const Model m = model(s);
  EXPECT_EQ(wt.complex.bound_blends, m.bound_blends);
  EXPECT_EQ(wt.complex.bound_cuts, m.bound_cuts);
  // No complex sub-tile, no count: the simple list's tiles hold none.
  s.tiles[3] = 0;
  EXPECT_EQ(work_of(s).complex.bound_blends, 0u);
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
