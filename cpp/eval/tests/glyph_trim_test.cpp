// A Glyph's trim (C3 AD8, V1): its outline's visible range by curve count or distance, as a Path2D
// resource's, so that `Write` of an equation reveals it glyph by glyph; and the route of a
// trimmed resource: by its hash where the trim is the whole range at every shutter step of a
// frame, inline elsewhere (path_ops.h draws_as_source, frame_snapshot.cpp).
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <functional>
#include <map>

#include "../src/scene_impl.h"
#include "glyph_tiling.h"
#include "hand_glyphs.h"
#include "palladion/curve/trim.h"
#include "palladion/eval/path_ops.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

/// Sets node `n`'s base value of `id`, replacing one already set.
void set(Package& s, std::uint32_t n, P id, std::vector<double> v) {
  auto& props = s.pkg->composition->nodes[n]->properties;
  for (auto& p : props)
    if (p->id == id) {
      p->value = constant(std::move(v));
      return;
    }
  s.base(n, id, constant(std::move(v)));
}

void trim(Package& s, std::uint32_t n, double a, double b) {
  set(s, n, P::TrimStart, {a});
  set(s, n, P::TrimEnd, {b});
}

void styled(Package& s, std::uint32_t n) {
  set(s, n, P::FillColor, {0.9, 0.8, 0.2});
  set(s, n, P::FillOpacity, {1});
  set(s, n, P::StrokeColor, {0.2, 0.4, 0.9});
  set(s, n, P::StrokeWidth, {0.03});
}

const S::OverlayStep& step(const std::vector<std::uint8_t>& snap, std::uint32_t k = 0) {
  return *root(snap).overlay()->steps()->Get(k);
}

std::vector<std::uint8_t> geometry_bytes(const S::Draw2DT& d) {
  std::vector<std::uint8_t> out{std::uint8_t(d.geometry.type)};
  auto put = [&](const void* p, std::size_t n) {
    out.insert(out.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n);
  };
  if (const auto* g = d.geometry.AsPathGeometry()) put(g->path.get(), sizeof(S::Hash256));
  if (const auto* g = d.geometry.AsInlinePath()) {
    put(g->verbs.data(), g->verbs.size());
    put(g->points.data(), g->points.size() * sizeof(S::Vec2f));
  }
  return out;
}

// ------------------------------------------------------------------ the glyph's trim

