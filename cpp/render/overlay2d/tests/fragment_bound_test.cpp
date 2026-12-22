// The complex row's fragment bounds (cost.h: kComplexBoundBlends, kComplexBoundCuts and kComplexDepthThreadBoundCuts),
// exact on the sweep's patterns: on the trace device, the node's own sizes for crossing_full and stripes, translucent
// and opaque, and crossing_sparse (one complex 4x4 sub-tile a wide tile), at n 4, 16 and 48 (512 x 32, every wide
// tile complex) against an
// independent per-pixel model of the kernel's fragments (tier0_resolve_common.slang's Fragments, as tier0's resolve.cpp
// mirrors it), which also gives the exact blends and merges; against the CPU mirror's overflow count; and against each
// pattern's closed form. Then each rule of the bound on a hand-built tile.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <iostream>

#include "frame_fixture.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/thread_pool.h"
#include "sweep_patterns.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;

/// The model: per pixel of a 4x4-complex sub-tile, every command of its tile in order, scanned pixel by pixel (cost.cpp
/// walks each command over its columns instead). The bound's rule as cost.h states it, and the kernel's fragments
/// (tier0_resolve_common.slang's Fragments) in 64-bit masks and fixed.h's colours: a translucent MASK's split and merge
/// read the masks alone; an opaque MASK takes the samples from every fragment, then joins the fragment of its colour, or
/// a free one, or merges into the nearest colour; FILL and ALPHA blend all KF (an opaque full one resets to one).
/// `blends` counts the fragments an application touches: a translucent MASK's occupied ones it covers, else KF; `cuts`
/// the applications that split or merge a fragment (a mask covering an occupied fragment in part), which the bound's
/// cuts must reach.
struct Model {
  std::uint64_t frag_px = 0, bound_blends = 0, bound_cuts = 0, blends = 0, merges = 0, cuts = 0;
  std::uint64_t thread_bound_cuts = 0, thread_cuts = 0;  // the most bound cuts, and cuts, at one pixel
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
        std::uint32_t fc[kf][4] = {};
        int distinct = 0;
        bool any = false;
        std::uint64_t cuts = 0, real_cuts = 0;
        for (std::uint32_t ci = first; ci < first + count; ++ci) {
          const std::uint32_t w0 = fb.commands[2 * ci], off = fb.commands[2 * ci + 1];
          const std::uint32_t op = w0 & 15, x0 = (w0 >> 4) & 63, x1 = (w0 >> 10) & 63, col = std::uint32_t(lx) - x0;
          if (std::uint32_t(lx) < x0 || std::uint32_t(lx) > x1) continue;
          const tier0::Paint& paint = fb.paints[w0 >> 16];
          const bool opaque = (paint.flags & tier0::kPaintOpaque) != 0;
          std::uint32_t c[4];
          std::copy(paint.fixed, paint.fixed + 4, c);
          if (op != tier0::kOpMask) {
            out.bound_blends += kf;
            out.blends += kf;
            const std::uint32_t cov255 =
                op == tier0::kOpAlpha ? (fb.data[dbase + off + col * 2] >> (8 * ly)) & 255 : 255;
            for (std::uint32_t& v : c) v = (v * cov255 + 127) / 255;
            if (opaque && cov255 == 255) {
              std::fill(fm, fm + kf, 0ull);
              fm[0] = ~0ull;
              std::copy(c, c + 4, fc[0]);
              distinct = 0, any = false;  // the bound: one fragment again
            } else {
              for (auto& f : fc) {
                std::uint32_t nc[4];
                tier0::blend_fixed(nc, f, c);
                std::copy(nc, nc + 4, f);
              }
            }
            continue;
          }
          const std::uint32_t* m = &fb.data[dbase + off + (col * 4 + std::uint32_t(ly)) * 2];
          const std::uint64_t M = std::uint64_t(m[0]) | (std::uint64_t(m[1]) << 32);
          if (!M) continue;
          const bool partial = M != ~0ull;
          const bool known = std::find(seen, seen + distinct, M) != seen + distinct;
          out.bound_blends += opaque || any ? kf : partial && known ? 1u << (distinct - 1) : 1u << distinct;
          if (partial && (opaque || any || !known)) ++out.bound_cuts, ++cuts;
          if (partial && opaque) any = true;
          if (!partial && opaque) distinct = 0, any = false;  // the bound: one fragment again
          bool cut = false;
          for (int f = 0; f < kf; ++f) cut |= (fm[f] & M) && (fm[f] & ~M);
          out.cuts += cut ? 1 : 0;
          real_cuts += cut ? 1 : 0;
          if (partial && !opaque && !known) {
            if (distinct < 2) seen[distinct++] = M;
            else any = true;
          }
          if (opaque) {
            out.blends += kf;
            int same = -1, free_slot = -1;
            for (int f = 0; f < kf; ++f) {
              fm[f] &= ~M;
              if (fm[f] && same < 0 && std::equal(fc[f], fc[f] + 4, c)) same = f;
              if (!fm[f] && free_slot < 0) free_slot = f;
            }
            int g = same >= 0 ? same : free_slot;
            if (g < 0) {
              std::uint32_t best = ~0u;
              for (int f = 0; f < kf; ++f)
                if (const std::uint32_t d = tier0::distance_fixed(fc[f], c); d < best) best = d, g = f;
              tier0::mean_fixed(fc[g], std::uint32_t(std::popcount(fm[g])), c, std::uint32_t(std::popcount(M)));
              ++out.merges;
            } else if (g == free_slot) {
              std::copy(c, c + 4, fc[g]);
            }
            fm[g] |= M;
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
            std::uint32_t nc[4];
            tier0::blend_fixed(nc, fc[f], c);
            if (!rest) {
              std::copy(nc, nc + 4, fc[f]);
              continue;
            }
            const int g = std::countr_one(taken);
            if (g < kf) {
              taken |= 1u << g;
              fm[g] = in;
              std::copy(nc, nc + 4, fc[g]);
              fm[f] = rest;
            } else {
              tier0::mean_fixed(fc[f], std::uint32_t(std::popcount(rest)), nc, std::uint32_t(std::popcount(in)));
              ++out.merges;
            }
          }
        }
        out.thread_bound_cuts = std::max(out.thread_bound_cuts, cuts);
        out.thread_cuts = std::max(out.thread_cuts, real_cuts);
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
  Options boundary;
  boundary.form = ResolveForm::Boundary;
  const auto boundary_reg = registry(boundary);
  // A boundary row pricing the deepest thread's bound cuts alone (beside its data words): the node still walks.
  Options depth_only = boundary;
  depth_only.costs.assign(cost_rows().begin(), cost_rows().end());
  for (CostRow& r : depth_only.costs)
    if (r.complex)
      r.complex->counts = {{kComplexDataWords, Cost::Fs::fs(1'700'000'000)},
                           {kComplexDepthThreadBoundCuts, Cost::Fs::fs(1'000'000)}};
  const auto depth_only_reg = registry(depth_only);
  PlanContext apple;
  apple.device_class = gpu::DeviceClass::AppleTile;
  for (const char* kind : {"crossing_full", "stripes", "crossing_full_opaque", "stripes_opaque", "crossing_sparse"})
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
      NodeShape shape;
      shape.kind = kKind;
      shape.ids = true;
      const Node* const nodes[] = {node};
      // Sized under a plan of the boundary cut on apple_tile, whose complex row prices the bounds; under the fused
      // form's plan (the default, whose row prices none) the node counts none.
      const auto sized = [&](const graph::RegistrySnapshot& reg) {
        const Implementation& impl = *reg.implementation(kKind, kImplementation);
        const Fragment frag = impl.exec.plan(std::span<const NodeShape>(&shape, 1), apple);
        SizeContext sc{nodes, frag, 512, 32, 0, 0, {}, f.ctx->context()};
        return impl.exec.sizes(sc);
      };
      const Sizes s = sized(*boundary_reg);
      ASSERT_TRUE(s.error.empty()) << s.error;
      {
        const Sizes fused = sized(*f.reg);
        ASSERT_TRUE(fused.error.empty()) << fused.error;
        const Count* b = count_named(fused, kComplexBoundBlends);
        const Count* k = count_named(fused, kComplexBoundCuts);
        const Count* t = count_named(fused, kComplexDepthThreadBoundCuts);
        ASSERT_TRUE(b && k && t);
        EXPECT_EQ(b->total + k->total + t->total, 0u) << "the fused form's row prices no bound: the node counts none";
      }
      const Sizes depth_sized = sized(*depth_only_reg);
      ASSERT_TRUE(depth_sized.error.empty()) << depth_sized.error;
      const Count* blends = count_named(s, kComplexBoundBlends);
      const Count* cuts = count_named(s, kComplexBoundCuts);
      const Count* depth = count_named(s, kComplexDepthThreadBoundCuts);
      ASSERT_TRUE(blends && cuts && depth && blends->worst && cuts->worst && depth->worst);
      EXPECT_FALSE(blends->per_dispatch || cuts->per_dispatch) << "volume counts, a chunk's groups";
      EXPECT_TRUE(depth->per_dispatch) << "a depth, once a dispatch";
      const Section* sec = f.data->find(d->overlay[0]->hash);
      ASSERT_NE(sec, nullptr);
      const tier0::StripBuffer& strips = sec->strips;
      const std::uint64_t px = 512 * 32, groups = 64;
      ASSERT_TRUE(strips.simple.empty()) << "every tile of the pattern is complex";
      ASSERT_EQ(strips.complex.size(), groups);
      const Model m = model(strips);
      const std::string k = kind;
      const bool sparse = k == "crossing_sparse";  // one complex 4 x 4 sub-tile a wide tile
      EXPECT_EQ(m.frag_px, sparse ? 16 * groups : px) << "the pixels of the 4x4-complex sub-tiles";
      // The node's counts are the model's, and a uniform frame's heaviest group is its 64th.
      EXPECT_EQ(blends->total, m.bound_blends);
      EXPECT_EQ(cuts->total, m.bound_cuts);
      EXPECT_EQ(*blends->worst * groups, blends->total);
      EXPECT_EQ(*cuts->worst * groups, cuts->total);
      // The deepest thread's cuts are the model's deepest pixel's, total and worst alike, under a row pricing them alone
      // too.
      EXPECT_EQ(depth->total, m.thread_bound_cuts);
      EXPECT_EQ(*depth->worst, m.thread_bound_cuts);
      EXPECT_EQ(count_named(depth_sized, kComplexDepthThreadBoundCuts)->total, m.thread_bound_cuts);
      // The model's merges are the mirror's.
      tier0::Overlay ov;
      tier0::resolve(strips, pool, ov);
      EXPECT_EQ(m.merges, ov.overflows);
      // The bound bounds: the blends, and the merges an application that can cut makes (at most KF).
      EXPECT_GE(m.bound_blends, m.blends);
      EXPECT_GE(m.bound_cuts * tier0::kFragments, m.merges);
      EXPECT_GE(m.bound_cuts, m.cuts) << "every application that splits or merges is a bound cut";
      EXPECT_GE(m.thread_bound_cuts, m.thread_cuts) << "and at the deepest pixel";
      if (sparse) {
        // Two squares half a pixel apart, alternating: where one square's edge halves a pixel the other covers it whole
        // or not at all, so a pixel sees one partial mask, cut once and then seen; nothing merges.
        EXPECT_EQ(m.thread_bound_cuts, 1u);
        EXPECT_LE(m.bound_cuts, 2 * m.frag_px);
        EXPECT_EQ(m.merges, 0u);
      } else if (k.ends_with("_opaque")) {
        // Every application is an opaque partial mask: KF blends and a cut each. Stripes' one colour reuses its
        // fragment (no merge); crossing's merges are the mirror's, whatever their count.
        EXPECT_EQ(m.bound_blends, tier0::kFragments * n * px);
        EXPECT_EQ(m.bound_cuts, n * px);
        EXPECT_EQ(m.thread_bound_cuts, n);
        EXPECT_EQ(m.blends, m.bound_blends) << "the bound is exact on opaque masks";
        if (k == "stripes_opaque") EXPECT_EQ(m.merges, 0u);
        std::cout << "[ info     ] " << k << " n" << n << ": merges " << m.merges << " over " << px << " px\n";
      } else if (k == "stripes") {
        // Every layer is one path: its mask at a pixel is the same partial mask each time, cutting the one fragment
        // into two at the first layer and covering one of them whole after (one blend an application, no merge).
        EXPECT_EQ(m.bound_blends, n * px);
        EXPECT_EQ(m.bound_cuts, px);
        EXPECT_EQ(m.thread_bound_cuts, 1u);
        EXPECT_EQ(m.blends, n * px) << "the bound is exact on stripes";
        EXPECT_EQ(m.merges, 0u);
      } else {
        // Layers alternate rows and columns of shifted stripes, a new partial mask each: 1, 2 and 4 cells meet by the
        // first three, KF from the third distinct mask on; every application can cut.
        EXPECT_EQ(m.bound_blends, (6 * std::uint64_t(n) - 11) * px);
        EXPECT_EQ(m.bound_cuts, n * px);
        EXPECT_EQ(m.thread_bound_cuts, n);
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
      EXPECT_EQ(w8.complex.worst_thread_bound_cuts, depth->total);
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
  EXPECT_EQ(w.complex.worst_thread_bound_cuts, 4u) << "each of column 0's pixels: A, B, the opaque A and the A after";
  EXPECT_EQ(w.complex.worst_bound_blends, w.complex.bound_blends) << "one group";
  // The model agrees on the bound, and its merges are the mirror's.
  const Model m = model(s);
  EXPECT_EQ(w.complex.bound_blends, m.bound_blends);
  EXPECT_EQ(w.complex.bound_cuts, m.bound_cuts);
  EXPECT_EQ(w.complex.worst_thread_bound_cuts, m.thread_bound_cuts);
  {
    tier0::ThreadPool pool(1);
    tier0::Overlay ov;
    tier0::resolve(s, pool, ov);
    EXPECT_EQ(m.merges, ov.overflows);
  }
  // No complex sub-tile, no count: the simple list's tiles hold none.
  s.tiles[3] = 0;
  EXPECT_EQ(work_of(s).complex.bound_blends, 0u);
}

// An opaque full paint (applyAll's and applyMask's opaque paths) leaves a pixel one fragment, so a mask seen before it
// cuts again after it: on one 4x4-complex sub-tile, each order below of translucent and opaque paints, every command
// over the sub-tile's four columns, the bound's cuts reach every application that splits or merges a fragment, the
// node's bound is the model's, and the model's merges are the mirror's.
TEST(Overlay2dFragmentBounds, AnOpaqueFullPaintForgetsTheMasksBeforeIt) {
  const std::uint64_t A = 0x00000000FFFFFFFFull, B = 0x0F0F0F0F0F0F0F0Full;
  enum class Op { MaskT, MaskO, FillO, Alpha255O, Alpha128O };
  struct Case {
    const char* name;
    std::vector<std::pair<Op, std::uint64_t>> ops;
    std::uint64_t cuts_a_pixel;  // the model's: what the bound's cuts must reach
  };
  const std::vector<Case> cases{
      {"A, an opaque fill, A", {{Op::MaskT, A}, {Op::FillO, 0}, {Op::MaskT, A}}, 2},
      {"A, an opaque full mask, A", {{Op::MaskT, A}, {Op::MaskO, ~0ull}, {Op::MaskT, A}}, 2},
      {"A, an opaque alpha at 255, A", {{Op::MaskT, A}, {Op::Alpha255O, 0}, {Op::MaskT, A}}, 2},
      {"A, B, an opaque fill, B, A, B",
       {{Op::MaskT, A}, {Op::MaskT, B}, {Op::FillO, 0}, {Op::MaskT, B}, {Op::MaskT, A}, {Op::MaskT, B}},
       4},
      {"opaque A, an opaque fill, A, A", {{Op::MaskO, A}, {Op::FillO, 0}, {Op::MaskT, A}, {Op::MaskT, A}}, 2},
      {"A, an opaque alpha at 128, A", {{Op::MaskT, A}, {Op::Alpha128O, 0}, {Op::MaskT, A}}, 1},
  };
  for (const Case& k : cases) {
    SCOPED_TRACE(k.name);
    tier0::StripBuffer s;
    s.width = 64;
    s.height = 4;
    s.wide_w = 64;
    s.tiles_x = 1;
    s.tiles_y = 1;
    s.complex = {0};
    s.paints.resize(2);
    for (int i = 0; i < 4; ++i) s.paints[0].fixed[i] = 1u << 12, s.paints[1].fixed[i] = 1u << 20;
    s.paints[1].flags = tier0::kPaintOpaque;
    const auto command = [&](std::uint32_t op, std::uint32_t paint, const std::vector<std::uint32_t>& words) {
      const std::uint32_t off = std::uint32_t(s.data.size());
      s.data.insert(s.data.end(), words.begin(), words.end());
      s.commands.push_back(op | (0u << 4) | (3u << 10) | (paint << 16));
      s.commands.push_back(off);
    };
    for (const auto& [op, M] : k.ops) {
      std::vector<std::uint32_t> words;
      if (op == Op::MaskT || op == Op::MaskO)
        for (int i = 0; i < 4 * 4; ++i) words.push_back(std::uint32_t(M)), words.push_back(std::uint32_t(M >> 32));
      if (op == Op::Alpha255O || op == Op::Alpha128O)
        for (int i = 0; i < 4; ++i) words.push_back(op == Op::Alpha255O ? ~0u : 0x80808080u), words.push_back(15u);
      const std::uint32_t code = op == Op::FillO ? tier0::kOpFill : op == Op::MaskT || op == Op::MaskO ? tier0::kOpMask
                                                                                                 : tier0::kOpAlpha;
      command(code, op == Op::MaskT ? 0u : 1u, words);
    }
    s.tiles = {0, std::uint32_t(s.commands.size() / 2), 0, 1u};
    const Work w = work_of(s);
    const Model m = model(s);
    const std::uint64_t px = 4 * 4;
    EXPECT_EQ(m.frag_px, px);
    EXPECT_EQ(m.cuts, k.cuts_a_pixel * px);
    EXPECT_GE(w.complex.bound_cuts, m.cuts) << "the bound's cuts miss a split or merge";
    EXPECT_GE(w.complex.worst_thread_bound_cuts, m.thread_cuts);
    EXPECT_EQ(w.complex.worst_thread_bound_cuts, m.thread_bound_cuts);
    EXPECT_EQ(w.complex.bound_cuts, m.bound_cuts);
    EXPECT_EQ(w.complex.bound_blends, m.bound_blends);
    EXPECT_GE(w.complex.bound_blends, m.blends);
    tier0::ThreadPool pool(1);
    tier0::Overlay ov;
    tier0::resolve(s, pool, ov);
    EXPECT_EQ(m.merges, ov.overflows);
  }
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