void check_outline_trim(S::TrimMode mode) {
  // Each glyph of a typeset equation, trimmed, against a Path2D child of it (so at its placement)
  // whose path is the glyph's outline, trimmed the same: the same geometry evaluated, and the same
  // draws, fill and stroke, entity aside. Ranges at 0 and 1, inside a curve, past both ends.
  Typeset ts(kTilingTex);
  const std::size_t items = ts.content().item_count;
  // The outline bytes the build binds to each glyph's item.
  std::vector<std::vector<std::uint8_t>> outline(items);
  {
    Package probe;
    const auto e = equation(probe, kTilingTex, ts, true, "eq");
    ir::Diagnostics d;
    auto b = build_typeset(probe, {e}, ts, d);
    ASSERT_TRUE(b) << messages(d);
    const auto* nodes = b->container->package()->composition()->nodes();
    const S::TypesetResult* r = b->container->package()->baked()->typeset()->Get(0);
    for (std::size_t k = 0; k < items; ++k) {
      const auto item = nodes->Get(e + 1 + std::uint32_t(k))->kind_as_Glyph()->item();
      const auto bytes = b->container->resource(r->items()->Get(item)->outline().index());
      outline[k].assign(bytes.begin(), bytes.end());
    }
  }
  const std::array<double, 2> ranges[] = {{0, 1}, {0, 0}, {1, 1}, {0, 0.37}, {0.25, 0.8}, {0.6, 1}, {-0.5, 1.5}};
  for (const auto& [a, z] : ranges) {
    SCOPED_TRACE("trim [" + std::to_string(a) + ", " + std::to_string(z) + "]");
    Package s;
    const auto e = equation(s, kTilingTex, ts, true, "eq");
    std::vector<std::uint32_t> paths;
    for (std::size_t k = 0; k < items; ++k) {
      const auto g = e + 1 + std::uint32_t(k);
      styled(s, g);
      trim(s, g, a, z);
      s.pkg->composition->nodes[g]->kind.AsGlyph()->trim_mode = mode;
      const auto p = s.path(g, outline[k]);
      s.pkg->composition->nodes[p]->kind.AsPath2D()->trim_mode = mode;
      styled(s, p);
      trim(s, p, a, z);
      paths.push_back(p);
    }
    ir::Diagnostics d;
    auto b = build_typeset(s, {e}, ts, d);
    ASSERT_TRUE(b) << messages(d);
    auto ev = evaluator(*b);
    ASSERT_TRUE(ev);
    const EvaluatedScene sc = ev->evaluate(0);
    std::size_t cut = 0;
    for (std::size_t k = 0; k < items; ++k) {
      const EvaluatedNode &g = sc.nodes[e + 1 + k], &p = sc.nodes[paths[k]];
      ASSERT_EQ(g.geometry.kind, p.geometry.kind) << k;
      if (g.geometry.kind == NodeGeometry::Kind::Path) {
        EXPECT_EQ(g.geometry.path->verbs, p.geometry.path->verbs) << k;
        EXPECT_EQ(g.geometry.path->points, p.geometry.path->points) << k;
        ++cut;
      } else {
        EXPECT_EQ(g.geometry.resource, p.geometry.resource) << k;
      }
      for (int c = 0; c < 16; ++c) EXPECT_EQ(g.world[c], p.world[c]) << k;
      for (int c = 0; c < 3; ++c) {
        EXPECT_EQ(g.bounds.min[c], p.bounds.min[c]) << k;
        EXPECT_EQ(g.bounds.max[c], p.bounds.max[c]) << k;
      }
    }
    const bool whole = a <= 0 && z >= 1;
    EXPECT_EQ(cut, whole ? 0u : items);
    // Draws in paint order: glyph k's fill and stroke, then its path's.
    const auto snap = snapshot_of(*ev, 0);
    const auto* draws = step(snap).draws();
    ASSERT_EQ(draws->size(), 4 * items);
    for (std::uint32_t k = 0; k < items; ++k)
      for (std::uint32_t j = 0; j < 2; ++j) {
        const auto g = std::unique_ptr<S::Draw2DT>(draws->Get(4 * k + j)->UnPack());
        const auto p = std::unique_ptr<S::Draw2DT>(draws->Get(4 * k + 2 + j)->UnPack());
        EXPECT_EQ(geometry_bytes(*g), geometry_bytes(*p)) << k;
        EXPECT_EQ(g->geometry.type, whole ? S::Geometry2D::PathGeometry : S::Geometry2D::InlinePath) << k;
        for (int c = 0; c < 6; ++c) EXPECT_EQ(g->transform->m()->Get(c), p->transform->m()->Get(c)) << k;
        EXPECT_EQ(std::memcmp(g->paint.AsSolidPaint()->color.get(), p->paint.AsSolidPaint()->color.get(), sizeof(S::Vec4f)),
                  0) << k;
        EXPECT_EQ(g->opacity, p->opacity);
        EXPECT_EQ(g->fill_rule, p->fill_rule);
        EXPECT_EQ(!g->stroke, !p->stroke);
        if (g->stroke && p->stroke) EXPECT_EQ(g->stroke->width, p->stroke->width);
      }
  }
}

TEST(GlyphTrim, EqualsItsOutlineTrimmedAsAPath2DAtItsPlacement) {
  check_outline_trim(S::TrimMode::Proportion);
}

TEST(GlyphTrim, ArcLengthMatchesTheSameOutlineAsAPath2D) {
  check_outline_trim(S::TrimMode::ArcLength);
}

TEST(GlyphTrim, UnknownMetricIsNotSilentlyTreatedAsProportion) {
  Package s;
  const auto g = three_items(s, true).glyphs[0];
  s.pkg->composition->nodes[g]->kind.AsGlyph()->trim_mode = S::TrimMode(7);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("trim_mode: 7, not a member of TrimMode"), std::string::npos) << messages(d);
}

TEST(GlyphTrim, DrawsAsSourceAcrossACreate) {
  // V2's predicate: false while the reveal runs, true at exactly [0, 1] before and after it; the
  // source itself returned there; NaN never the whole range.
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
  const auto h = three_items(s, true);
  const auto p = s.path(0, unit_square());
  const auto rate = manim_smooth(s.b, s.b.param(0)).id;
  for (std::uint32_t n : {p, h.glyphs[2]})
    s.tween(n, P::TrimEnd, iv, constant({0}), constant({1}), S::ClipMode::Absolute, 0, rate);
  auto b = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  PathOpsPrep ops;
  ops.any = true;
  for (std::uint32_t n : {p, h.glyphs[2]}) {
    SCOPED_TRACE(n);
    auto at = [&](std::int64_t frame) { return e->evaluate(frame * s.frame).nodes[n]; };
    for (std::int64_t f : {0, 4}) EXPECT_TRUE(draws_as_source(ops, at(f))) << f;
    for (std::int64_t f : {5, 6, 10, 14}) EXPECT_FALSE(draws_as_source(ops, at(f))) << f;
    for (std::int64_t f : {15, 16, 25}) {
      const EvaluatedNode x = at(f);
      EXPECT_EQ(x[P::TrimStart][0], 0.0);
      EXPECT_EQ(x[P::TrimEnd][0], 1.0) << f;
      EXPECT_TRUE(draws_as_source(ops, x)) << f;
      EXPECT_EQ(x.geometry.kind, NodeGeometry::Kind::PathResource) << f;
    }
    EXPECT_EQ(at(10).geometry.kind, NodeGeometry::Kind::Path);
  }
  auto source = std::make_shared<EvaluatedPath>();
  source->verbs = {0, 1, 1, 4};
  source->points = {0, 0, 1, 0, 1, 1};
  EvaluatedNode node = e->evaluate(16 * s.frame).nodes[p];
  EXPECT_EQ(apply_path_ops(ops, source, node).get(), source.get());
  node.properties[std::size_t(P::TrimStart)][0] = -0.5;
  node.properties[std::size_t(P::TrimEnd)][0] = 2;
  EXPECT_EQ(apply_path_ops(ops, source, node).get(), source.get());
  for (P id : {P::TrimStart, P::TrimEnd}) {
    EvaluatedNode x = e->evaluate(16 * s.frame).nodes[p];
    x.properties[std::size_t(id)][0] = std::nan("");
    EXPECT_FALSE(draws_as_source(ops, x));
    const auto cut = apply_path_ops(ops, source, x);
    EXPECT_NE(cut.get(), source.get());
    EXPECT_TRUE(cut->verbs.empty());
  }
  PathOpsPrep dashed = ops;  // a dash is never the source
  dashed.dash = true;
  EXPECT_FALSE(draws_as_source(dashed, e->evaluate(16 * s.frame).nodes[p]));
  EXPECT_TRUE(draws_as_source(PathOpsPrep{}, e->evaluate(10 * s.frame).nodes[p]));  // nothing declared
}

// ------------------------------------------------------------------ a package with no trim

/// A scene with no trim: paths (a resource and a curve), an equation in glyph form and one in
/// whole form, moving and still.
std::unique_ptr<Built> untrimmed() {
  Package s;
  const auto iv = s.frames(12);
  s.t().root = s.seq({s.frames(3), iv, s.frames(3)});
  const auto sq = s.path(0, unit_square());
  styled(s, sq);
  s.tween(sq, P::Translation, iv, constant({0, 0, 0}), constant({1.5, -0.5, 0}));
  const E t = s.b.param(0);
  const auto c = s.curve(0, t, t * t - 1.0, -1, 1);
  styled(s, c);
  const auto g = three_items(s, true);
  s.tween(g.glyphs[1], P::Translation, iv, constant({0, 0, 0}), constant({0, 1, 0}), S::ClipMode::Absolute, 0,
          manim_smooth(s.b, s.b.param(0)).id);
  const auto w = three_items(s, false);
  set(s, w.node, P::Translation, {0, -2, 0});
  return build_typeset(s, [&](ir::PackageBuild& pb) {
    g.typeset(pb);
    w.typeset(pb);
  });
}

TEST(GlyphTrim, APackageWithNoTrimKeepsItsBytesAndKeys) {
  // Every frame's snapshot bytes and frame key, at 1, 2 and 8 shutter steps, for a scene without a
  // trim, digested; the snapshots' digest is trunk 7ec39866's, recorded on the CPU build machine
  // (the bytes and keys together were trunk ab7a6eca's, before glyph trim, until the keys moved).
  // Arithmetic only (no transcendental op): the same on every IEEE host. A change that means to
  // move these bytes records the new digest it prints. Schema 41 moved both once: a frame without light
  // holds no environment, and the view holds its look.
  auto b = untrimmed();
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  // The keys digested apart: each hashes its snapshot's canonical encoding, which holds a presence
  // byte for every member of a snapshot table, an absent one's included, so the keys move once with
  // each member a table gains (Draw2D.scene_map, C3 V1's view group) while the snapshots keep their bytes.
  std::vector<std::uint8_t> snapshots, keys;
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration() + 2; ++f) {
      const auto snap = snapshot_of(*e, f, steps);
      const ir::Hash k = ir::frame_key(root(snap));
      snapshots.insert(snapshots.end(), snap.begin(), snap.end());
      keys.insert(keys.end(), k.bytes.begin(), k.bytes.end());
    }
  const std::string digest = ir::blake3(snapshots).hex(), key_digest = ir::blake3(keys).hex();
  // The package's own bytes hold the schema version, which a schema change moves at its slot:
  // printed, for a comparison with trunk's at one version, not asserted.
  std::printf("no-trim digests: snapshots %s, keys %s (package %s, schema version %u)\n", digest.c_str(),
              key_digest.c_str(), ir::blake3(b->file).hex().c_str(),
              b->container->package()->schema_version());
  EXPECT_EQ(digest, "1a8fa03a810f49f6c83f28fa4cbb71913a556b9574e4a6a17086c9a1e5877ad2");
  EXPECT_EQ(key_digest, "595e8678a7c21d51fbec673ec42f44fb208f68a8db1cbe3d4ee5588ba6d64c8b");
}

TEST(GlyphTrim, OnlyAResourceWhoseRouteCanSwitchIsACandidate) {
  // A trim track with no clip states nothing: no path operation. A dashed resource is always cut,
  // a constant trim always or never: none is a candidate for the frame's choice of route. A
  // tracked trim is.
  Package s;
  const auto iv = s.frames(4);
  s.t().root = s.seq({iv});
  const auto h = three_items(s, true);
  s.track(h.glyphs[0], P::TrimEnd);
  const auto clipless = s.path(0, unit_square());
  s.track(clipless, P::TrimStart);
  const auto dashed = s.path(0, unit_square());
  auto& dash = s.pkg->composition->nodes[dashed]->kind.AsPath2D()->dash = std::make_unique<S::DashT>();
  dash->count = 4;
  dash->ratio = 0.5;
  const auto partial = s.path(0, unit_square());
  trim(s, partial, 0.2, 0.6);
  trim(s, h.glyphs[1], 0, 1);
  s.tween(h.glyphs[2], P::TrimEnd, iv, constant({0}), constant({1}));
  auto b = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  EXPECT_FALSE(impl.nodes[h.glyphs[0]].ops.any);
  EXPECT_FALSE(impl.nodes[clipless].ops.any);
  for (std::uint32_t n : {dashed, partial, h.glyphs[1], h.glyphs[2]}) EXPECT_TRUE(impl.nodes[n].ops.any) << n;
  EXPECT_EQ(impl.ops_on_resources, std::vector<std::uint32_t>{h.glyphs[2]});
}

// ------------------------------------------------------------------ after the reveal

struct Reveal {
  std::unique_ptr<Built> built;
  std::uint32_t square = 0;
  HandEquation eq;
};

/// A Create of a square (frames 2 to 14) and a Write of a three-item equation glyph by glyph
/// (lagged by 3 frames; the last ends at frame 20), each a tween of TrimEnd from 0 to 1 under
/// Manim's smooth (the SDK's default rate) or linear (Manim's Write's); without `trimmed`, the
/// same scene without the trim tracks.
Reveal reveal(bool trimmed, bool smooth) {
  Package s;
  Reveal r;
  std::vector<std::uint32_t> roots;
  const auto create = s.frames(12);
  roots.push_back(s.seq({s.frames(2), create}));
  r.square = s.path(0, unit_square());
  styled(s, r.square);
  r.eq = three_items(s, true);
  std::vector<std::uint32_t> writes;
  for (std::int64_t k = 0; k < 3; ++k) {
    writes.push_back(s.frames(10));
    roots.push_back(s.seq({s.frames(4 + 3 * k), writes.back()}));
  }
  roots.push_back(s.frames(30));
  s.t().root = s.par(roots);
  if (trimmed) {
    const std::uint32_t rate = smooth ? manim_smooth(s.b, s.b.param(0)).id : kNone;
    s.tween(r.square, P::TrimEnd, create, constant({0}), constant({1}), S::ClipMode::Absolute, 0, rate);
    for (std::size_t k = 0; k < 3; ++k)
      s.tween(r.eq.glyphs[k], P::TrimEnd, writes[k], constant({0}), constant({1}), S::ClipMode::Absolute, 0, rate);
  }
  const HandEquation& eq = r.eq;
  r.built = build_typeset(s, [&](ir::PackageBuild& pb) { eq.typeset(pb); });
  return r;
}

TEST(GlyphTrim, AfterACreateAndAWriteTheTrimHoldsOneAndDrawsAsWithoutIt) {
  for (bool smooth : {true, false}) {
    SCOPED_TRACE(smooth ? "smooth" : "linear");
    const Reveal with = reveal(true, smooth), without = reveal(false, smooth);
    ASSERT_TRUE(with.built && without.built);
    auto ew = evaluator(*with.built), eo = evaluator(*without.built);
    ASSERT_TRUE(ew && eo);
    const std::int64_t frame = kFlicksPerSecond / 60;
    std::vector<std::uint32_t> revealed = with.eq.glyphs;
    revealed.push_back(with.square);
    // What the held clips leave, read from the engine: exactly 1, from the instant each ends.
    const std::map<std::uint32_t, std::int64_t> ends = {
        {with.square, 14}, {with.eq.glyphs[0], 14}, {with.eq.glyphs[1], 17}, {with.eq.glyphs[2], 20}};
    for (const auto& [n, end] : ends)
      for (std::int64_t f : {end, end + 1, std::int64_t(31)}) {
        const double v = ew->evaluate(f * frame).nodes[n][P::TrimEnd][0];
        EXPECT_EQ(std::bit_cast<std::uint64_t>(v), std::bit_cast<std::uint64_t>(1.0)) << "node " << n << " frame " << f;
        EXPECT_EQ(ew->evaluate(f * frame).nodes[n].geometry.kind, NodeGeometry::Kind::PathResource);
      }
    // Mid-reveal it is cut, inline; the frame before the last reveal ends still draws that glyph
    // inline (its shutter steps are before the end).
    EXPECT_NE(snapshot_of(*ew, 10), snapshot_of(*eo, 10));
    for (std::uint32_t steps : {1u, 2u, 8u}) {
      const auto last = snapshot_of(*ew, 19, steps);
      ASSERT_EQ(step(last).draws()->size(), 8u);
      EXPECT_EQ(step(last).draws()->Get(6)->geometry_type(), S::Geometry2D::InlinePath) << steps;
      EXPECT_EQ(step(last).draws()->Get(0)->geometry_type(), S::Geometry2D::PathGeometry) << steps;
    }
    // From there on, byte for byte the scene without the tracks, keys included.
    for (std::uint32_t steps : {1u, 2u, 8u})
      for (std::int64_t f = 20; f < ew->duration() + 2; ++f) {
        EXPECT_EQ(snapshot_of(*ew, f, steps), snapshot_of(*eo, f, steps)) << "frame " << f << " steps " << steps;
        EXPECT_EQ(key_of(*ew, f, steps), key_of(*eo, f, steps)) << "frame " << f << " steps " << steps;
      }
  }
}

TEST(GlyphTrim, AStaticPartialTrimStaysInlineAtEveryInstant) {
  // Constant ranges other than [0, 1] on a path and two glyphs, under motion that makes shutter
  // steps differ: inline at every frame and step. A constant [0, 1] on the third glyph: by hash.
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(2), iv, s.frames(2)});
  const auto h = three_items(s, true);
  const auto p = s.path(0, unit_square());
  styled(s, p);
  trim(s, p, 0.1, 0.7);
  trim(s, h.glyphs[0], 0, 0.5);
  trim(s, h.glyphs[1], 0.25, 1);
  trim(s, h.glyphs[2], 0, 1);
  s.tween(p, P::Translation, iv, constant({0, 0, 0}), constant({1, 1, 0}));
  s.tween(h.glyphs[0], P::Angle, iv, constant({0}), constant({1}));
  auto b = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  std::size_t checked = 0;
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration() + 2; ++f) {
      const auto snap = snapshot_of(*e, f, steps);
      for (std::uint32_t k = 0; k < root(snap).overlay()->steps()->size(); ++k) {
        const auto* draws = step(snap, k).draws();
        ASSERT_EQ(draws->size(), 8u);  // glyphs 0, 1, 2, then the path: a fill and a stroke each
        for (std::uint32_t d = 0; d < 8; ++d)
          EXPECT_EQ(draws->Get(d)->geometry_type(),
                    d / 2 == 2 ? S::Geometry2D::PathGeometry : S::Geometry2D::InlinePath)
              << "frame " << f << " steps " << steps << " step " << k << " draw " << d;
        ++checked;
      }
    }
  EXPECT_GT(checked, 3 * std::size_t(e->duration()));
}

TEST(GlyphTrim, IsRefusedOnEveryKindButAPathAndAGlyph) {
  struct Case {
    const char* kind;
    std::function<std::uint32_t(Package&)> make;
  };
  auto add = [](Package& s, auto table, const char* name) {
    S::NodeKindUnion k;
    k.Set(std::move(table));
    return s.add(std::move(k), 0, name);
  };
  auto style = [] {
    auto st = std::make_unique<S::TextStyleT>();
    st->font_size = 0.5;
    return st;
  };
  const Case cases[] = {
      {"Group", [](Package& s) { return s.group(); }},
      {"FlexContainer", [&](Package& s) { return add(s, S::FlexContainerT{}, "VGroup"); }},
      {"GridContainer", [&](Package& s) { return add(s, S::GridContainerT{}, "Grid"); }},
      {"Tracker", [&](Package& s) { return add(s, S::TrackerT{}, "ValueTracker"); }},
      {"Camera", [](Package& s) { return s.camera(); }},
      {"Light", [](Package& s) { return s.light(); }},
      {"Surface", [](Package& s) { return s.mesh(0); }},
      {"Text",
       [&](Package& s) {
         S::TextT t;
         t.source = "x";
         t.style = style();
         return add(s, std::move(t), "Text");
       }},
      {"Equation",
       [&](Package& s) {
         S::EquationT t;
         t.source = "x";
         t.style = style();
         return add(s, std::move(t), "MathTex");
       }},
  };
  for (const Case& c : cases)
    for (bool tracked : {false, true}) {
      SCOPED_TRACE(std::string(c.kind) + (tracked ? ", tracked" : ", set"));
      Package s;
      const auto iv = s.frames(4);
      s.t().root = s.seq({iv});
      const auto n = c.make(s);
      if (tracked)
        s.tween(n, P::TrimStart, iv, constant({0}), constant({0.5}));
      else
        s.base(n, P::TrimEnd, constant({0.5}));
      ir::Diagnostics d;
      EXPECT_FALSE(ir::build_package(s.wire(), d));
      const std::string want = "node " + std::to_string(n) + " (" + c.kind + "): " +
                               (tracked ? "trim_start" : "trim_end") + " is a path's visible range";
      EXPECT_NE(messages(d).find("PACKAGE_INVALID: " + want), std::string::npos) << messages(d);
      const bool typeset = std::string(c.kind) == "Text" || std::string(c.kind) == "Equation";
      EXPECT_EQ(messages(d).find("trim the glyphs") != std::string::npos, typeset) << messages(d);
    }
  // A trim track with no clip states nothing (as an empty Geometry track on an equation).
  Package s;
  s.t().root = s.seq({s.frames(4)});
  s.track(s.group(), P::TrimEnd);
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(s.wire(), d)) << messages(d);
}

// ------------------------------------------------------------------ pixels at the whole range

/// Overlay step `k` of a snapshot through Tier 0's CPU mirror (analytic coverage), RGBA floats.
std::vector<float> render(const Built& b, const std::vector<std::uint8_t>& snap, std::uint32_t k, int w, int h) {
  std::map<std::string, std::span<const std::uint8_t>> by_hash;
  for (std::size_t i = 0; i < b.container->resources.size(); ++i)
    by_hash[b.container->resources[i].hash.hex()] = b.container->resource(i);
  render::tier0::OverlayLists lists;
  render::tier0::overlay_lists(
      root(snap), w, h,
      [&](const S::Hash256& hh) {
        ir::Hash x;
        std::copy(hh.bytes()->begin(), hh.bytes()->end(), x.bytes.begin());
        return by_hash.at(x.hex());
      },
      render::tier0::kFlattenTolerance, lists);
  render::tier0::ThreadPool pool(2);
  render::tier0::StripBuilder builder(pool);
  render::tier0::StripBuffer sb;
  builder.build(lists.steps.at(k), {render::tier0::Mode::Analytic, 64, nullptr}, sb);
  render::tier0::Overlay o;
  render::tier0::resolve(sb, pool, o);
  return o.rgba;
}

/// Pixels whose RGBA differs in any bit, and the largest alpha difference among them.
std::pair<std::size_t, float> differ(const std::vector<float>& a, const std::vector<float>& b) {
  std::size_t n = 0;
  float worst = 0;
  for (std::size_t i = 0; i < a.size(); i += 4)
    if (std::memcmp(&a[i], &b[i], 4 * sizeof(float)) != 0) {
      ++n;
      worst = std::max(worst, std::fabs(a[i + 3] - b[i + 3]));
    }
  return {n, worst};
}

TEST(GlyphTrim, AClosedSubpathDrawsTheSamePixelsByResourceAndInline) {
  // curve::trim at the whole range is the path itself, point for point, its closes kept.
  Package probe;
  const auto items = three_items(probe, true);
  std::vector<std::vector<std::uint8_t>> outlines = items.outlines;
  outlines.push_back(unit_square());
  for (const auto& bytes : outlines) {
    const auto* data = flatbuffers::GetRoot<S::PathData>(bytes.data());
    curve::PathD path{{data->verbs()->begin(), data->verbs()->end()}, {data->points()->begin(), data->points()->end()}};
    for (const auto& [a, z] : {std::array<double, 2>{0, 1}, {-1, 2}})
      for (auto mode : {curve::TrimMode::Proportion, curve::TrimMode::ArcLength}) {
        const curve::PathD t = curve::trim(path, a, z, mode);
        EXPECT_EQ(t.verbs, path.verbs);
        ASSERT_EQ(t.points.size(), path.points.size());
        EXPECT_EQ(std::memcmp(t.points.data(), path.points.data(), path.points.size() * sizeof(double)), 0);
      }
  }
  // A stroked square (butt caps, mitre joins; its seam at (-1, -1)) and a glyph of two closed
  // subpaths, each un-created from frame 3, from a little past its end: frame 3's first step still has
  // all of it and its second is cut, so the frame draws both inline; frame 2 draws them by hash.
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(3), iv, s.frames(2)});
  const auto h = three_items(s, true);
  const auto sq = s.path(0, unit_square());
  styled(s, sq);
  set(s, sq, P::StrokeWidth, {0.2});
  set(s, h.glyphs[2], P::StrokeWidth, {0.2});
  for (std::uint32_t n : {sq, h.glyphs[2]}) s.tween(n, P::TrimEnd, iv, constant({1.05}), constant({0}));
  auto b = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto by_hash = snapshot_of(*e, 2, 2), at_start = snapshot_of(*e, 3, 2);
  ASSERT_EQ(root(by_hash).overlay()->steps()->size(), 1u);
  ASSERT_EQ(root(at_start).overlay()->steps()->size(), 2u);
  for (std::uint32_t d : {4u, 5u, 6u, 7u}) {  // glyph 2's and the square's fill and stroke
    EXPECT_EQ(step(by_hash).draws()->Get(d)->geometry_type(), S::Geometry2D::PathGeometry) << d;
    EXPECT_EQ(step(at_start, 0).draws()->Get(d)->geometry_type(), S::Geometry2D::InlinePath) << d;
  }
  const auto [n, worst] = differ(render(*b, by_hash, 0, 640, 360), render(*b, at_start, 0, 640, 360));
  EXPECT_EQ(n, 0u) << "pixels that differ between the routes, alpha by up to " << worst;
  // For the record: what the frame where a reveal reaches 1 changes at the seam, whatever the
  // route (a trim just short of 1 is open, butt-capped at (-1, -1); at 1 it is closed, mitred).
  Package open, closed;
  for (Package* x : {&open, &closed}) {
    const auto q = x->path(0, unit_square());
    styled(*x, q);
    set(*x, q, P::StrokeWidth, {0.2});
    trim(*x, q, 0, x == &open ? 1 - 0x1p-20 : 1);
  }
  auto bo = build(open), bc = build(closed);
  ASSERT_TRUE(bo && bc);
  auto eo = evaluator(*bo), ec = evaluator(*bc);
  ASSERT_TRUE(eo && ec);
  const auto [seam, seam_worst] = differ(render(*bo, snapshot_of(*eo, 0), 0, 640, 360),
                                         render(*bc, snapshot_of(*ec, 0), 0, 640, 360));
  std::printf("the seam as a reveal reaches 1 (any route): %zu pixels differ at 640x360, alpha by up to %.4f\n",
              seam, double(seam_worst));
}

}  // namespace
}  // namespace palladion::eval::test
