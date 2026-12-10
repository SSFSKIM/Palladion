// C3 V2's morph on built packages (composite AD8): the build's bake stage bakes each Morph's
// endpoints, aligned by curve::align, in the order of what they reach; the evaluator
// interpolates points (straight, or along Manim's arc) and style by MorphProgress; and the
// refusals, each by its code.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <string>

#include "../../curve/tests/json_lite.h"
#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"
#include "palladion/eval/captures.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/morph_bake.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/self_check.h"
#include "hand_glyphs.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using V = S::PathVerb;

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation,
       bool captured = false) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->captured = captured;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}
/// A read taken once, at the start of the clip whose expression holds it.
E captured(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  return read(s, node, channel, component, property, true);
}

/// A ProgressClip: Param 0 is its progress, Params 1.. the property's current value.
std::uint32_t progress(Package& s, std::uint32_t node, P property, std::uint32_t interval, const std::vector<E>& value) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const E& e : value) pc.value->outputs.push_back(e.id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  return s.clip(node, property, interval, std::move(u), S::ClipMode::Absolute, 0);
}

std::uint32_t tracker(Package& s) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), 0, "Tracker");
}

/// A Morph path from `source` to `target` over `interval`.
std::uint32_t morph(Package& s, std::uint32_t parent, std::uint32_t source, std::uint32_t target,
                    std::uint32_t interval, double path_arc = 0, S::MorphRule rule = S::MorphRule::Manim) {
  S::MorphT m;
  m.source = source;
  m.target = target;
  m.interval = interval;
  m.path_arc = path_arc;
  m.rule = rule;
  S::Path2DT p;
  p.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  return s.add(std::move(k), parent, "Morph");
}

void style(Package& s, std::uint32_t node, std::array<double, 3> fill, double fill_opacity,
           std::array<double, 3> stroke, double stroke_opacity, double width) {
  s.base(node, P::FillColor, constant({fill[0], fill[1], fill[2]}));
  s.base(node, P::FillOpacity, constant({fill_opacity}));
  s.base(node, P::StrokeColor, constant({stroke[0], stroke[1], stroke[2]}));
  s.base(node, P::StrokeOpacity, constant({stroke_opacity}));
  s.base(node, P::StrokeWidth, constant({width}));
}

// The shapes, as paths and as the resources that hold them.
const curve::PathD kSquare{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}};
const curve::PathD kTriangle{{0, 1, 1, 4}, {0, 0, 2, 0, 1, 2}};
// A square ring: the outer contour and a hole wound the other way.
const curve::PathD kRing{{0, 1, 1, 1, 4, 0, 1, 1, 1, 4},
                         {-2, -2, 2, -2, 2, 2, -2, 2, -1, -1, -1, 1, 1, 1, 1, -1}};

std::vector<std::uint8_t> data_of(const curve::PathD& p) {
  std::vector<V> verbs;
  for (std::uint8_t v : p.verbs) verbs.push_back(V(v));
  return path_data(verbs, p.points);
}
curve::PathD moved(curve::PathD p, double sx, double sy, double tx, double ty) {
  for (std::size_t k = 0; k + 1 < p.points.size(); k += 2) {
    p.points[k] = sx * p.points[k] + tx;
    p.points[k + 1] = sy * p.points[k + 1] + ty;
  }
  return p;
}
curve::Aligned aligned(const curve::PathD& source, const curve::PathD& target,
                       curve::MorphRule rule = curve::MorphRule::Manim) {
  return curve::align(curve::manim_points(source), curve::manim_points(target), rule);
}

double max_diff(const std::vector<double>& a, const std::vector<double>& b) {
  if (a.size() != b.size()) return INFINITY;
  double m = 0;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return INFINITY;
    m = std::max(m, std::fabs(a[i] - b[i]));
  }
  return m;
}

std::vector<double> through(const Mat4& m, std::vector<double> points) {
  for (std::size_t k = 0; k + 1 < points.size(); k += 2) {
    const double x = points[k], y = points[k + 1];
    points[k] = m[0] * x + m[4] * y + m[12];
    points[k + 1] = m[1] * x + m[5] * y + m[13];
  }
  return points;
}

const EvaluatedPath& geometry(const EvaluatedScene& s, std::uint32_t node) {
  static const EvaluatedPath none;
  const auto& g = s.nodes[node].geometry;
  EXPECT_EQ(g.kind, NodeGeometry::Kind::Path);
  EXPECT_TRUE(g.path);
  return g.path ? *g.path : none;
}

/// A Morph node's bake as the built package holds it.
struct Bake {
  std::vector<std::uint8_t> verbs;
  std::vector<double> source, target, source_style, target_style;
};
std::optional<Bake> bake_of(const Built& b, std::uint32_t node) {
  const S::Baked* baked = b.container->package()->baked();
  if (!baked || !baked->morphs()) return std::nullopt;
  for (const S::MorphBake* m : *baked->morphs()) {
    if (m->node() != node) continue;
    const auto* d = flatbuffers::GetRoot<S::MorphData>(b.container->resource(m->data()->index()).data());
    Bake out;
    out.verbs.assign(d->verbs()->begin(), d->verbs()->end());
    out.source.assign(d->source_points()->begin(), d->source_points()->end());
    out.target.assign(d->target_points()->begin(), d->target_points()->end());
    out.source_style.assign(d->source_style()->begin(), d->source_style()->end());
    out.target_style.assign(d->target_style()->begin(), d->target_style()->end());
    return out;
  }
  return std::nullopt;
}

ir::Diagnostics refused(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return d;
}

/// K1's stages by hand, with the places other stages take: `layout` after the tracks are
/// resolved (K9's) and `last` before the package is closed. Nothing on a failed stage, with
/// its diagnostics in `d`.
struct Stages {
  std::function<void(ir::PackageBuild&)> layout = {};
  std::function<void(ir::PackageBuild&)> last = {};
};
std::unique_ptr<Built> build_staged(Package& p, const Stages& stages, ir::Diagnostics& d) {
  const std::vector<std::uint8_t> wire = p.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  if (!pb || !ir::validate_stage(*pb, d) || !ir::solve_stage(*pb, d) || !ir::resolve_stage(*pb, d)) return nullptr;
  if (stages.layout) stages.layout(*pb);
  if (!ir::bake_stage(*pb, d) || !ir::entity_stage(*pb, d)) return nullptr;
  if (stages.last) stages.last(*pb);
  auto built = pb->finish(d);
  if (!built) return nullptr;
  auto out = std::make_unique<Built>();
  out->file = std::move(built->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  return out->container ? std::move(out) : nullptr;
}

/// A square that morphs into a ring over frames 5 to 25, both with a style, progress 0 to 1.
struct SquareToRing {
  Package s;
  std::uint32_t a = 0, z = 0, m = 0, iv = 0;
  explicit SquareToRing(S::MorphRule rule = S::MorphRule::Manim, double path_arc = 0) {
    iv = s.frames(20);
    s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
    a = s.path(0, data_of(kSquare));
    z = s.path(0, data_of(kRing));
    style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
    style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
    m = morph(s, 0, a, z, iv, path_arc, rule);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  }
};

// The aligned arrays the build bakes are curve::align's on the same endpoints, bit for bit,
// under both rules, with each endpoint's nine style values.
TEST(Morph, TheBuildBakesCurveAlignOnItsEndpoints) {
  for (const S::MorphRule rule : {S::MorphRule::Manim, S::MorphRule::Topology}) {
    SCOPED_TRACE(S::EnumNameMorphRule(rule));
    SquareToRing f(rule);
    auto built = build(f.s);
    ASSERT_TRUE(built);
    const auto bake = bake_of(*built, f.m);
    ASSERT_TRUE(bake);
    const curve::Aligned want = aligned(
        kSquare, kRing, rule == S::MorphRule::Topology ? curve::MorphRule::Topology : curve::MorphRule::Manim);
    EXPECT_EQ(bake->verbs, want.verbs);
    EXPECT_EQ(bake->source, want.source);
    EXPECT_EQ(bake->target, want.target);
    EXPECT_GT(bake->source.size(), kSquare.points.size());  // the square's curves were subdivided or paired
    EXPECT_EQ(bake->source_style, (std::vector<double>{1, 0, 0, 1, 0, 0, 1, 1, 0.04}));
    EXPECT_EQ(bake->target_style, (std::vector<double>{0, 1, 0, 0.5, 1, 1, 0, 0.5, 0.12}));
    EXPECT_EQ(built->container->package()->baked()->morphs()->size(), 1u);
  }
}

TEST(Morph, InterpolatesPointsAndStyleAndRenders) {
  SquareToRing f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const curve::Aligned want = aligned(kSquare, kRing);
  // Before the interval and at its start: the aligned source, one-point subpaths included.
  for (const std::int64_t frame : {0, 5}) {
    const EvaluatedScene scene = e->evaluate(frame * f.s.frame);
    EXPECT_EQ(geometry(scene, f.m).verbs, want.verbs);
    EXPECT_EQ(geometry(scene, f.m).points, want.source);
    EXPECT_EQ(scene.nodes[f.m][P::FillColor][0], 1);
    EXPECT_EQ(scene.nodes[f.m][P::StrokeWidth][0], 0.04);
  }
  // Halfway: Manim's straight path, and the style halfway in encoded sRGB.
  const EvaluatedScene half = e->evaluate(15 * f.s.frame);
  EXPECT_EQ(geometry(half, f.m).verbs, want.verbs);
  EXPECT_EQ(geometry(half, f.m).points, curve::morph_points(want, 0.5));
  const EvaluatedNode& n = half.nodes[f.m];
  EXPECT_EQ((std::array<double, 3>{n[P::FillColor][0], n[P::FillColor][1], n[P::FillColor][2]}),
            (std::array<double, 3>{0.5, 0.5, 0}));
  EXPECT_EQ(n[P::FillOpacity][0], 0.75);
  EXPECT_EQ((std::array<double, 3>{n[P::StrokeColor][0], n[P::StrokeColor][1], n[P::StrokeColor][2]}),
            (std::array<double, 3>{0.5, 0.5, 0.5}));
  EXPECT_EQ(n[P::StrokeOpacity][0], 0.75);
  EXPECT_DOUBLE_EQ(n[P::StrokeWidth][0], 0.08);
  double right = -INFINITY;  // the bounds are those of the morphed points
  for (std::size_t k = 0; k < geometry(half, f.m).points.size(); k += 2) right = std::max(right, geometry(half, f.m).points[k]);
  EXPECT_EQ(n.bounds.max[0], right);
  EXPECT_GT(right, 1);
  EXPECT_LT(right, 2);
  // At the end and held after it: the aligned target, the one path while nothing changes.
  const EvaluatedScene end = e->evaluate(25 * f.s.frame), later = e->evaluate(28 * f.s.frame);
  EXPECT_EQ(geometry(end, f.m).points, want.target);
  EXPECT_EQ(end.nodes[f.m].geometry.path, later.nodes[f.m].geometry.path);
  EXPECT_EQ(end.nodes[f.m][P::FillOpacity][0], 0.5);
  // It renders: the frame draws the morph inline under the aligned verbs, as a fill and a
  // stroke in the interpolated style.
  const auto bytes = snapshot_of(*e, 15, 2);
  ASSERT_FALSE(bytes.empty());
  int fills = 0, strokes = 0;
  for (const S::Draw2D* draw : *root(bytes).overlay()->steps()->Get(0)->draws()) {
    const S::InlinePath* inline_path = draw->geometry_as_InlinePath();
    if (!inline_path) continue;
    EXPECT_EQ(std::vector<std::uint8_t>(inline_path->verbs()->begin(), inline_path->verbs()->end()), want.verbs);
    const S::Vec4f& c = *draw->paint_as_SolidPaint()->color();
    if (draw->stroke()) {
      ++strokes;
      EXPECT_FLOAT_EQ(draw->stroke()->width(), 0.08f);
      EXPECT_FLOAT_EQ(c.x(), 0.5f);
      EXPECT_FLOAT_EQ(c.z(), 0.5f);
    } else {
      ++fills;
      EXPECT_FLOAT_EQ(c.x(), 0.5f);
      EXPECT_FLOAT_EQ(c.y(), 0.5f);
      EXPECT_FLOAT_EQ(c.z(), 0.0f);
    }
  }
  EXPECT_EQ(fills, 1);
  EXPECT_EQ(strokes, 1);
}

// The morphed style is the value of the node's five style properties, computed in each one's
// own step: a read of one sees it, from a node before the morph in node order as from one
// after, in a frame and in the state before a frame's steps.
TEST(Morph, AReadOfAMorphsStyleSeesTheMorphedValue) {
  Package s;
  const auto iv = s.frames(20);
  s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
  const auto before = tracker(s);
  const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing));
  style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
  style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
  const auto m = morph(s, 0, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  const auto after = tracker(s);
  s.base(before, P::Value, expr({read(s, m, C::Property, 0, P::FillOpacity).id, read(s, m, C::Property, 1, P::FillColor).id}));
  s.base(after, P::Value, expr({read(s, m, C::Property, 0, P::StrokeWidth).id, read(s, m, C::Property, 2, P::StrokeColor).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  struct Want {
    std::int64_t frame;
    double fill_opacity, green, width, blue;
  };
  for (const Want& w : {Want{0, 1, 0, 0.04, 1}, Want{15, 0.75, 0.5, 0.08, 0.5}, Want{28, 0.5, 1, 0.12, 0}}) {
    SCOPED_TRACE(w.frame);
    ir::Diagnostics d;
    for (const EvaluatedScene& scene :
         {e->evaluate(w.frame * s.frame), e->evaluate_in(w.frame * s.frame, InstantState::LeftLimit, d),
          e->evaluate_in(w.frame * s.frame, InstantState::StepsApplied, d)}) {
      EXPECT_EQ(scene.nodes[before][P::Value][0], w.fill_opacity);
      EXPECT_EQ(scene.nodes[before][P::Value][1], w.green);
      EXPECT_DOUBLE_EQ(scene.nodes[after][P::Value][0], w.width);
      EXPECT_EQ(scene.nodes[after][P::Value][1], w.blue);
      EXPECT_EQ(scene.nodes[m][P::FillOpacity][0], w.fill_opacity);
    }
    EXPECT_TRUE(d.items().empty()) << messages(d);
  }
}

// What the morph node itself sets as the base of those five is not its style. Here its own
// fill opacity reads a node after it, so that step runs late, and comes out morphed. A capture
// of its stroke width, taken halfway through the morph, holds the morphed value of that
// instant. (A clip of its own on one of them applies over the style from the morph's end on,
// and is refused before it: MorphPaint below.)
TEST(Morph, TheMorphsStyleStandsOverWhatTheNodeSets) {
  Package s;
  const auto iv = s.frames(20), held = s.frames(5);
  s.t().root = s.seq({s.frames(5), s.par({iv, s.seq({s.frames(10), held, s.frames(5)})}), s.frames(5)});
  const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing));
  style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
  style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
  const auto m = morph(s, 0, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  const auto later = tracker(s);
  s.base(later, P::Value, constant({0.9, 0}));
  s.base(m, P::FillOpacity, expr({read(s, later, C::Property, 0, P::Value).id}));
  // A ProgressClip over frames 15 to 20 whose value is the width captured at its start.
  const auto capture = tracker(s);
  progress(s, capture, P::Value, held, {captured(s, m, C::Property, 0, P::StrokeWidth), s.b.constant(0)});

  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene half = e->evaluate(15 * s.frame), on = e->evaluate(18 * s.frame);
  EXPECT_EQ(half.nodes[m][P::FillOpacity][0], 0.75);
  EXPECT_DOUBLE_EQ(half.nodes[m][P::StrokeWidth][0], 0.08);
  EXPECT_DOUBLE_EQ(on.nodes[m][P::StrokeWidth][0], 0.04 + 0.08 * 13 / 20);
  EXPECT_DOUBLE_EQ(half.nodes[capture][P::Value][0], 0.08);
  EXPECT_DOUBLE_EQ(on.nodes[capture][P::Value][0], 0.08);
  // The frame draws the morphed fill, not the 0.9 the node sets.
  const auto bytes = snapshot_of(*e, 15);
  ASSERT_FALSE(bytes.empty());
  int fills = 0;
  for (const S::Draw2D* draw : *root(bytes).overlay()->steps()->Get(0)->draws())
    if (draw->geometry_as_InlinePath() && !draw->stroke()) {
      ++fills;
      EXPECT_FLOAT_EQ(draw->paint_as_SolidPaint()->color()->w(), 0.75f);
    }
  EXPECT_EQ(fills, 1);
}

TEST(Morph, AProgressThatIsNotFiniteDrawsNothing) {
  SquareToRing f;
  f.s.pkg->composition->tracks.clear();
  f.s.base(f.m, P::MorphProgress, constant({std::numeric_limits<double>::quiet_NaN()}));
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene scene = e->evaluate(0);
  EXPECT_TRUE(geometry(scene, f.m).verbs.empty());
  EXPECT_TRUE(scene.nodes[f.m].bounds.empty());
  EXPECT_FALSE(snapshot_of(*e, 0).empty());
}

// The endpoints are expressed in the morph node's parent space: under whatever transforms the
// source, the target and the morph's parent carry, the morph draws where the source is drawn
// at progress 0 and where the target is drawn at progress 1.
TEST(Morph, TheEndpointsAreTakenIntoTheMorphsParentSpace) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  const auto g1 = s.group(), g2 = s.group();
  s.base(g1, P::Translation, constant({3, 1, 0}));
  s.base(g1, P::Scale, constant({2, 2, 1}));
  s.base(g2, P::Translation, constant({-1, 0.5, 0}));
  s.base(g2, P::Scale, constant({0.5, 0.25, 1}));
  s.base(g2, P::Angle, constant({0.3}));
  const auto a = s.path(g1, data_of(kSquare));
  const auto z = s.path(0, data_of(kTriangle));
  s.base(z, P::Translation, constant({0, 2, 0}));
  const auto m = morph(s, g2, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const curve::Aligned world = aligned(moved(kSquare, 2, 2, 3, 1), moved(kTriangle, 1, 1, 0, 2));
  const EvaluatedScene at0 = e->evaluate(0), at1 = e->evaluate(10 * s.frame);
  EXPECT_EQ(geometry(at0, m).verbs, world.verbs);
  EXPECT_LE(max_diff(through(at0.nodes[m].world, geometry(at0, m).points), world.source), 1e-12);
  EXPECT_LE(max_diff(through(at1.nodes[m].world, geometry(at1, m).points), world.target), 1e-12);
}

// That space is the one the renderer draws in, which has two dimensions: a node on the screen
// is drawn through the 2D part of its world transform, so the endpoints go back through the
// 2D part of the parent's. A parent turned 60 degrees about X draws its content at half
// height: the morph still draws the source where the source is drawn. A parent flattened
// along z has no inverse in 3D and the identity in 2D.
TEST(Morph, TheParentSpaceIsTheOneTheRendererDrawsIn) {
  const curve::Aligned want = aligned(kSquare, moved(kTriangle, 1, 1, 0, 2));
  struct Case {
    const char* what;
    P property;
    std::vector<double> value;
  };
  for (const Case& c : {Case{"turned about X", P::Rotation, {0.5, 0, 0, std::sqrt(0.75)}},
                        Case{"flattened along z", P::Scale, {1, 1, 0}}}) {
    SCOPED_TRACE(c.what);
    Package s;
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const auto g = s.group();
    s.base(g, c.property, constant(c.value));
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
    s.base(z, P::Translation, constant({0, 2, 0}));
    const auto m = morph(s, g, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    ir::Diagnostics d;
    auto built = build_staged(s, Stages{}, d);
    ASSERT_TRUE(built) << messages(d);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    // `through` is the 2D part of the world transform, as the frame's draws take it.
    const EvaluatedScene at0 = e->evaluate(0), at1 = e->evaluate(10 * s.frame);
    EXPECT_LE(max_diff(through(at0.nodes[m].world, geometry(at0, m).points), want.source), 1e-12);
    EXPECT_LE(max_diff(through(at1.nodes[m].world, geometry(at1, m).points), want.target), 1e-12);
  }
}

// On an in-world card the content is drawn through its transform within the card, the local
// transforms below the card's root, whatever places the card in the world: here a card that is
// turned and flattened. The morph, under a group scaled by 2, holds the source at half size.
TEST(Morph, OnACardTheParentSpaceIsWithinTheCard) {
  Package s;
  s.camera();
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.base(card, P::Rotation, constant({0.5, 0, 0, std::sqrt(0.75)}));
  s.base(card, P::Scale, constant({1, 1, 0}));
  const auto a = s.path(card, data_of(kSquare)), z = s.path(card, data_of(kTriangle));
  s.base(a, P::Translation, constant({1, 0, 0}));
  const auto g = s.group(card);
  s.base(g, P::Scale, constant({2, 2, 1}));
  const auto m = morph(s, g, a, z, iv);
  ir::Diagnostics d;
  auto built = build_staged(s, Stages{}, d);
  ASSERT_TRUE(built) << messages(d);
  const auto bake = bake_of(*built, m);
  ASSERT_TRUE(bake);
  const curve::Aligned want = aligned(moved(kSquare, 0.5, 0.5, 0.5, 0), moved(kTriangle, 0.5, 0.5, 0, 0));
  EXPECT_LE(max_diff(bake->source, want.source), 1e-12);
  EXPECT_LE(max_diff(bake->target, want.target), 1e-12);
}

// An endpoint on another card than the morph's is drawn in that card's plane. Where the two
// planes are one in the world, it is taken onto the morph's card: a card nested in the
// morph's, moved and scaled within its plane, in either direction. What a card does along its
// own z draws nothing, so it does not count: a morph's card flattened along z still has its
// plane, and a nested card moved along a z that is flattened stays in it. Where the planes
// differ (a nested card turned out of the plane, however the morph's card is stretched along
// z), or one of the two is the screen, which a camera relates to a card, the morph is refused.
TEST(Morph, AnEndpointOnAnotherCardIsTakenOntoTheMorphsPlane) {
  const double s45 = std::sin(std::atan(1.0) / 2), c45 = std::cos(std::atan(1.0) / 2);  // a turn of 45 degrees
  struct Case {
    const char* what;
    bool morph_on_inner;              // the morph on the nested card and the source on the outer, or the reverse
    std::vector<double> turn;         // the nested card's rotation
    std::vector<double> outer_scale;  // the outer card's scale
    double inner_z;                   // the nested card's place along the outer card's z
    double inner_scale_z;             // the nested card's scale along its own z
    bool screen_source;               // the source on the screen instead
    std::optional<curve::PathD> source;  // where the source bakes; none: refused
  };
  const std::vector<Case> cases = {
      {"the source on the nested card", false, {0, 0, 0, 1}, {1, 1, 1}, 0, 1, false, moved(kSquare, 2, 0.5, 4, 1)},
      {"the morph on the nested card", true, {0, 0, 0, 1}, {1, 1, 1}, 0, 1, false, moved(kSquare, 0.5, 2, -2, -2)},
      {"the nested card turned about X", false, {0.5, 0, 0, std::sqrt(0.75)}, {1, 1, 1}, 0, 1, false, std::nullopt},
      {"the source on the screen", false, {0, 0, 0, 1}, {1, 1, 1}, 0, 1, true, std::nullopt},
      {"the morph's card flattened along z", false, {0, 0, 0, 1}, {1, 1, 0}, 0, 1, false, moved(kSquare, 2, 0.5, 4, 1)},
      {"the morph on the nested card, which is flattened along z", true, {0, 0, 0, 1}, {1, 1, 1}, 0, 0, false,
       moved(kSquare, 0.5, 2, -2, -2)},
      {"the nested card moved along a flattened z", false, {0, 0, 0, 1}, {1, 1, 0}, 1, 1, false,
       moved(kSquare, 2, 0.5, 4, 1)},
      {"the nested card moved along z", false, {0, 0, 0, 1}, {1, 1, 1}, 1, 1, false, std::nullopt},
      {"the nested card turned 45 degrees, the morph's card stretched along z", false, {s45, 0, 0, c45}, {1, 1, 1e13},
       0, 1, false, std::nullopt},
      {"the morph on the nested card, turned 45 degrees and stretched along its z", true, {s45, 0, 0, c45}, {1, 1, 1},
       0, 1e13, false, std::nullopt},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    Package s;
    s.camera();
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const auto outer = s.group(0, S::Embedding::PlanarInWorld);
    s.base(outer, P::Rotation, constant({0, 0.5, 0, std::sqrt(0.75)}));  // wherever the outer card stands
    s.base(outer, P::Translation, constant({1, 2, 3}));
    s.base(outer, P::Scale, constant(c.outer_scale));
    const auto inner = s.group(outer, S::Embedding::PlanarInWorld);
    s.base(inner, P::Translation, constant({4, 1, c.inner_z}));
    s.base(inner, P::Scale, constant({2, 0.5, c.inner_scale_z}));
    s.base(inner, P::Rotation, constant(c.turn));
    const auto of_morph = c.morph_on_inner ? inner : outer, of_source = c.morph_on_inner ? outer : inner;
    const auto a = s.path(c.screen_source ? 0 : of_source, data_of(kSquare));
    const auto z = s.path(of_morph, data_of(kTriangle));
    const auto m = morph(s, of_morph, a, z, iv);
    ir::Diagnostics d;
    auto built = build_staged(s, Stages{}, d);
    EXPECT_EQ(built != nullptr, c.source.has_value()) << messages(d);
    EXPECT_EQ(d.contains("MORPH_ENDPOINT"), !c.source.has_value()) << messages(d);
    if (!built || !c.source) continue;
    const auto bake = bake_of(*built, m);
    ASSERT_TRUE(bake);
    EXPECT_LE(max_diff(bake->source, aligned(*c.source, kTriangle).source), 1e-12);
  }
}

// A Morph that sets its own embedding is a card of its own, placed in the world by its own
// transform. Nothing of the morph's own is baked: its endpoints, on a sibling card, are baked
// in the plane of its parent's frame, and its own transform applies when it is drawn. Here
// that transform follows a runtime input: the bake is the same whatever the input's default,
// and with the input at 5 the morph draws the source moved by 5.
TEST(Morph, AMorphThatIsItsOwnCardBakesNothingOfItsOwnTransform) {
  const curve::Aligned want = aligned(kSquare, kTriangle);
  for (const double by_default : {4.0, 9.0}) {
    SCOPED_TRACE(by_default);
    Package s;
    s.camera();
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const auto card = s.group(0, S::Embedding::PlanarInWorld);
    const auto a = s.path(card, data_of(kSquare)), z = s.path(card, data_of(kTriangle));
    const auto m = morph(s, 0, a, z, iv);
    s.pkg->composition->nodes[m]->embedding = S::Embedding::PlanarInWorld;
    const E k = s.slider("k");
    s.pkg->runtime_inputs.back()->max = 10;
    s.pkg->runtime_inputs.back()->default_value = by_default;
    s.base(m, P::Translation, expr({k.id, s.b.constant(0).id, s.b.constant(0).id}));
    ir::Diagnostics d;
    auto built = build_staged(s, Stages{}, d);
    ASSERT_TRUE(built) << messages(d);
    const auto bake = bake_of(*built, m);
    ASSERT_TRUE(bake);
    EXPECT_LE(max_diff(bake->source, want.source), 1e-12);
    EXPECT_LE(max_diff(bake->target, want.target), 1e-12);
    const double input[1] = {5};
    auto e = evaluator(*built, input);
    ASSERT_TRUE(e);
    const EvaluatedScene at0 = e->evaluate(0);
    // The card's plane is the morph's world transform, and its content the baked points.
    EXPECT_EQ(at0.nodes[m].world[12], 5);
    EXPECT_LE(max_diff(geometry(at0, m).points, want.source), 1e-12);
  }
}

// The source is evaluated at the interval's solved start before activation (state 2: the
// instant's zero-length steps applied, the clips that start there left out), the target in the
// left limit of its end (state 1: clips ending there at their ends, nothing of that instant
// applied).
TEST(Morph, TheSourceIsTakenAtItsStartAndTheTargetAtItsEnd) {
  Package s;
  const auto z1 = s.elastic(0), iv = s.frames(20), z2 = s.elastic(0);
  s.t().root = s.seq({s.frames(5), z1, iv, z2, s.frames(5)});
  const auto a = s.path(0, data_of(kSquare));
  const auto z = s.path(0, data_of(kTriangle));
  // The source: a step at the start moves it to x = 2 (applied); a scale that starts there is
  // not; where it goes later is not either.
  s.tween(a, P::Translation, z1, constant({2, 0, 0}), constant({2, 0, 0}));
  s.tween(a, P::Scale, iv, constant({3, 3, 1}), constant({5, 5, 1}));
  // The target: a scale that ends at the end is at its end value, 2; a step there is not applied.
  s.tween(z, P::Scale, iv, constant({1, 1, 1}), constant({2, 2, 1}));
  s.tween(z, P::Translation, z2, constant({9, 0, 0}), constant({9, 0, 0}));
  const auto m = morph(s, 0, a, z, iv);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto bake = bake_of(*built, m);
  ASSERT_TRUE(bake);
  const curve::Aligned want = aligned(moved(kSquare, 1, 1, 2, 0), moved(kTriangle, 2, 2, 0, 0));
  EXPECT_EQ(bake->source, want.source);
  EXPECT_EQ(bake->target, want.target);
  // What a frame at the start shows of the source is something else: the scale is active.
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->evaluate(5 * s.frame).nodes[a][P::Scale][0], 3);
}

// Along an arc: the pinned Manim's path_along_arc(arc)(start, end, alpha) on four points, run
// with Manim Community 0.20.1 (numpy 2.5.5, scipy 1.18.1) and written out with repr. Two
// cubics of four points each hold as many points, so Manim's alignment takes them as they are.
// The port takes its sines and cosines from this host's libm and sums in its own order, so it
// agrees to rounding, not to the bit; below Manim's threshold of 0.01 the path is straight.
TEST(Morph, AlongAnArcEqualsManimsPathAlongArc) {
  struct Golden {
    double arc, alpha;
    std::vector<double> points;
  };
  const std::vector<Golden> goldens = {
      {1.5, 0.0, {0.0, 0.0, 1.0, 0.0, -1.4999999999999998, 2.25, 0.3, 0.3}},
      {1.5, 0.25, {0.6084976849648845, -0.06034814916986542, 1.437516389982769, 0.6939883324559422, -1.4748575016788077, 1.2643340742222118, 0.3, 0.3}},
      {1.5, 0.5, {1.1968132879628166, 0.10637342407436745, 1.590439863888449, 1.5000000000000004, -1.0904398638884485, 0.356373424074367, 0.3, 0.3}},
      {1.5, 1.0, {2.0, 1.0, 0.9999999999999998, 3.0, 0.5000000000000001, -0.7499999999999998, 0.3, 0.3}},
      {3.141592653589793, 0.0, {0.0, 0.0, 1.0, 0.0, -1.5, 2.25, 0.3, 0.3}},
      {3.141592653589793, 0.25, {0.6464466094067263, -0.5606601717798214, 2.0606601717798214, 0.4393398282201788, -2.267766952966369, 1.1035533905932735, 0.3, 0.3}},
      {3.141592653589793, 0.5, {1.4999999999999998, -0.5, 2.5, 1.4999999999999996, -2.0, -0.24999999999999967, 0.3, 0.3}},
      {3.141592653589793, 1.0, {2.0, 0.9999999999999999, 1.0000000000000002, 3.0, 0.4999999999999998, -0.7500000000000002, 0.3, 0.3}},
      {-2.0943951023931953, 0.0, {0.0, 0.0, 1.0, 0.0, -1.5, 2.25, 0.3, 0.3}},
      {-2.0943951023931953, 0.25, {0.21132486540518713, 0.6339745962155613, 0.3660254037844386, 0.6339745962155613, -0.4433756729740643, 2.038675134594813, 0.3, 0.3}},
      {-2.0943951023931953, 0.5, {0.711324865405187, 1.077350269189626, 0.1339745962155614, 1.4999999999999998, 0.3660254037844388, 1.3273502691896262, 0.3, 0.3}},
      {-2.0943951023931953, 1.0, {2.0, 1.0000000000000002, 0.9999999999999998, 3.0, 0.5000000000000004, -0.75, 0.3, 0.3}},
      {0.009, 0.0, {0.0, 0.0, 1.0, 0.0, -1.5, 2.25, 0.3, 0.3}},
      {0.009, 0.25, {0.5, 0.25, 1.0, 0.75, -1.0, 1.5, 0.3, 0.3}},
      {0.009, 0.5, {1.0, 0.5, 1.0, 1.5, -0.5, 0.75, 0.3, 0.3}},
      {0.009, 1.0, {2.0, 1.0, 1.0, 3.0, 0.5, -0.75, 0.3, 0.3}},
  };
  const curve::PathD start{{0, 3}, {0, 0, 1, 0, -1.5, 2.25, 0.3, 0.3}};
  const curve::PathD end{{0, 3}, {2, 1, 1, 3, 0.5, -0.75, 0.3, 0.3}};
  Package s;
  const auto iv = s.frames(20);
  s.t().root = s.seq({iv, s.frames(2)});
  const auto a = s.path(0, data_of(start));
  const auto z = s.path(0, data_of(end));
  std::map<double, std::uint32_t> by_arc;
  for (const Golden& g : goldens)
    if (!by_arc.count(g.arc)) {
      by_arc[g.arc] = morph(s, 0, a, z, iv, g.arc);
      s.tween(by_arc[g.arc], P::MorphProgress, iv, constant({0}), constant({1}));
    }
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto bake = bake_of(*built, by_arc.begin()->second);
  ASSERT_TRUE(bake);
  ASSERT_EQ(bake->source, start.points);  // taken curve for curve
  ASSERT_EQ(bake->target, end.points);
  double worst = 0;
  for (const Golden& g : goldens) {
    SCOPED_TRACE("arc " + std::to_string(g.arc) + " alpha " + std::to_string(g.alpha));
    const EvaluatedScene scene = e->evaluate(std::int64_t(std::llround(g.alpha * 20)) * s.frame);
    const std::vector<double>& got = geometry(scene, by_arc[g.arc]).points;
    const double d = max_diff(got, g.points);
    EXPECT_LE(d, 1e-12);
    if (std::isfinite(d)) worst = std::max(worst, d);
    if (g.arc == 0.009) EXPECT_EQ(got, g.points);  // the straight path: the same operations
  }
  std::printf("largest deviation from Manim's path_along_arc: %.3g units\n", worst);
}

// The build's own evaluator holds morphs not baked yet: such a node has no geometry and the
// package still evaluates. A bake that is there and malformed is refused when the evaluator
// prepares it.
TEST(Morph, AMorphNotBakedHasNoGeometryAndAMalformedBakeIsInvalid) {
  {
    // The package as the bake stage sees it before it bakes a morph (finish() closes none such).
    SquareToRing f;
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = f.s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) &&
                ir::entity_stage(*pb, d))
        << messages(d);
    const auto so_far = pb->closed_so_far(d);
    ASSERT_TRUE(so_far) << messages(d);
    const auto container = ir::parse_container(so_far->file, ir::Verify::Full, d);
    ASSERT_TRUE(container) << messages(d);
    auto e = SceneEvaluator::create(*container, d);
    ASSERT_TRUE(e) << messages(d);
    const EvaluatedScene scene = e->evaluate(15 * f.s.frame);
    EXPECT_TRUE(geometry(scene, f.m).verbs.empty());
    EXPECT_TRUE(scene.nodes[f.m].bounds.empty());
    EXPECT_EQ(scene.nodes[f.m][P::FillOpacity][0], 0);  // and no style of an endpoint: its own, unset
    EXPECT_FALSE(snapshot_of(*e, 15).empty());
  }
  const curve::Aligned good = aligned(kSquare, kRing);
  const std::vector<double> nine(9, 0.5);
  struct Case {
    const char* what;
    std::function<std::vector<std::uint8_t>()> data;
  };
  auto morph_data = [](const std::vector<std::uint8_t>& verbs, const std::vector<double>& source,
                       const std::vector<double>& target, const std::vector<double>& s0,
                       const std::vector<double>& s1) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    return finish(fbb, S::CreateMorphDataDirect(fbb, &verbs, &source, &target, &s0, &s1));
  };
  const std::vector<Case> cases = {
      {"points that disagree with the verbs",
       [&] { return morph_data(good.verbs, good.source, {good.target.begin(), good.target.end() - 2}, nine, nine); }},
      {"a source shorter than the verbs need",
       [&] { return morph_data(good.verbs, {good.source.begin(), good.source.end() - 2}, good.target, nine, nine); }},
      {"eight style values", [&] { return morph_data(good.verbs, good.source, good.target, {nine.begin(), nine.end() - 1}, nine); }},
      {"a verb no path has",
       [&] {
         auto verbs = good.verbs;
         verbs.back() = 9;
         return morph_data(verbs, good.source, good.target, nine, nine);
       }},
      {"no first move",
       [&] {
         auto verbs = good.verbs;
         verbs[0] = std::uint8_t(V::LineTo);
         return morph_data(verbs, good.source, good.target, nine, nine);
       }},
      {"another resource's bytes", [&] { return data_of(kSquare); }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    SquareToRing f;
    ir::Diagnostics d;
    auto built = build_staged(f.s, {.last = [&](ir::PackageBuild& pb) {
                                 pb.object().baked->morphs[0]->data =
                                     std::make_unique<S::ResourceRef>(pb.add_resource(c.data()));
                               }},
                              d);
    ASSERT_TRUE(built) << messages(d);
    ir::Diagnostics at_creation;
    EXPECT_FALSE(SceneEvaluator::create(*built->container, at_creation));
    EXPECT_TRUE(at_creation.contains("PACKAGE_INVALID")) << messages(at_creation);
    EXPECT_NE(messages(at_creation).find("morph bake"), std::string::npos) << messages(at_creation);
  }
  // Bakes out of order, repeated, or of a node that is not a Morph.
  for (const int what : {0, 1}) {
    SCOPED_TRACE(what);
    SquareToRing f;
    ir::Diagnostics d;
    auto built = build_staged(f.s, {.last = [&](ir::PackageBuild& pb) {
                                 auto& morphs = pb.object().baked->morphs;
                                 auto again = std::make_unique<S::MorphBakeT>();
                                 again->node = what == 1 ? f.a : morphs[0]->node;
                                 again->data = std::make_unique<S::ResourceRef>(*morphs[0]->data);
                                 morphs.push_back(std::move(again));
                               }},
                              d);
    ASSERT_TRUE(built) << messages(d);
    ir::Diagnostics at_creation;
    EXPECT_FALSE(SceneEvaluator::create(*built->container, at_creation));
    EXPECT_TRUE(at_creation.contains("PACKAGE_INVALID")) << messages(at_creation);
  }
}

// A build closes no package whose Morph has no bake: it would draw nothing and say nothing. The
// bake stage writes one for every Morph, so this is a build that did not run it, or a later
// stage that dropped one.
TEST(Morph, FinishRefusesAMorphWithNoBake) {
  struct Case {
    const char* what;
    bool bake_stage;
    std::function<void(ir::PackageBuild&)> last;
  };
  const std::vector<Case> cases = {
      {"no bake stage", false, {}},
      {"its bake dropped", true, [](ir::PackageBuild& pb) { pb.object().baked->morphs.erase(pb.object().baked->morphs.begin() + 1); }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    // Two morphs; the second is the one whose bake is dropped.
    SquareToRing f;
    const auto m0 = morph(f.s, 0, f.z, f.a, f.iv);
    f.s.pkg->composition->nodes[m0]->provenance = at_line(41);
    f.s.pkg->composition->nodes[f.m]->provenance = at_line(57);
    ASSERT_LT(f.m, m0);
    const std::vector<std::uint8_t> wire = f.s.wire();
    ir::Diagnostics d;
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d)) << messages(d);
    if (c.bake_stage) ASSERT_TRUE(ir::bake_stage(*pb, d)) << messages(d);
    ASSERT_TRUE(ir::entity_stage(*pb, d)) << messages(d);
    if (c.last) c.last(*pb);
    EXPECT_FALSE(pb->finish(d));
    ASSERT_EQ(d.items().size(), 1u) << messages(d);
    const ir::Diagnostic& diag = d.items()[0];
    EXPECT_EQ(diag.code->code, "PACKAGE_INVALID");
    const std::uint32_t named = c.bake_stage ? m0 : f.m;  // the first one without a bake
    EXPECT_NE(diag.message.find("node " + std::to_string(named) + " is a Morph with no bake"), std::string::npos)
        << diag.message;
    EXPECT_EQ(diag.message.find("more") != std::string::npos, !c.bake_stage) << diag.message;
    EXPECT_EQ(diag.node_id, pb->view().composition()->nodes()->Get(named)->id());
    EXPECT_EQ(diag.line, c.bake_stage ? 41u : 57u);
    // With its bakes, the same build closes.
    if (!c.bake_stage) {
      ir::Diagnostics ok;
      ASSERT_TRUE(ir::bake_stage(*pb, ok)) << messages(ok);
      EXPECT_TRUE(pb->finish(ok)) << messages(ok);
    }
  }
}

// A resource nothing refers to changes nothing a build makes: each morph's bake is the same
// bytes with it and without, and so is the finished file, wherever the build drops it. Two
// morphs in two levels (the second's source follows the first's box), so the bake stage
// closes a package to evaluate more than once, the second time with the first's bake in it.
TEST(Morph, AResourceNothingRefersToChangesNoBakeAndNoFile) {
  struct Made {
    std::vector<std::vector<std::uint8_t>> bakes;  // by morph node
    std::vector<std::uint8_t> file;
    std::size_t resources = 0;  // the build's, before it is closed
  };
  const auto make = [](bool unreferenced, Made& out) {
    Package s;
    const auto one = s.frames(10), two = s.frames(10);
    s.t().root = s.seq({one, two, s.frames(2)});
    const auto a = s.path(0, data_of(kSquare));
    const auto z = s.path(0, data_of(moved(kSquare, 2, 2, 0, 0)));
    const auto first = morph(s, 0, a, z, one);
    s.tween(first, P::MorphProgress, one, constant({0}), constant({1}));
    const auto label = s.path(0, data_of(kTriangle));  // at the right of the first morph's box
    s.base(label, P::Translation, expr({read(s, first, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
    const auto second = morph(s, 0, label, s.path(0, data_of(kRing)), two);
    s.tween(second, P::MorphProgress, two, constant({0}), constant({1}));
    ir::Diagnostics d;
    const auto levels = plan_morphs(s.pack(), d);
    ASSERT_TRUE(levels) << messages(d);
    ASSERT_EQ(*levels, (std::vector<std::vector<std::uint32_t>>{{first}, {second}}));

    const std::vector<std::uint8_t> wire = s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d)) << messages(d);
    if (unreferenced) {
      // Enough of them that their hashes sort among the referenced ones' (a closed package
      // orders its resources by hash), and one equal to a resource that is referred to.
      for (std::uint8_t k = 0; k < 16; ++k) pb->add_resource({'n', 'o', ' ', 'r', 'e', 'f', k});
      pb->add_resource(data_of(kSquare));
    }
    ASSERT_TRUE(ir::bake_stage(*pb, d)) << messages(d);
    const auto* morphs = pb->view().baked()->morphs();
    ASSERT_TRUE(morphs);
    ASSERT_EQ(morphs->size(), 2u);
    EXPECT_EQ(morphs->Get(0)->node(), first);
    EXPECT_EQ(morphs->Get(1)->node(), second);
    for (const S::MorphBake* m : *morphs) {
      const std::span<const std::uint8_t> data = pb->resource(m->data()->index());
      out.bakes.emplace_back(data.begin(), data.end());
    }
    out.resources = pb->resource_count();
    ASSERT_TRUE(ir::entity_stage(*pb, d)) << messages(d);
    auto built = pb->finish(d);
    ASSERT_TRUE(built) << messages(d);
    out.file = std::move(built->file);
  };
  Made plain, with;
  make(false, plain);
  make(true, with);
  ASSERT_EQ(plain.bakes.size(), 2u);
  ASSERT_EQ(with.bakes.size(), 2u);
  EXPECT_EQ(with.resources, plain.resources + 17);
  EXPECT_FALSE(plain.bakes[0].empty());
  EXPECT_NE(plain.bakes[0], plain.bakes[1]);
  EXPECT_EQ(with.bakes[0], plain.bakes[0]);
  EXPECT_EQ(with.bakes[1], plain.bakes[1]);
  ASSERT_FALSE(plain.file.empty());
  EXPECT_EQ(with.file, plain.file);
}

TEST(Morph, TheWireCarriesNoMorphBakes) {
  SquareToRing f;
  f.s.pkg->baked = std::make_unique<S::BakedT>();
  auto bake = std::make_unique<S::MorphBakeT>();
  bake->node = f.m;
  bake->data = std::make_unique<S::ResourceRef>(0);
  f.s.pkg->baked->morphs.push_back(std::move(bake));
  const ir::Diagnostics d = refused(f.s);
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("only the build writes"), std::string::npos) << messages(d);
}

// ---------------------------------------------------------------- chains (C3 AD15)

/// A square that morphs into a ring over `first` and then, as the morph held at its end, into
/// a triangle over `second`: the morph `m` names the first one as its source, or as its target
/// with the triangle its source.
struct Chain {
  Package s;
  std::uint32_t a = 0, z = 0, tri = 0, one = 0, two = 0, first = 0, second = 0;
  Chain(bool as_source = true, double end = 1) {
    first = s.frames(10);
    second = s.frames(10);
    s.t().root = s.seq({s.frames(2), first, second, s.frames(2)});
    a = s.path(0, data_of(kSquare));
    z = s.path(0, data_of(kRing));
    tri = s.path(0, data_of(moved(kTriangle, 1, 1, 0.5, 0)));
    style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
    style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
    style(s, tri, {0, 0, 1}, 0.25, {1, 0, 1}, 0.75, 0.08);
    one = morph(s, 0, a, z, first);
    s.tween(one, P::MorphProgress, first, constant({0}), constant({end}));
    two = as_source ? morph(s, 0, one, tri, second) : morph(s, 0, tri, one, second);
    s.tween(two, P::MorphProgress, second, constant({0}), constant({1}));
  }
};

std::vector<double> lerp(const std::vector<double>& a, const std::vector<double>& b, double p) {
  std::vector<double> out(a.size());
  for (std::size_t i = 0; i < a.size(); ++i) out[i] = (1 - p) * a[i] + p * b[i];
  return out;
}

// An earlier morph held at its end is an endpoint: taken as it draws there, its points at its
// last progress as Manim's object holds them (a curve per aligned cubic, the padding its first
// alignment gave it included) and its paint at that progress; as source or as target, its
// rate ending at 1, between, or at 0 (where it is its source as aligned, not its source).
TEST(Morph, AnEndpointMorphHeldAtItsEndIsTakenAsItDraws) {
  for (const bool as_source : {true, false})
    for (const double end : {1.0, 0.5, 0.0}) {
      SCOPED_TRACE(std::string(as_source ? "source" : "target") + " ending at " + std::to_string(end));
      Chain f(as_source, end);
      auto built = build(f.s);
      ASSERT_TRUE(built);
      const auto one = bake_of(*built, f.one), two = bake_of(*built, f.two);
      ASSERT_TRUE(one && two);
      const curve::Aligned first{one->verbs, one->source, one->target};
      const std::vector<double> held =
          curve::aligned_manim_points({one->verbs, curve::morph_points(first, end)});
      EXPECT_EQ(held.size(), 8 * std::size_t(std::count(one->verbs.begin(), one->verbs.end(),
                                                          std::uint8_t(curve::Verb::Cubic))));
      const std::vector<double> tri = curve::manim_points(moved(kTriangle, 1, 1, 0.5, 0));
      const curve::Aligned want = as_source ? curve::align(held, tri, curve::MorphRule::Manim)
                                            : curve::align(tri, held, curve::MorphRule::Manim);
      EXPECT_EQ(two->verbs, want.verbs);
      EXPECT_EQ(two->source, want.source);
      EXPECT_EQ(two->target, want.target);
      const std::vector<double> paint = lerp(one->source_style, one->target_style, end);
      EXPECT_EQ(as_source ? two->source_style : two->target_style, paint);
      // The second morph waits for the first: one level each, in that order.
      ir::Diagnostics d;
      const auto levels = plan_morphs(*built->container->package(), d);
      ASSERT_TRUE(levels) << messages(d);
      EXPECT_EQ(*levels, (std::vector<std::vector<std::uint32_t>>{{f.one}, {f.two}}));
    }
}

// Held means ended by the start of the morph that names it: one still playing there, or not
// started yet, is refused, as source or as target, naming it and its frames.
TEST(Morph, AnEndpointMorphNotEndedByTheStartIsRefused) {
  for (const bool as_source : {true, false})
    for (const char* when : {"overlapping", "later", "the same interval"}) {
      SCOPED_TRACE(std::string(as_source ? "source " : "target ") + when);
      Package s;
      const std::string w = when;
      const auto iv1 = s.frames(10), iv2 = w == "the same interval" ? iv1 : s.frames(10);
      if (w == "overlapping")  // the second starts 5 frames into the first
        s.t().root = s.seq({s.par({iv1, s.seq({s.frames(5), iv2})}), s.frames(2)});
      else
        s.t().root = s.seq({iv1, w == "later" ? iv2 : s.frames(1), s.frames(2)});
      const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing)), tri = s.path(0, data_of(kTriangle));
      const auto first_iv = w == "later" ? iv2 : iv1;  // later: the first plays after the second
      const auto second_iv = w == "later" ? iv1 : iv2;
      const auto one = morph(s, 0, a, z, first_iv);
      const auto two = as_source ? morph(s, 0, one, tri, second_iv) : morph(s, 0, tri, one, second_iv);
      const ir::Diagnostics d = refused(s);
      EXPECT_TRUE(d.contains("MORPH_ENDPOINT")) << messages(d);
      EXPECT_NE(messages(d).find("node " + std::to_string(two) + "): its morph's " + (as_source ? "source" : "target") +
                                 " Morph (node " + std::to_string(one) + ") is a Morph that has not ended"),
                std::string::npos)
          << messages(d);
    }
  // The daemon's validation decides it on a built package, which carries the solved intervals:
  // a chain that was held, with the first interval moved to end after the second starts.
  Chain f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  std::unique_ptr<S::ScenePackageT> t(built->container->package()->UnPack());
  ir::Diagnostics ok;
  {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::ScenePackage::Pack(fbb, t.get()));
    EXPECT_TRUE(check_morphs(*flatbuffers::GetRoot<S::ScenePackage>(fbb.GetBufferPointer()), ok)) << messages(ok);
  }
  const std::uint32_t first = t->composition->nodes[f.one]->kind.AsPath2D()->source.AsMorph()->interval;
  const std::uint32_t second = t->composition->nodes[f.two]->kind.AsPath2D()->source.AsMorph()->interval;
  t->baked->solved[first] = S::SolvedInterval(t->baked->solved[first].start(), t->baked->solved[second].start() + 1);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::ScenePackage::Pack(fbb, t.get()));
  ir::Diagnostics d;
  EXPECT_FALSE(check_morphs(*flatbuffers::GetRoot<S::ScenePackage>(fbb.GetBufferPointer()), d));
  EXPECT_TRUE(d.contains("MORPH_ENDPOINT")) << messages(d);
}

// A chain of three bakes in three levels, in node order; and editing the first target re-bakes
// every later link: the middle one ends half way, so what the last starts from holds the first
// target's shape. The package's bytes, which every key is of, change with them.
TEST(Morph, AChainBakesLinkByLinkAndAnEditReachesEveryLaterLink) {
  auto chain = [](const curve::PathD& first_target, std::vector<std::uint32_t>& ms) {
    auto s = std::make_unique<Package>();
    const auto iv1 = s->frames(10), iv2 = s->frames(10), iv3 = s->frames(10);
    s->t().root = s->seq({iv1, iv2, iv3, s->frames(2)});
    const auto a = s->path(0, data_of(kSquare)), z = s->path(0, data_of(first_target));
    const auto tri = s->path(0, data_of(kTriangle)), ring = s->path(0, data_of(moved(kRing, 0.5, 0.5, 1, 0)));
    ms.clear();
    ms.push_back(morph(*s, 0, a, z, iv1));
    ms.push_back(morph(*s, 0, ms[0], tri, iv2));
    ms.push_back(morph(*s, 0, ms[1], ring, iv3));
    const std::uint32_t ivs[3] = {iv1, iv2, iv3};
    for (int k = 0; k < 3; ++k)
      s->tween(ms[std::size_t(k)], P::MorphProgress, ivs[k], constant({0}), constant({k == 1 ? 0.5 : 1.0}));
    return s;
  };
  std::vector<std::uint32_t> ms, ms2;
  auto s1 = chain(kRing, ms);
  auto s2 = chain(moved(kRing, 1.5, 1, 0.25, 0), ms2);
  auto b1 = build(*s1), b2 = build(*s2);
  ASSERT_TRUE(b1 && b2);
  ir::Diagnostics d;
  const auto levels = plan_morphs(*b1->container->package(), d);
  ASSERT_TRUE(levels) << messages(d);
  EXPECT_EQ(*levels, (std::vector<std::vector<std::uint32_t>>{{ms[0]}, {ms[1]}, {ms[2]}}));
  for (std::size_t k = 0; k < 3; ++k) {
    SCOPED_TRACE(k);
    const auto x = bake_of(*b1, ms[k]), y = bake_of(*b2, ms[k]);
    ASSERT_TRUE(x && y);
    EXPECT_FALSE(x->source == y->source && x->target == y->target);  // every link changed
  }
  EXPECT_NE(b1->file, b2->file);
}

// Under the held rule two morphs can name each other only at zero length: refused as a read
// cycle, naming both, and neither is baked. A morph of itself likewise, at any length. And on a
// built package that carries both bakes, by the daemon's validation.
TEST(Morph, MorphsThatNameEachOtherAreRefused) {
  {
    Package s;
    const auto zero1 = s.frames(0), zero2 = s.frames(0);
    s.t().root = s.seq({s.frames(5), s.par({zero1, zero2}), s.frames(5)});
    const auto a = s.path(0, data_of(kSquare));
    const auto one = morph(s, 0, a, a, zero1), two = morph(s, 0, a, a, zero2);
    s.pkg->composition->nodes[one]->kind.AsPath2D()->source.AsMorph()->source = two;
    s.pkg->composition->nodes[two]->kind.AsPath2D()->source.AsMorph()->source = one;
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d));
    EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
    EXPECT_NE(messages(d).find("node " + std::to_string(one)), std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find("node " + std::to_string(two)), std::string::npos) << messages(d);
  }
  for (const std::int64_t length : {0, 10}) {
    SCOPED_TRACE(length);
    Package s;
    const auto iv = s.frames(length);
    s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
    const auto a = s.path(0, data_of(kSquare));
    const auto m = morph(s, 0, a, a, iv);
    s.pkg->composition->nodes[m]->kind.AsPath2D()->source.AsMorph()->target = m;
    const ir::Diagnostics d = refused(s);
    EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
    EXPECT_NE(messages(d).find("is the morph itself"), std::string::npos) << messages(d);
  }
  // The daemon's validation, on a built package that carries both bakes: a held chain whose
  // intervals are made zero length at one instant, the first then naming the second.
  Chain f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  std::unique_ptr<S::ScenePackageT> t(built->container->package()->UnPack());
  auto& nodes = t->composition->nodes;
  const std::uint32_t first = nodes[f.one]->kind.AsPath2D()->source.AsMorph()->interval;
  const std::uint32_t second = nodes[f.two]->kind.AsPath2D()->source.AsMorph()->interval;
  const std::int64_t at = t->baked->solved[second].start();
  t->baked->solved[first] = S::SolvedInterval(at, at);
  t->baked->solved[second] = S::SolvedInterval(at, at);
  nodes[f.one]->kind.AsPath2D()->source.AsMorph()->source = f.two;
  ASSERT_EQ(t->baked->morphs.size(), 2u);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::ScenePackage::Pack(fbb, t.get()));
  ir::Diagnostics d;
  EXPECT_FALSE(check_morphs(*flatbuffers::GetRoot<S::ScenePackage>(fbb.GetBufferPointer()), d));
  EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
  EXPECT_FALSE(d.contains("MORPH_ENDPOINT")) << messages(d);  // both held, at zero length
  EXPECT_NE(messages(d).find("node " + std::to_string(f.one)), std::string::npos) << messages(d);
  EXPECT_NE(messages(d).find("node " + std::to_string(f.two)), std::string::npos) << messages(d);
  // A morph of itself over a span of its own, on a built package: the cycle alone, not also an
  // endpoint that has not ended by its own start.
  {
    std::unique_ptr<S::ScenePackageT> u(built->container->package()->UnPack());
    u->composition->nodes[f.one]->kind.AsPath2D()->source.AsMorph()->target = f.one;
    flatbuffers::FlatBufferBuilder self;
    self.Finish(S::ScenePackage::Pack(self, u.get()));
    ir::Diagnostics e;
    EXPECT_FALSE(check_morphs(*flatbuffers::GetRoot<S::ScenePackage>(self.GetBufferPointer()), e));
    EXPECT_TRUE(e.contains("EXPR_READ_CYCLE")) << messages(e);
    EXPECT_FALSE(e.contains("MORPH_ENDPOINT")) << messages(e);
    EXPECT_EQ(e.items().size(), 1u) << messages(e);
  }
}

// A closed contour whose ends, part way, are apart by more than manim_points' 1e-4 (they are
// equal within Manim's relative tolerance at coordinates of a hundred): the held morph keeps its
// curve count, with no closing curve added.
TEST(Morph, AHeldMorphsClosedContourGainsNoClosingCurve) {
  Package s;
  const auto iv1 = s.frames(10), iv2 = s.frames(10);
  s.t().root = s.seq({iv1, iv2, s.frames(2)});
  // Polygons whose last point stops short of the first, closed within Manim's tolerance.
  const curve::PathD from{{0, 1, 1, 1, 1}, {-100, -100, 100, -100, 100, 100, -100, 100, -100, -99.9995}};
  const curve::PathD to{{0, 1, 1, 1, 1}, {-120, -120, 120, -120, 120, 120, -120, 120, -120, -119.9995}};
  const auto a = s.path(0, data_of(from)), z = s.path(0, data_of(to));
  const auto tri = s.path(0, data_of(kTriangle));
  const auto one = morph(s, 0, a, z, iv1);
  s.tween(one, P::MorphProgress, iv1, constant({0}), constant({0.5}));
  const auto two = morph(s, 0, one, tri, iv2);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto first = bake_of(*built, one), second = bake_of(*built, two);
  ASSERT_TRUE(first && second);
  EXPECT_EQ(std::count(first->verbs.begin(), first->verbs.end(), std::uint8_t(curve::Verb::Close)), 1);
  const curve::PathD drawn{first->verbs, curve::morph_points({first->verbs, first->source, first->target}, 0.5)};
  const std::vector<double> held = curve::aligned_manim_points(drawn);
  EXPECT_EQ(curve::manim_points(drawn).size(), held.size() + 8);  // what manim_points would add
  EXPECT_EQ(second->source, curve::align(held, curve::manim_points(kTriangle), curve::MorphRule::Manim).source);
}

// A contour the morph closes (each end on its start within Manim's tolerance, which is relative)
// can stop short of its start by more than that tolerance part way, where its points come near
// the origin: the drawn path's spline then holds its closing edge as a line, and a trim of the
// held morph that is not whole exposes it as a Line verb. It is raised to a cubic as
// manim_points raises one, so the morph that names it aligns the trimmed shape as drawn.
TEST(Morph, ATrimmedHeldMorphsLineIsRaisedToACubic) {
  Package s;
  const auto iv1 = s.frames(10), iv2 = s.frames(10);
  s.t().root = s.seq({iv1, iv2, s.frames(2)});
  // Short of its start by 5e-4 at coordinates of a hundred; at 0.9 of the way to the square,
  // whose corner is at 100/9, by 5e-5 at the origin.
  const curve::PathD from{{0, 1, 1, 1, 1}, {-100, -100, 100, -100, 100, 100, -100, 100, -100, -99.9995}};
  const double c = 100.0 / 9;
  const curve::PathD to{{0, 1, 1, 1, 1}, {c, c, c + 5, c, c + 5, c + 5, c, c + 5, c, c}};
  const auto a = s.path(0, data_of(from)), z = s.path(0, data_of(to)), tri = s.path(0, data_of(kTriangle));
  const auto one = morph(s, 0, a, z, iv1);
  s.tween(one, P::MorphProgress, iv1, constant({0}), constant({0.9}));
  s.base(one, P::TrimStart, constant({0.1}));  // to the end: the closing edge, not the whole contour
  const auto two = morph(s, 0, one, tri, iv2);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene scene = e->evaluate(10 * s.frame);  // as held at the second's start
  const EvaluatedPath& drawn = geometry(scene, one);
  ASSERT_NE(std::find(drawn.verbs.begin(), drawn.verbs.end(), std::uint8_t(curve::Verb::Line)), drawn.verbs.end());
  ASSERT_EQ(std::find(drawn.verbs.begin(), drawn.verbs.end(), std::uint8_t(curve::Verb::Close)), drawn.verbs.end());
  const auto second = bake_of(*built, two);
  ASSERT_TRUE(second);
  EXPECT_EQ(second->source,
            curve::align(curve::manim_points({drawn.verbs, drawn.points}), curve::manim_points(kTriangle),
                         curve::MorphRule::Manim)
                .source);
}

// Chains of Transforms of one object against the pinned Manim's (tests/parity/goldens/
// v2_morph_chain.json, made by tests/parity/generators/v2_morph_chain.py, through Manim's Animation
// API): each link's object at three progresses, points and style, every curve of Manim's
// included (its count is the padding the links before gave it), within the 1e-12 of the other
// morph goldens. The links play one after another over 20 frames each; a link Manim plays with
// a rate whose value at 1 is r is a tween of progress to r, which is all a later link reads.
TEST(MorphParity, AChainEqualsManimsChainOfTransforms) {
  const auto g = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/v2_morph_chain.json");
  ASSERT_EQ(g["manim"].s, "0.20.1");
  double worst = 0;
  int samples = 0;
  for (const auto& c : g["cases"].a) {
    SCOPED_TRACE(c["name"].s);
    Package s;
    const auto& links = c["links"].a;
    std::vector<std::uint32_t> ivs, seq = {s.frames(2)};
    for (std::size_t k = 0; k < links.size(); ++k) {
      ivs.push_back(s.frames(20));
      seq.push_back(ivs.back());
    }
    seq.push_back(s.frames(2));
    s.t().root = s.seq(seq);
    std::vector<std::uint32_t> shapes;
    for (std::size_t k = 0; k < c["shapes"].a.size(); ++k) {
      shapes.push_back(s.path(0, data_of(curve::path_of_manim_points(c["shapes"][k].numbers()))));
      const auto st = c["styles"][k].numbers();
      style(s, shapes.back(), {st[0], st[1], st[2]}, st[3], {st[4], st[5], st[6]}, st[7], st[8]);
    }
    std::vector<std::uint32_t> ms;
    for (std::size_t k = 0; k < links.size(); ++k) {
      ms.push_back(morph(s, 0, k == 0 ? shapes[0] : ms.back(), shapes[k + 1], ivs[k], links[k]["path_arc"].n));
      s.tween(ms.back(), P::MorphProgress, ivs[k], constant({0}), constant({links[k]["rate_end"].n}));
    }
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (const auto& x : c["samples"].a) {
      const std::size_t k = std::size_t(x["link"].n);
      SCOPED_TRACE("link " + std::to_string(k) + " at " + std::to_string(x["alpha"].n));
      ASSERT_EQ(links[k]["rate_end"].n, 1.0);  // sampled on a linear progress
      const EvaluatedScene scene = e->evaluate((2 + 20 * std::int64_t(k) + std::llround(x["alpha"].n * 20)) * s.frame);
      const EvaluatedPath& path = geometry(scene, ms[k]);
      const std::vector<double> got = curve::aligned_manim_points({path.verbs, path.points});
      const auto want = x["points"].numbers();
      ASSERT_EQ(got.size(), want.size());
      double diff = max_diff(got, want);
      const EvaluatedNode& n = scene.nodes[ms[k]];
      const std::vector<double> paint = {n[P::FillColor][0],   n[P::FillColor][1],   n[P::FillColor][2],
                                         n[P::FillOpacity][0], n[P::StrokeColor][0], n[P::StrokeColor][1],
                                         n[P::StrokeColor][2], n[P::StrokeOpacity][0], n[P::StrokeWidth][0]};
      diff = std::max(diff, max_diff(paint, x["style"].numbers()));
      EXPECT_LE(diff, 1e-12);
      if (std::isfinite(diff)) worst = std::max(worst, diff);
      ++samples;
    }
  }
  EXPECT_EQ(samples, 24);
  std::printf("largest deviation from Manim's chain of Transforms: %.3g units\n", worst);
}

TEST(Morph, EndpointsAndTheIntervalAreChecked) {
  struct Case {
    const char* what;
    const char* names;
    std::function<void(Package&, std::uint32_t a, std::uint32_t z)> morph_it;
  };
  const std::vector<Case> cases = {
      {"a group", "Group, which has no control points", [](Package& s, std::uint32_t, std::uint32_t z) { morph(s, 0, s.group(), z, 0); }},
      {"a surface", "Surface, which has no control points",
       [](Package& s, std::uint32_t a, std::uint32_t) {
         s.camera();
         morph(s, 0, a, s.mesh(0), 0);
       }},
      {"a node that is not there", "does not exist", [](Package& s, std::uint32_t a, std::uint32_t) { morph(s, 0, a, 99, 0); }},
      {"an interval that is not there", "interval 7 does not exist",
       [](Package& s, std::uint32_t a, std::uint32_t z) { morph(s, 0, a, z, 7); }},
      {"an arc that is not finite", "path arc is not finite",
       [](Package& s, std::uint32_t a, std::uint32_t z) { morph(s, 0, a, z, 0, std::numeric_limits<double>::infinity()); }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    Package s;
    s.t().root = s.frames(10);
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
    c.morph_it(s, a, z);
    const ir::Diagnostics d = refused(s);
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
    EXPECT_FALSE(d.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << messages(d);
    EXPECT_NE(messages(d).find(c.names), std::string::npos) << messages(d);
  }
}

// A runtime input anywhere in what is baked: an endpoint's points, style or transform, an
// ancestor's, the morph's parent's, or a node any of them reads (root I1).
TEST(Morph, ARuntimeInputInAnythingBakedIsRefused) {
  struct Case {
    const char* what;
    bool refused;
    // Builds the endpoints (source, target) and what they hang under; returns the morph's parent.
    std::function<std::uint32_t(Package&, std::uint32_t& a, std::uint32_t& z)> make;
  };
  auto shapes = [](Package& s, std::uint32_t& a, std::uint32_t& z, std::uint32_t under = 0) {
    a = s.path(under, data_of(kSquare));
    z = s.path(0, data_of(kTriangle));
  };
  const std::vector<Case> cases = {
      {"no runtime input reaches it", false,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto lone = s.group();  // the slider drives something else, and the morph's own progress
         s.base(lone, P::Opacity, expr({s.slider("k").id}));
         return 0u;
       }},
      {"the source's transform", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         s.base(a, P::Translation, expr({s.slider("k").id, s.b.constant(0).id, s.b.constant(0).id}));
         return 0u;
       }},
      {"the target's style", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         s.base(z, P::FillColor, expr({s.slider("k").id, s.b.constant(0).id, s.b.constant(0).id}));
         return 0u;
       }},
      {"a clip on the target", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         s.tween(z, P::StrokeWidth, 0, constant({0.1}), expr({s.slider("k").id}));
         return 0u;
       }},
      {"the source's points", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         a = s.curve(0, s.b.param(0), s.slider("k") * s.b.param(0), 0, 1);
         return 0u;
       }},
      {"an ancestor of the source", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         const auto g = s.group();
         s.base(g, P::Scale, expr({s.slider("k").id, s.b.constant(1).id, s.b.constant(1).id}));
         shapes(s, a, z, s.group(g));
         return 0u;
       }},
      {"the morph's parent", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto g = s.group();
         s.base(g, P::Angle, expr({s.slider("k").id}));
         return g;
       }},
      // What the bake does not hold may follow a runtime input: opacity and visibility, on the
      // endpoints, on the morph's parent and above them, and a tracker nothing baked reads.
      {"the opacity of the morph's parent", false,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto g = s.group();
         s.base(g, P::Opacity, expr({s.slider("k").id}));
         return g;
       }},
      {"the translation of the morph's parent", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto g = s.group();
         s.base(g, P::Translation, expr({s.slider("k").id, s.b.constant(0).id, s.b.constant(0).id}));
         return g;
       }},
      {"the endpoints' opacity and visibility, and an ancestor's", false,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         const auto g = s.group();
         s.base(g, P::Opacity, expr({s.slider("k").id}));
         shapes(s, a, z, g);
         s.base(a, P::Visible, expr({s.slider("k").id}));
         s.tween(z, P::Opacity, 0, constant({0}), expr({s.slider("k").id}));
         return 0u;
       }},
      {"a tracker the target's opacity reads", false,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto t = tracker(s);
         s.base(t, P::Value, expr({s.slider("k").id, s.b.constant(0).id}));
         s.base(z, P::Opacity, expr({read(s, t, C::Property, 0, P::Value).id}));
         return 0u;
       }},
      {"a node read for its place, whose opacity is driven", false,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto g = s.group();
         s.base(g, P::Opacity, expr({s.slider("k").id}));
         s.base(z, P::Translation, expr({read(s, g, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
         return 0u;
       }},
      {"a node read for its place, whose place is driven", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto g = s.group();
         s.base(g, P::Translation, expr({s.slider("k").id, s.b.constant(0).id, s.b.constant(0).id}));
         s.base(z, P::Translation, expr({read(s, g, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
         return 0u;
       }},
      {"the source's trim", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         s.base(a, P::TrimEnd, expr({s.slider("k").id}));
         return 0u;
       }},
      {"a node the target reads", true,
       [&](Package& s, std::uint32_t& a, std::uint32_t& z) {
         shapes(s, a, z);
         const auto t = tracker(s);
         s.base(t, P::Value, expr({s.slider("k").id, s.b.constant(0).id}));
         s.base(z, P::Translation,
                expr({read(s, t, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
         return 0u;
       }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    Package s;
    s.t().root = s.frames(10);
    std::uint32_t a = 0, z = 0;
    const std::uint32_t parent = c.make(s, a, z);
    const auto m = morph(s, parent, a, z, 0);
    s.base(m, P::MorphProgress, expr({s.b.runtime_input(0).id}));  // the progress itself may follow one
    ir::Diagnostics d;
    const bool built = ir::build_package(s.wire(), d).has_value();
    EXPECT_EQ(built, !c.refused) << messages(d);
    EXPECT_EQ(d.contains("RUNTIME_INPUT_IN_BAKED_SINK"), c.refused) << messages(d);
  }
}

// A held morph read as an endpoint (C3 AD15) is its points and style at its progress, so a
// runtime input in that progress (its base value, a clip, or a node it reads) would be baked into
// the morph that names it: refused. The same morph with no morph naming it is accepted, as a
// morph's own progress may follow a slider.
// C3 AD4: a morph and its endpoints outside the camera's view group are baked through their world
// transforms, as in a package without a view group: the same bytes, whatever the camera does.
/// The MorphData resource of Morph `node`, its bytes as the package holds them.
std::vector<std::uint8_t> morph_bytes(const Built& b, std::uint32_t node) {
  for (const S::MorphBake* m : *b.container->package()->baked()->morphs())
    if (m->node() == node) {
      const auto bytes = b.container->resource(m->data()->index());
      return {bytes.begin(), bytes.end()};
    }
  return {};
}

TEST(Morph, AMorphOutsideTheViewGroupBakesAsWithoutOne) {
  auto build_one = [](bool camera, std::uint32_t* m) {
    Package s;
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const std::uint32_t outside = s.group();
    s.base(outside, P::Translation, constant({0.75, -0.5, 0}));
    s.base(outside, P::Scale, constant({1.25, 0.8, 1}));
    s.base(outside, P::Angle, constant({0.3}));
    const auto a = s.path(outside, data_of(kSquare)), z = s.path(0, data_of(kRing));
    s.base(z, P::Translation, constant({-0.4, 0.2, 0}));
    *m = morph(s, outside, a, z, iv);
    if (camera) {
      // The group the camera moves, with content of its own; the morph is not under it.
      const std::uint32_t view = s.group();
      s.pkg->composition->view_group = view;
      s.base(view, P::Scale, constant({1e-3, 1e-3, 1}));
      s.base(view, P::Translation, expr({s.slider("pan").id, s.b.constant(0).id, s.b.constant(0).id}));
      s.path(view, data_of(kTriangle));
    }
    return build(s);
  };
  std::uint32_t m0 = 0, m1 = 0;
  const auto without = build_one(false, &m0), with = build_one(true, &m1);
  ASSERT_TRUE(without && with);
  ASSERT_EQ(m0, m1);  // the camera's nodes come after the morph
  const auto b0 = morph_bytes(*without, m0), b1 = morph_bytes(*with, m1);
  ASSERT_FALSE(b0.empty());
  EXPECT_EQ(b0, b1);
}

// C3 AD4: a camera, the view group's transform. Under it the bake takes the endpoints and the
// morph's parent in the group's coordinates (morph_bake.cpp drawn_affine), so the camera's
// transform reaches no step of it.
struct ViewCamera {
  const char* name;
  std::array<double, 2> scale;
  double angle;
  std::array<double, 2> translation;
};
void set_camera(Package& s, std::uint32_t view, const ViewCamera& c) {
  s.base(view, P::Scale, constant({c.scale[0], c.scale[1], 1}));
  s.base(view, P::Angle, constant({c.angle}));
  s.base(view, P::Translation, constant({c.translation[0], c.translation[1], 0}));
}

// An endpoint whose points are its own (a path resource here) bakes the same bytes under any
// invertible camera: two that differ in scale by more than an octave, in angle and in
// translation; and a camera on a runtime input refuses nothing.
TEST(Morph, UnderTheViewGroupAPathEndpointBakesTheSameUnderAnyCamera) {
  const ViewCamera cameras[] = {{"zoomed in, turned, panned", {3.7, 3.7}, 0.6, {5, -2}},
                                {"zoomed out, stretched, turned back", {0.3, 0.45}, -1.1, {-3, 4}}};
  auto build_one = [](const ViewCamera* c, bool slider, std::uint32_t* m) {
    Package s;
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const std::uint32_t view = s.group();
    s.pkg->composition->view_group = view;
    if (c) set_camera(s, view, *c);
    if (slider) s.base(view, P::Scale, expr({(s.slider("zoom") + 0.5).id, s.b.constant(2).id, s.b.constant(1).id}));
    const std::uint32_t inner = s.group(view);
    s.base(inner, P::Scale, constant({1.5, 0.75, 1}));
    s.base(inner, P::Angle, constant({0.25}));
    const auto a = s.path(inner, data_of(kSquare)), z = s.path(view, data_of(kRing));
    s.base(z, P::Translation, constant({-0.4, 0.2, 0}));
    *m = morph(s, view, a, z, iv);
    return build(s);
  };
  std::uint32_t m0 = 0, m1 = 0, m2 = 0;
  const auto one = build_one(&cameras[0], false, &m0), two = build_one(&cameras[1], false, &m1);
  ASSERT_TRUE(one && two);
  ASSERT_EQ(m0, m1);
  const auto bytes = morph_bytes(*one, m0);
  ASSERT_FALSE(bytes.empty());
  EXPECT_EQ(bytes, morph_bytes(*two, m1));
  const auto driven = build_one(nullptr, true, &m2);
  ASSERT_TRUE(driven) << "a camera on a runtime input refuses no path endpoint under it";
  EXPECT_EQ(bytes, morph_bytes(*driven, m2));
}

// A curve endpoint is the view group's named exception: its points are sampled at the frame
// tolerance through the stretch it is drawn with, the camera's zoom included (scene.cpp
// run_geometry), so its bake samples at the camera's octave at the morph's instant, as the
// renderer draws it then. The affine the bake takes it through is still the camera's-free one,
// so under two cameras an octave apart its points differ by no more than the sampling: each
// lies within the frame tolerance of the curve, in the group's coordinates. It builds under a
// camera that moves with time, and is refused under one on a runtime input, as on trunk.
TEST(Morph, UnderTheViewGroupACurveEndpointSamplesAtTheCamerasOctave) {
  enum class Drive { Static, Time, Runtime };
  auto fill = [](Package& s, double zoom, Drive drive, std::uint32_t* m, double angle = 0.7) {
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const std::uint32_t view = s.group();
    s.pkg->composition->view_group = view;
    s.base(view, P::Angle, constant({angle}));
    s.base(view, P::Translation, constant({1.5 * angle, -0.5, 0}));
    if (drive == Drive::Runtime)
      s.base(view, P::Scale, expr({s.slider("zoom").id, s.b.constant(1).id, s.b.constant(1).id}));
    else if (drive == Drive::Time)
      s.tween(view, P::Scale, iv, constant({zoom, zoom, 1}), constant({2 * zoom, 2 * zoom, 1}));
    else
      s.base(view, P::Scale, constant({zoom, zoom, 1}));
    const E t = s.b.param(0);
    const auto a = s.curve(view, t, t * t, -1, 1);  // y = x^2 in the group's coordinates
    const auto z = s.path(view, data_of(kTriangle));
    *m = morph(s, view, a, z, iv);
  };
  constexpr double kFrameTolerance = 8.0 * 0x1p-16;  // scene.cpp curve_tolerance, the fixture's frame
  std::size_t sizes[2] = {};
  for (const double zoom : {1.0, 2.0}) {
    SCOPED_TRACE("zoom " + std::to_string(zoom));
    std::uint32_t m = 0;
    Package s;
    fill(s, zoom, Drive::Static, &m);
    const auto built = build(s);
    ASSERT_TRUE(built);
    const auto bake = bake_of(*built, m);
    ASSERT_TRUE(bake);
    sizes[zoom == 1.0 ? 0 : 1] = bake->source.size();
    // Every control point is on a chord of the curve in the group's coordinates (a line written
    // as a cubic has its handles on the chord): no camera transform in it. The chord's distance
    // from the parabola is within the tolerance; its vertical distance within it times the
    // slope's secant, at most sqrt(5) on [-1, 1].
    double worst = 0;
    for (std::size_t k = 0; k + 1 < bake->source.size(); k += 2) {
      const double x = bake->source[k], y = bake->source[k + 1];
      ASSERT_LE(std::abs(x), 1 + 1e-12);
      worst = std::max(worst, std::abs(y - x * x));
    }
    EXPECT_LE(worst, std::sqrt(5.0) * kFrameTolerance);
  }
  EXPECT_NE(sizes[0], sizes[1]) << "an octave of zoom changes the sampling: the named exception";
  {
    // Within one octave (a zoom in (1, 2) samples at one tolerance) the bytes are the same,
    // whatever the camera's zoom, angle and translation there.
    SCOPED_TRACE("two cameras within an octave");
    std::uint32_t m0 = 0, m1 = 0;
    Package s0, s1;
    fill(s0, 1.25, Drive::Static, &m0, 0.7);
    fill(s1, 1.75, Drive::Static, &m1, -2.1);
    const auto b0 = build(s0), b1 = build(s1);
    ASSERT_TRUE(b0 && b1);
    const auto bytes = morph_bytes(*b0, m0);
    ASSERT_FALSE(bytes.empty());
    EXPECT_EQ(bytes, morph_bytes(*b1, m1));
  }
  {
    SCOPED_TRACE("a camera that moves with time");
    std::uint32_t m = 0;
    Package s;
    fill(s, 1.0, Drive::Time, &m);
    EXPECT_TRUE(build(s));
  }
  {
    SCOPED_TRACE("a camera on a runtime input");
    std::uint32_t m = 0;
    Package s;
    fill(s, 1.0, Drive::Runtime, &m);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d).has_value());
    EXPECT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
    // A constant curve: the message names the input and the remedy
    // (AConstantCurveUnderACameraOnARuntimeInputIsRefusedWithItsRemedy).
    EXPECT_NE(messages(d).find("runtime input 'zoom'"), std::string::npos) << messages(d);
  }
}

// A constant ParametricCurve endpoint under a camera on a runtime input is refused with what
// causes it and the one remedy that holds there: the same function as a curve sampled at build
// (a SampledCurve), whose points are its own, builds under that camera and bakes the bytes a
// static camera bakes. A curve whose function varies in time keeps the general message: a
// sampled curve cannot stand for it.
TEST(Morph, AConstantCurveUnderACameraOnARuntimeInputIsRefusedWithItsRemedy) {
  enum class Source { Constant, Varying, Sampled };
  auto fill = [](Package& s, Source source, bool slider, std::uint32_t* m, std::uint32_t* view_out, bool pan = false) {
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const std::uint32_t view = s.group();
    *view_out = view;
    s.pkg->composition->view_group = view;
    s.base(view, P::Angle, constant({0.4}));
    if (slider && !pan)
      s.base(view, P::Scale, expr({(s.slider("zoom") + 1).id, s.b.constant(1).id, s.b.constant(1).id}));
    else
      s.base(view, P::Scale, constant({1.5, 1, 1}));
    if (pan) s.base(view, P::Translation, expr({s.slider("pan").id, s.b.constant(0).id, s.b.constant(0).id}));
    const std::uint32_t inner = s.group(view);
    s.base(inner, P::Scale, constant({2, 2, 1}));
    std::uint32_t a = 0;
    const E t = s.b.param(0);
    if (source == Source::Constant) {
      a = s.curve(inner, t, t * t, -1, 1);
    } else if (source == Source::Varying) {
      a = s.curve(inner, t, t * t * s.b.time(), -1, 1);
    } else {
      std::vector<double> xy;
      for (int k = 0; k <= 64; ++k) {
        const double x = -1 + k / 32.0;
        xy.insert(xy.end(), {x, x * x});
      }
      a = s.sampled(inner, 0, 64, 2, xy);
    }
    const auto z = s.path(view, data_of(kTriangle));
    *m = morph(s, view, a, z, iv);
  };
  {
    SCOPED_TRACE("a constant curve");
    Package s;
    std::uint32_t m = 0, view = 0;
    fill(s, Source::Constant, true, &m, &view);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d).has_value());
    ASSERT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
    const std::string text = messages(d);
    EXPECT_NE(text.find("runtime input 'zoom'"), std::string::npos) << text;
    EXPECT_NE(text.find("Group (node " + std::to_string(view) + ")"), std::string::npos) << text;
    EXPECT_NE(text.find("SampledCurve"), std::string::npos) << text;
    EXPECT_EQ(text.find(" or "), std::string::npos) << "one remedy: " << text;
    EXPECT_EQ(text.find("independent of the runtime input"), std::string::npos) << text;
  }
  {
    SCOPED_TRACE("the remedy: the function sampled at build");
    std::vector<std::uint8_t> bytes[2];
    for (const bool slider : {false, true}) {
      Package s;
      std::uint32_t m = 0, view = 0;
      fill(s, Source::Sampled, slider, &m, &view);
      const auto built = build(s);
      ASSERT_TRUE(built);
      bytes[slider] = morph_bytes(*built, m);
    }
    ASSERT_FALSE(bytes[0].empty());
    EXPECT_EQ(bytes[0], bytes[1]);
  }
  {
    // A camera that only pans on the input leaves the curve's stretch unchanged: still refused
    // (closed, as on trunk), with the general message, which claims no scale.
    SCOPED_TRACE("a constant curve under a camera that pans on the input");
    Package s;
    std::uint32_t m = 0, view = 0;
    fill(s, Source::Constant, true, &m, &view, true);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d).has_value());
    ASSERT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
    EXPECT_NE(messages(d).find("independent of the runtime input"), std::string::npos) << messages(d);
    EXPECT_EQ(messages(d).find("SampledCurve"), std::string::npos) << messages(d);
  }
  {
    SCOPED_TRACE("a curve that varies in time");
    Package s;
    std::uint32_t m = 0, view = 0;
    fill(s, Source::Varying, true, &m, &view);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d).has_value());
    ASSERT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
    EXPECT_NE(messages(d).find("independent of the runtime input"), std::string::npos) << messages(d);
    EXPECT_EQ(messages(d).find("SampledCurve"), std::string::npos) << messages(d);
  }
}

// A constant curve whose x and y come through a read of another node is not one the SDK can
// sample at construction: the general message, not the sampled-curve remedy.
TEST(Morph, ACurveConstantThroughAReadUnderACameraOnARuntimeInputKeepsTheGeneralMessage) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  const std::uint32_t view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::Scale, expr({(s.slider("zoom") + 1).id, s.b.constant(1).id, s.b.constant(1).id}));
  const std::uint32_t anchor = s.path(0, data_of(kSquare));  // static, outside the camera
  const E t = s.b.param(0);
  const auto a = s.curve(view, t, t * t * read(s, anchor, C::PointsBox, 3), -1, 1);
  const auto z = s.path(view, data_of(kTriangle));
  morph(s, view, a, z, iv);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d).has_value());
  ASSERT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
  EXPECT_NE(messages(d).find("independent of the runtime input"), std::string::npos) << messages(d);
  EXPECT_EQ(messages(d).find("SampledCurve"), std::string::npos) << messages(d);
}

// The bake does not read the camera's transform, so a camera that follows a morph's box in
// its own coordinates (Read.frame the view group) is no cycle for a morph under it: the
// endpoints' and the parent's reach stops at the group. A curve endpoint's sampling reads the
// camera's stretch, so with one the morph still waits for itself.
TEST(Morph, ACameraFollowingAMorphUnderItIsNoCycleUnlessAnEndpointIsACurve) {
  for (const bool curve : {false, true}) {
    SCOPED_TRACE(curve ? "a curve endpoint" : "a path endpoint");
    Package s;
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const std::uint32_t view = s.group();
    s.pkg->composition->view_group = view;
    const E t = s.b.param(0);
    const auto a = curve ? s.curve(view, t, t * t, -1, 1) : s.path(view, data_of(kSquare));
    const auto z = s.path(view, data_of(kTriangle));
    s.base(z, P::Translation, constant({0.5, 0.25, 0}));
    const auto m = morph(s, view, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    s.base(view, P::Translation,
           expr({(read(s, m, C::PointsBox, 3) * -1.0).id, s.b.constant(0).id, s.b.constant(0).id}));
    s.pkg->composition->reads.back()->frame = view;
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    EXPECT_EQ(built.has_value(), !curve) << messages(d);
    EXPECT_EQ(d.contains("EXPR_READ_CYCLE"), curve) << messages(d);
    if (!curve && built) {  // and bakes
      ir::Diagnostics d2;
      const auto container = ir::parse_container(built->file, ir::Verify::Full, d2);
      ASSERT_TRUE(container) << messages(d2);
      const auto* baked = container->package()->baked();
      EXPECT_TRUE(baked && baked->morphs() && baked->morphs()->size() == 1);
    }
  }
}

// A planar camera (scale and in-plane angle) over content that stands off its plane: the source
// flipped about Y and placed at z = 1. The screen draws content through the x and y rows of its
// world transform, and a planar camera's z column is 0 there, so the bake, taken in the camera's
// coordinates, is drawn where the source is: at progress 0 the morph's drawn points are the
// source's, and its MorphData bytes are those under the identity camera.
TEST(Morph, UnderAPlanarCameraAnEndpointOffItsPlaneBakesWhereItIsDrawn) {
  std::vector<std::uint8_t> bytes[2];
  for (const bool camera : {false, true}) {
    SCOPED_TRACE(camera ? "scale (2, 0.5), angle 0.7" : "the identity camera");
    Package s;
    const auto iv = s.frames(10);
    s.t().root = s.seq({iv, s.frames(2)});
    const std::uint32_t view = s.group();
    s.pkg->composition->view_group = view;
    if (camera) {
      s.base(view, P::Scale, constant({2, 0.5, 1}));
      s.base(view, P::Angle, constant({0.7}));
    }
    const auto a = s.path(view, data_of(kTriangle));
    s.base(a, P::Rotation, constant({0, 1, 0, 0}));  // half a turn about Y: x mirrored, z reversed
    s.base(a, P::Translation, constant({0.25, 0.5, 1}));
    const auto z = s.path(view, data_of(kSquare));
    const auto m = morph(s, view, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    const auto built = build(s);
    ASSERT_TRUE(built);
    bytes[camera] = morph_bytes(*built, m);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene scene = e->evaluate(0);
    const std::vector<double> drawn = through(scene.nodes[m].world, geometry(scene, m).points);
    const std::vector<double> source = through(scene.nodes[a].world, kTriangle.points);
    // Each of the source's drawn corners is a drawn point of the morph (alignment adds points
    // on its edges, and keeps the corners).
    for (std::size_t k = 0; k + 1 < source.size(); k += 2) {
      double nearest = INFINITY;
      for (std::size_t j = 0; j + 1 < drawn.size(); j += 2)
        nearest = std::min(nearest, std::hypot(drawn[j] - source[k], drawn[j + 1] - source[k + 1]));
      EXPECT_LE(nearest, 1e-12) << "corner " << k / 2;
    }
  }
  ASSERT_FALSE(bytes[0].empty());
  EXPECT_EQ(bytes[0], bytes[1]);
}

TEST(Morph, ARuntimeInputInAHeldMorphsProgressIsRefused) {
  for (const char* how : {"base", "clip", "read"})
    for (const bool named : {true, false}) {
      SCOPED_TRACE(std::string(how) + (named ? ", named" : ", not named"));
      Package s;
      const auto iv1 = s.frames(10), iv2 = s.frames(10);
      s.t().root = s.seq({iv1, iv2, s.frames(2)});
      const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing)), tri = s.path(0, data_of(kTriangle));
      const auto one = morph(s, 0, a, z, iv1);
      const std::string h = how;
      if (h == "base") {
        s.base(one, P::MorphProgress, expr({s.slider("k").id}));
      } else if (h == "clip") {
        s.tween(one, P::MorphProgress, iv1, constant({0}), expr({s.slider("k").id}));
      } else {
        const auto t = tracker(s);
        s.base(t, P::Value, expr({s.slider("k").id, s.b.constant(0).id}));
        s.base(one, P::MorphProgress, expr({read(s, t, C::Property, 0, P::Value).id}));
      }
      const auto two = morph(s, 0, named ? one : z, tri, iv2);
      ir::Diagnostics d;
      const bool built = ir::build_package(s.wire(), d).has_value();
      EXPECT_EQ(built, !named) << messages(d);
      EXPECT_EQ(d.contains("RUNTIME_INPUT_IN_BAKED_SINK"), named) << messages(d);
      if (named)
        EXPECT_NE(messages(d).find("node " + std::to_string(two) + "): a Morph is baked at build, but its source Morph (node " +
                                   std::to_string(one) + ")'s progress"),
                  std::string::npos)
            << messages(d);
    }
  // A plain path may carry a progress (it does nothing there): on a slider it is no refusal of
  // the morph that names the path, whose bake does not read it.
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  const auto a = s.path(0, data_of(kSquare)), tri = s.path(0, data_of(kTriangle));
  s.base(a, P::MorphProgress, expr({s.slider("k").id}));
  morph(s, 0, a, tri, iv);
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(s.wire(), d).has_value()) << messages(d);
}

// ---------------------------------------------------------------- a Glyph's Choice (C3 AD9)

/// One glyph of hand_glyphs' three-item equation: a digit (item 0, a square at T(-2, 0) * L(0.5)),
/// hidden over `hide` and shown again over `show` by its Choice; morphs `out` (frames 10 to 30)
/// and `back` (frames 40 to 60), each from the glyph to itself. The Choice is empty from frame 25
/// to frame 50 (a tween of a constant holds its value after its interval), so the first morph
/// ends at the empty choice and the second starts there.
struct HideAndShow {
  Package s;
  HandEquation h;
  std::uint32_t glyph = 0, out = 0, back = 0, m1 = 0, m2 = 0;
  explicit HideAndShow(double empty = -1, std::size_t which = 0, S::MorphRule rule = S::MorphRule::Manim) {
    m1 = s.frames(20);
    m2 = s.frames(20);
    const auto hide = s.frames(10), show = s.frames(5);
    s.t().root = s.par({s.seq({s.frames(10), m1, s.frames(10), m2, s.frames(10)}),
                        s.seq({s.frames(25), hide, s.frames(15), show, s.frames(15)})});
    h = three_items(s, true);
    glyph = h.glyphs[which];
    s.tween(glyph, P::Choice, hide, constant({empty}), constant({empty}));
    s.tween(glyph, P::Choice, show, constant({0}), constant({0}));
    out = morph(s, 0, glyph, glyph, m1, 0, rule);
    back = morph(s, 0, glyph, glyph, m2, 0, rule);
  }
  std::unique_ptr<Built> build(ir::Diagnostics& d) {
    return build_staged(s, {.layout = [&](ir::PackageBuild& pb) { h.typeset(pb); }}, d);
  }
};

TEST(Morph, AGlyphAtTheEmptyChoiceIsAPointAtChoiceZerosPlacement) {
  // A digit to the empty choice and back (C3 AD9): at the empty choice the endpoint is an empty
  // path at choice 0's placement, so each morph shrinks the digit to, or grows it from, the
  // point where choice 0's item is placed: Manim's null curve there, four times the point.
  const curve::PathD digit = moved(curve::PathD{{0, 1, 1, 1, 4}, {-1, -1, 1, -1, 1, 1, -1, 1}}, 0.5, 0.5, -2, 0);
  const std::vector<double> point = {-2, 0, -2, 0, -2, 0, -2, 0};
  for (const double empty : {-1.0, std::numeric_limits<double>::quiet_NaN(), 1.0, 0.5}) {
    SCOPED_TRACE(empty);  // below 0, NaN, past the last choice (no alternates), not an integer
    HideAndShow f(empty);
    ir::Diagnostics d;
    auto built = f.build(d);
    ASSERT_TRUE(built) << messages(d);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    // The instants sampled: the empty choice holds from frame 25 to 50, and choice 0 around it.
    EXPECT_EQ(e->evaluate(10 * f.s.frame).nodes[f.glyph][P::Choice][0], 0);
    EXPECT_FALSE(glyph_choice(e->evaluate(29 * f.s.frame).nodes[f.glyph][P::Choice][0], 1));
    EXPECT_FALSE(glyph_choice(e->evaluate(40 * f.s.frame).nodes[f.glyph][P::Choice][0], 1));
    EXPECT_EQ(e->evaluate(59 * f.s.frame).nodes[f.glyph][P::Choice][0], 0);
    const auto out = bake_of(*built, f.out), back = bake_of(*built, f.back);
    ASSERT_TRUE(out && back);
    const curve::Aligned shrink = curve::align(curve::manim_points(digit), point, curve::MorphRule::Manim);
    const curve::Aligned grow = curve::align(point, curve::manim_points(digit), curve::MorphRule::Manim);
    EXPECT_EQ(out->verbs, shrink.verbs);
    EXPECT_EQ(out->source, shrink.source);
    EXPECT_EQ(out->target, shrink.target);
    EXPECT_EQ(back->verbs, grow.verbs);
    EXPECT_EQ(back->source, grow.source);
    EXPECT_EQ(back->target, grow.target);
    // Every point of the empty end is the placement, to rounding: Manim's alignment subdivides
    // the null curve, interpolating between equal points.
    for (std::size_t k = 0; k + 1 < out->target.size(); k += 2) {
      EXPECT_NEAR(out->target[k], -2.0, 1e-15) << k;
      EXPECT_NEAR(out->target[k + 1], 0.0, 1e-15) << k;
    }
    EXPECT_EQ(out->target, back->source);
    EXPECT_EQ(out->source, back->target);
    // The style is the glyph's own at either end.
    EXPECT_EQ(out->source_style, out->target_style);
  }
}

TEST(Morph, UnderTheTopologyRuleEveryContourMeetsTheEmptyChoicesPoint) {
  // Glyph 2 holds two closed contours, placed at T(2, 0) * L(0.5). Against the empty choice the
  // topology rule's box map has no scale to carry from a point, so each contour would shrink to
  // its own offset from it: the bake keeps the rule's alignment of the glyph's contours (verbs and
  // that end as curve::align gives them) and sets every point of the empty end to the placement.
  HideAndShow f(-1, 2, S::MorphRule::Topology);
  ir::Diagnostics d;
  auto built = f.build(d);
  ASSERT_TRUE(built) << messages(d);
  // Item 2 at its placement, as the renderer reads it: two closed subpaths.
  const std::vector<double> point = {2, 0, 2, 0, 2, 0, 2, 0};
  const S::PathData* item = flatbuffers::GetRoot<S::PathData>(f.h.outlines[2].data());
  curve::PathD glyph{{item->verbs()->begin(), item->verbs()->end()}, {item->points()->begin(), item->points()->end()}};
  glyph = moved(glyph, 0.5, 0.5, 2, 0);
  for (const bool empty_is_target : {true, false}) {
    SCOPED_TRACE(empty_is_target);
    const auto bake = bake_of(*built, empty_is_target ? f.out : f.back);
    ASSERT_TRUE(bake);
    const curve::Aligned rule = empty_is_target
                                    ? curve::align(curve::manim_points(glyph), point, curve::MorphRule::Topology)
                                    : curve::align(point, curve::manim_points(glyph), curve::MorphRule::Topology);
    EXPECT_EQ(bake->verbs, rule.verbs);
    EXPECT_EQ(empty_is_target ? bake->source : bake->target, empty_is_target ? rule.source : rule.target);
    const std::vector<double>& empty = empty_is_target ? bake->target : bake->source;
    const std::vector<double>& unset = empty_is_target ? rule.target : rule.source;
    ASSERT_EQ(empty.size(), unset.size());
    for (std::size_t k = 0; k + 1 < empty.size(); k += 2) {
      EXPECT_EQ(empty[k], 2.0) << k;
      EXPECT_EQ(empty[k + 1], 0.0) << k;
    }
    // The rule alone would not have met the point everywhere: what the bake sets is needed.
    bool apart = false;
    for (std::size_t k = 0; k + 1 < unset.size(); k += 2) apart = apart || unset[k] != 2.0 || unset[k + 1] != 0.0;
    EXPECT_TRUE(apart);
  }
}

TEST(Morph, AGlyphEndpointTakesTheAlternateItsChoiceSelects) {
  // One glyph declaring items 1 and 2 of the three-item equation as its alternates; its Choice is
  // 1 from the morph's start, so the morph's source is item 1's outline at item 1's placement
  // (T(0, 0) * L(0.5)), not its own item's. The target is a plain square.
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({s.frames(5), iv});
  HandEquation h = three_items(s, false);
  S::GlyphT g;
  g.source_start = 0;
  g.source_end = 1;
  g.alternates = {S::GlyphAlt(1, 2, 0, kNoItem), S::GlyphAlt(2, 3, 0, kNoItem)};
  S::NodeKindUnion k;
  k.Set(std::move(g));
  const auto glyph = s.add(std::move(k), h.node, "Glyph");
  h.glyphs = {glyph};
  s.base(glyph, P::Choice, constant({1}));
  const auto z = s.path(0, data_of(kSquare));
  const auto m = morph(s, 0, glyph, z, iv);
  ir::Diagnostics d;
  auto built = build_staged(s, {.layout = [&](ir::PackageBuild& pb) { h.typeset(pb); }}, d);
  ASSERT_TRUE(built) << messages(d);
  const auto bake = bake_of(*built, m);
  ASSERT_TRUE(bake);
  // Item 1: a line and a cubic, open, from (-1, -1); at L(0.5) and no translation.
  const curve::PathD item1 = moved(curve::PathD{{0, 1, 3}, {-1, -1, 0, 1, 0.5, 1.5, 1, 0.5, 1, -1}}, 0.5, 0.5, 0, 0);
  const curve::Aligned want = aligned(item1, kSquare);
  EXPECT_EQ(bake->source, want.source);
  EXPECT_EQ(bake->target, want.target);
}

/// A morph from glyph 0 to glyph 1 of hand_glyphs' equation, its Choice set by `choose` (on
/// the glyphs, before the morph is added); the build, staged as K1's with the typeset stand-in.
std::unique_ptr<Built> glyph_morph(const std::function<void(Package&, std::uint32_t a, std::uint32_t z)>& choose,
                                   std::uint32_t& morph_node, ir::Diagnostics& d) {
  Package s;
  s.t().root = s.frames(10);
  HandEquation h = three_items(s, true);
  choose(s, h.glyphs[0], h.glyphs[1]);
  morph_node = morph(s, 0, h.glyphs[0], h.glyphs[1], 0);
  return build_staged(s, {.layout = [&](ir::PackageBuild& pb) { h.typeset(pb); }}, d);
}

TEST(Morph, AGlyphEndpointsChoiceIsBakedAsAConstant) {
  std::uint32_t m = 0;
  ir::Diagnostics d;
  auto built = glyph_morph([](Package& s, std::uint32_t, std::uint32_t z) { s.base(z, P::Choice, constant({0})); }, m, d);
  ASSERT_TRUE(built) << messages(d);
  EXPECT_TRUE(bake_of(*built, m));
}

TEST(Morph, AGlyphEndpointsChoiceOnARuntimeInputIsRefused) {
  // A runtime input in a Choice an endpoint takes is RUNTIME_INPUT_IN_BAKED_SINK (C3 AD9), on
  // the source or the target, or through a node the Choice reads.
  enum Where { Source, Target, ThroughARead };
  for (const Where where : {Source, Target, ThroughARead}) {
    SCOPED_TRACE(int(where));
    std::uint32_t m = 0;
    ir::Diagnostics d;
    auto built = glyph_morph(
        [&](Package& s, std::uint32_t a, std::uint32_t z) {
          switch (where) {
            case Source: s.base(a, P::Choice, expr({s.slider("k").id})); break;
            case Target: s.base(z, P::Choice, expr({s.slider("k").id})); break;
            case ThroughARead: {
              const auto t = tracker(s);
              s.base(t, P::Value, expr({s.slider("k").id, s.b.constant(0).id}));
              s.base(z, P::Choice, expr({read(s, t, C::Property, 0, P::Value).id}));
              break;
            }
          }
        },
        m, d);
    EXPECT_FALSE(built);
    EXPECT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
    EXPECT_NE(messages(d).find(where == Source ? "its source" : "its target"), std::string::npos) << messages(d);
  }
}

// An ExprPath endpoint (C3 AD6): the bake takes its points as they are evaluated at the sample,
// the source's at the interval's start with the steps there applied, the target's in the left
// limit of its end. Points that follow time are the ones of that instant, constant ones the
// ones written. Intervals on quarter seconds, so the times are exact: the start is at 0.25 s,
// the end at 0.75 s.
TEST(Morph, AnExprPathEndpointIsBakedAsEvaluatedAtItsSample) {
  enum class Points { Constant, Timed };
  struct Case {
    const char* what;
    bool is_source;  // the ExprPath is the morph's source; else its target
    Points points;
    double apex;  // the y of the triangle's third point at the sample
  };
  const std::vector<Case> cases = {
      {"a source that follows time", true, Points::Timed, 3},
      {"a constant source", true, Points::Constant, 2},
      {"a target that follows time", false, Points::Timed, 5},
      {"a constant target", false, Points::Constant, 2},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    Package s;
    const auto z1 = s.elastic(0), iv = s.frames(30), z2 = s.elastic(0);
    s.t().root = s.seq({s.frames(15), z1, iv, z2, s.frames(5)});
    // A triangle whose third point is at y = 2, or at 2 + 4 t.
    const E apex = c.points == Points::Timed ? s.b.constant(2) + s.b.constant(4) * s.b.time() : s.b.constant(2);
    const auto x = s.expr_path(0, path_verbs(kTriangle.verbs),
                               {s.b.constant(0), s.b.constant(0), s.b.constant(2), s.b.constant(0), s.b.constant(1), apex});
    const auto other = s.path(0, data_of(kSquare));
    // A step at the start moves it (applied to a source); one at the end does not move a target.
    s.tween(x, P::Translation, c.is_source ? z1 : z2, constant({7, 0, 0}), constant({7, 0, 0}));
    const auto m = c.is_source ? morph(s, 0, x, other, iv) : morph(s, 0, other, x, iv);
    auto built = build(s);
    ASSERT_TRUE(built);
    const auto bake = bake_of(*built, m);
    ASSERT_TRUE(bake);

    const curve::PathD at_sample = moved({kTriangle.verbs, {0, 0, 2, 0, 1, c.apex}}, 1, 1, c.is_source ? 7 : 0, 0);
    const curve::Aligned want = c.is_source ? aligned(at_sample, kSquare) : aligned(kSquare, at_sample);
    EXPECT_EQ(bake->verbs, want.verbs);
    EXPECT_EQ(bake->source, want.source);
    EXPECT_EQ(bake->target, want.target);

    // And that is what the evaluator gives the node in that state of that instant.
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    ir::Diagnostics none;
    const EvaluatedScene scene = c.is_source ? e->evaluate_in(15 * s.frame, InstantState::StepsApplied, none)
                                             : e->evaluate_in(45 * s.frame, InstantState::LeftLimit, none);
    EXPECT_TRUE(none.items().empty()) << messages(none);
    EXPECT_EQ(geometry(scene, x).verbs, at_sample.verbs);
    EXPECT_EQ(through(scene.nodes[x].world, geometry(scene, x).points), at_sample.points);
    // Not the points of another instant, where they follow time.
    const std::vector<double> later = geometry(e->evaluate(30 * s.frame), x).points;
    EXPECT_EQ(later[5], c.points == Points::Timed ? 4.0 : 2.0);
  }
}

// An ExprPath endpoint carries runtime inputs itself (nothing of an ExprPath is baked, but a
// morph of one is): refused by the same code, and by nothing else.
TEST(Morph, ARuntimeInputInAnExprPathEndpointIsRefused) {
  Package s;
  s.t().root = s.frames(10);
  const auto z = s.path(0, data_of(kTriangle));
  S::ExprPathT ep;
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  const std::vector<std::uint8_t> verbs{0, 1};
  ep.verbs = std::make_unique<S::ResourceRef>(s.ref(finish(fbb, S::CreatePathVerbsDirect(fbb, &verbs))));
  ep.points = std::make_unique<S::ExprRefT>();
  ep.points->outputs = {s.b.constant(0).id, s.b.constant(0).id, s.slider("k").id, s.b.constant(1).id};
  S::Path2DT p;
  p.source.Set(std::move(ep));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto a = s.add(std::move(k), 0, "ExprPath");
  morph(s, 0, a, z, 0);
  const ir::Diagnostics d = refused(s);
  ASSERT_EQ(d.items().size(), 1u) << messages(d);
  EXPECT_EQ(d.items()[0].code->code, "RUNTIME_INPUT_IN_BAKED_SINK") << messages(d);
}

/// A shape that follows `of`'s box: its x is the box's largest x over every control point.
std::uint32_t follower(Package& s, std::uint32_t of, const curve::PathD& shape = kTriangle) {
  const auto n = s.path(0, data_of(shape));
  s.base(n, P::Translation, expr({read(s, of, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  return n;
}

// Morphs bake in the order of what their endpoints reach. A label follows the first morph's
// box and is the second morph's source: the second bakes it as it stands at its own start,
// with the first morph's geometry in place (at its target then), not the empty shape a morph
// not baked yet has.
TEST(Morph, ASourceThatFollowsAnEarlierMorphsBoxIsBakedAsItStands) {
  Package s;
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two, s.frames(2)});
  // Declared second-morph first, so node order is not what orders them.
  const auto target2 = s.path(0, data_of(kSquare));
  const std::uint32_t second = morph(s, 0, 0, target2, two);  // its source is set below
  const auto a = s.path(0, data_of(kSquare));
  const auto z = s.path(0, data_of(moved(kSquare, 2, 2, 0, 0)));  // reaches x = 2
  const auto first = morph(s, 0, a, z, one);
  s.tween(first, P::MorphProgress, one, constant({0}), constant({1}));
  const auto label = follower(s, first);
  s.pkg->composition->nodes[second]->kind.AsPath2D()->source.AsMorph()->source = label;

  ir::Diagnostics d;
  const auto levels = plan_morphs(s.pack(), d);
  ASSERT_TRUE(levels) << messages(d);
  EXPECT_EQ(*levels, (std::vector<std::vector<std::uint32_t>>{{first}, {second}}));

  auto built = build(s);
  ASSERT_TRUE(built);
  const auto bake = bake_of(*built, second);
  ASSERT_TRUE(bake);
  // At frame 10 the first morph is at progress 1: the label stands at x = 2.
  const curve::Aligned want = aligned(moved(kTriangle, 1, 1, 2, 0), kSquare);
  EXPECT_EQ(bake->source, want.source);
  EXPECT_EQ(bake->target, want.target);
}

// A member of a group morphs, then the group grows about its own centre: Manim's Transform
// followed by a scale of the group. The later clip captures the group's box, the morph in
// it, at its own start, which is the morph's end: after the source's sample, and not in the
// left limit the target's is taken in. So the morph's parent does not depend on the morph,
// and the scene builds.
TEST(Morph, ACaptureALaterClipTakesIsNoDependency) {
  Package s;
  const auto iv = s.frames(10), grow = s.frames(10);
  s.t().root = s.seq({iv, grow, s.frames(2)});
  const auto g = s.group();
  const curve::PathD from = moved(kSquare, 1, 1, 3, 0), to = moved(kSquare, 2, 2, 3, 0);  // about x = 3
  const auto a = s.path(g, data_of(from)), z = s.path(g, data_of(to));
  const auto m = morph(s, g, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  // The group doubles about the centre of its box as captured: x' = k x + c (1 - k).
  const E k = s.b.param(0) + 1.0;
  const E c = (captured(s, g, C::AnchorBox, 0) + captured(s, g, C::AnchorBox, 3)) * 0.5;
  progress(s, g, P::Scale, grow, {k, k, s.b.constant(1)});
  progress(s, g, P::Translation, grow, {c * (1.0 - k), s.b.constant(0), s.b.constant(0)});
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto bake = bake_of(*built, m);
  ASSERT_TRUE(bake);
  EXPECT_EQ(bake->target, aligned(from, to).target);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene end = e->evaluate(20 * s.frame);
  EXPECT_EQ(end.nodes[g][P::Scale][0], 2);
  EXPECT_EQ(end.nodes[g][P::Translation][0], -3);  // the box was 1 to 5 when the clip began
}

// A capture taken by the instant a sample is taken at is a dependency. Here an endpoint's own
// clip captures the morph's box, so the endpoint would depend on the morph it is baked into:
// refused when the clip starts before the endpoint's sample, and at that instant where the
// sample has the steps applied (the source, at the start), but not where the sample is the
// left limit (the target, at the end), nor when the clip starts later.
TEST(Morph, ACaptureTakenByTheSampleIsADependency) {
  struct Case {
    bool source;         // the endpoint whose clip captures
    std::int64_t start;  // the clip's first frame; the morph runs from 10 to 20
    bool refused;
  };
  for (const Case& c : {Case{true, 9, true}, Case{true, 10, true}, Case{true, 11, false}, Case{false, 19, true},
                        Case{false, 20, false}}) {
    SCOPED_TRACE(std::string(c.source ? "source" : "target") + ", a clip from frame " + std::to_string(c.start));
    Package s;
    const auto iv = s.frames(10), hold = s.frames(3);
    s.t().root = s.par({s.seq({s.frames(10), iv, s.frames(10)}), s.seq({s.frames(c.start), hold, s.frames(27 - c.start)})});
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
    const auto m = morph(s, 0, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    progress(s, c.source ? a : z, P::Translation, hold,
             {captured(s, m, C::PointsBox, 3), s.b.constant(0), s.b.constant(0)});
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    EXPECT_EQ(built.has_value(), !c.refused) << messages(d);
    EXPECT_EQ(d.contains("EXPR_READ_CYCLE"), c.refused) << messages(d);
    if (c.refused) EXPECT_NE(messages(d).find("node " + std::to_string(m)), std::string::npos) << messages(d);
  }
}

// Only a clip that can give a value at a sample is a dependency of it, and a captured node is
// followed as it stood when captured. The morph runs over frames 10 to 20: its source is
// sampled at 10 with the steps applied, its target in the left limit of 20.
TEST(Morph, OnlyClipsThatGiveAValueAtASampleAreDependencies) {
  struct Scene {
    Package s;
    std::uint32_t a = 0, z = 0, m = 0;
    std::vector<std::uint32_t> branches;  // beside the morph's interval, each 30 frames
    /// An interval over the frames `from` to `to`.
    std::uint32_t span(std::int64_t from, std::int64_t to) {
      const auto iv = s.frames(to - from);
      branches.push_back(s.seq({s.frames(from), iv, s.frames(30 - to)}));
      return iv;
    }
  };
  struct Case {
    const char* what;
    bool refused;
    std::function<void(Scene&)> make;
  };
  auto box = [](Scene& f, bool capture) {
    return std::vector<E>{read(f.s, f.m, C::PointsBox, 3, P::Translation, capture), f.s.b.constant(0), f.s.b.constant(0)};
  };
  auto ids = [](const std::vector<E>& v) {
    std::vector<std::uint32_t> out;
    for (const E& e : v) out.push_back(e.id);
    return out;
  };
  const std::vector<Case> cases = {
      // (a) A released clip that ended before the sample holds nothing there.
      {"the source's released clip, over by frame 5, captures the morph's box", false,
       [&](Scene& f) {
         const auto c = progress(f.s, f.a, P::Translation, f.span(2, 5), box(f, true));
         f.s.track(f.a, P::Translation).clips[c]->release = true;
       }},
      {"the same clip, not released, holds what it captured", true,
       [&](Scene& f) { progress(f.s, f.a, P::Translation, f.span(2, 5), box(f, true)); }},
      // (b) A clip that starts after the sample gives nothing to it, whatever it reads.
      {"the source's clip from frame 12 follows the morph's box", false,
       [&](Scene& f) { f.s.expr_clip(f.a, P::Translation, f.span(12, 15), ids(box(f, false))); }},
      {"the source's clip from frame 8 to 12 follows the morph's box", true,
       [&](Scene& f) { f.s.expr_clip(f.a, P::Translation, f.span(8, 12), ids(box(f, false))); }},
      {"the source's clip from frame 6 to 9 followed the morph's box, and holds its end", true,
       [&](Scene& f) { f.s.expr_clip(f.a, P::Translation, f.span(6, 9), ids(box(f, false))); }},
      {"the same clip, released", false,
       [&](Scene& f) {
         const auto c = f.s.expr_clip(f.a, P::Translation, f.span(6, 9), ids(box(f, false)));
         f.s.track(f.a, P::Translation).clips[c]->release = true;
       }},
      // (c) A capture is of its instant: what the captured node comes to depend on later is
      // not what was captured.
      {"the target captured a tracker at frame 2; the tracker captures the morph's box at 10", false,
       [&](Scene& f) {
         const auto t = tracker(f.s);
         progress(f.s, f.z, P::Translation, f.span(2, 5),
                  {captured(f.s, t, C::Property, 0, P::Value), f.s.b.constant(0), f.s.b.constant(0)});
         progress(f.s, t, P::Value, f.span(10, 13), {captured(f.s, f.m, C::PointsBox, 3), f.s.b.constant(0)});
       }},
      {"the target captured the tracker at frame 12, after the tracker captured the morph's box", true,
       [&](Scene& f) {
         const auto t = tracker(f.s);
         progress(f.s, f.z, P::Translation, f.span(12, 15),
                  {captured(f.s, t, C::Property, 0, P::Value), f.s.b.constant(0), f.s.b.constant(0)});
         progress(f.s, t, P::Value, f.span(10, 13), {captured(f.s, f.m, C::PointsBox, 3), f.s.b.constant(0)});
       }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    Scene f;
    const auto iv = f.s.frames(10);
    f.branches.push_back(f.s.seq({f.s.frames(10), iv, f.s.frames(10)}));
    f.a = f.s.path(0, data_of(kSquare));
    f.z = f.s.path(0, data_of(kTriangle));
    f.m = morph(f.s, 0, f.a, f.z, iv);
    f.s.tween(f.m, P::MorphProgress, iv, constant({0}), constant({1}));
    c.make(f);
    f.s.t().root = f.s.par(f.branches);
    ir::Diagnostics d;
    const auto built = ir::build_package(f.s.wire(), d);
    EXPECT_EQ(built.has_value(), !c.refused) << messages(d);
    EXPECT_EQ(d.contains("EXPR_READ_CYCLE"), c.refused) << messages(d);
  }
}

// A morph's source placed by a child's position in a view group's coordinates (Read.frame),
// and the view following the morph's box: the source reads nothing of the view's own place,
// so the morph does not depend on itself.
TEST(Morph, ASourceReadingInAViewThatFollowsTheMorphIsNoCycle) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  const auto view = s.group();
  const auto child = s.group(view);
  s.base(child, P::Translation, constant({1.5, 0, 0}));
  const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
  s.base(a, P::Translation, expr({read(s, child, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.pkg->composition->reads.back()->frame = view;
  const auto m = morph(s, 0, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  s.base(view, P::Translation, expr({read(s, m, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(s.wire(), d)) << messages(d);
  EXPECT_FALSE(d.contains("EXPR_READ_CYCLE")) << messages(d);
}

// A morph's source placed by a group's box in the group's own coordinates, and the group
// following the morph's box: the box reads the group's content, nothing of its own place.
TEST(Morph, ASourceReadingAGroupsBoxInItsOwnCoordinatesIsNoCycle) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  const auto g = s.group();
  s.path(g, data_of(kSquare));
  const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
  s.base(a, P::Translation, expr({read(s, g, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.pkg->composition->reads.back()->frame = g;
  const auto m = morph(s, 0, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  s.base(g, P::Translation, expr({read(s, m, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(s.wire(), d)) << messages(d);
  EXPECT_FALSE(d.contains("EXPR_READ_CYCLE")) << messages(d);
}

// Chains and framed reads together (C3 AD15 with V1's Read.frame): morph A lives in a group
// moved off the origin; morph B starts from A held at its end, under a group placed by the box
// of A's group in that group's own coordinates. B waits for A (its source, and what its parent
// reads), the box at B's start is the held shape's in the group's frame (the group's own place
// not in it), and B bakes from the held shape carried into its parent's space.
TEST(Morph, AChainUnderAFramedBoxReadOfTheHeldMorphsGroup) {
  Package s;
  const auto iv1 = s.frames(10), iv2 = s.frames(10);
  s.t().root = s.seq({iv1, iv2, s.frames(2)});
  const auto g = s.group();
  s.base(g, P::Translation, constant({2, 1, 0}));
  const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing)), tri = s.path(0, data_of(kTriangle));
  const auto one = morph(s, g, a, z, iv1);
  s.tween(one, P::MorphProgress, iv1, constant({0}), constant({1}));
  const auto holder = s.group();
  s.base(holder, P::Translation, expr({read(s, g, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.pkg->composition->reads.back()->frame = g;
  const auto two = morph(s, holder, one, tri, iv2);
  s.tween(two, P::MorphProgress, iv2, constant({0}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto levels = plan_morphs(*built->container->package(), d);
  ASSERT_TRUE(levels) << messages(d);
  EXPECT_EQ(*levels, (std::vector<std::vector<std::uint32_t>>{{one}, {two}}));
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene scene = e->evaluate(10 * s.frame);  // B's start: A held at its end
  const EvaluatedPath& held = geometry(scene, one);
  double right = -INFINITY;
  for (std::size_t k = 0; k + 1 < held.points.size(); k += 2) right = std::max(right, held.points[k]);
  const double tx = scene.nodes[holder][P::Translation][0];
  EXPECT_EQ(tx, right);  // in the group's frame: its own (2, 1) is not in it
  // The ring's right edge, at 2 in the world, is at 0 in the group placed at (2, 1); in the
  // world's coordinates the box would give 2.
  EXPECT_EQ(right, 0.0);
  std::vector<double> from = curve::aligned_manim_points({held.verbs, held.points});
  for (std::size_t k = 0; k + 1 < from.size(); k += 2) {
    from[k] = (from[k] + 2) - tx;  // through the group to the world, then into B's parent
    from[k + 1] = from[k + 1] + 1;
  }
  const auto bake = bake_of(*built, two);
  ASSERT_TRUE(bake);
  EXPECT_LE(max_diff(bake->source, curve::align(from, curve::manim_points(kTriangle), curve::MorphRule::Manim).source),
            1e-12);
}

/// A WarpClip on `node` over `interval`: (x, y) to (x + progress y, y).
void warp(Package& s, std::uint32_t node, std::uint32_t interval) {
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  w.map->outputs = {(s.b.param(1) + s.b.param(0) * s.b.param(2)).id, s.b.param(2).id};
  S::ClipContentUnion u;
  u.Set(std::move(w));
  s.clip(node, P::Geometry, interval, std::move(u));
}

// A morph's source placed by a warped square's box in the coordinates of the card it lies
// on, and the card following the morph's box. The warp, started with the morph, captured
// the square's placement in the card, below the card's root: the card's own place is not
// in it, nor, while it has not started, is the screen placement a later warp captures.
TEST(Morph, ASourceReadingAWarpedBoxInItsEmbeddingIsNoCycle) {
  for (const bool card : {true, false}) {
    Package s;
    s.camera();
    const auto iv = s.frames(10), later = s.frames(4);
    s.t().root = s.seq({iv, later});
    const auto view = card ? s.group(0, S::Embedding::PlanarInWorld) : s.group();
    const auto sq = s.path(view, data_of(kSquare));
    warp(s, sq, card ? iv : later);
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
    s.base(a, P::Translation, expr({read(s, sq, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
    s.pkg->composition->reads.back()->frame = view;
    const auto m = morph(s, 0, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    s.base(view, P::Translation, expr({read(s, m, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
    ir::Diagnostics d;
    EXPECT_TRUE(ir::build_package(s.wire(), d)) << card << messages(d);
    EXPECT_FALSE(d.contains("EXPR_READ_CYCLE")) << card << messages(d);
  }
}

// A warp's start brings what placed its node then. On the screen that is its whole chain: a
// morph's source follows, in a view's coordinates, a square whose warp started before the
// morph, when a group above the view followed the morph's box (by a clip released since,
// while the warp holds what it captured). The morph waits for itself.
TEST(Morph, AWarpOnTheScreenBringsItsPlacementAtItsStart) {
  Package s;
  const auto w = s.frames(6), drive = s.frames(3), iv = s.frames(10);
  s.t().root = s.seq({s.par({w, drive}), iv, s.frames(2)});
  const auto top = s.group();
  const auto view = s.group(top);
  const auto sq = s.path(view, data_of(kSquare));
  warp(s, sq, w);
  const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
  s.base(a, P::Translation, expr({read(s, sq, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.pkg->composition->reads.back()->frame = view;
  const auto m = morph(s, 0, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  const auto c = s.expr_clip(top, P::Translation, drive,
                             {read(s, m, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id});
  s.track(top, P::Translation).clips[c]->release = true;
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
}

// Without a read in a frame, a warp's start brings its node's whole chain, as before reads
// named frames: on a card, the card's place too. Morph A's source follows a warped square on
// a card whose place followed morph B's box at the warp's start (a clip released before A
// starts): A bakes after B.
TEST(Morph, AFramelessWarpOnACardBringsTheCardsPlaceAtItsStart) {
  Package s;
  s.camera();
  const auto bi = s.frames(4), w = s.frames(6), drive = s.frames(3), ai = s.frames(6);
  s.t().root = s.seq({bi, s.par({w, drive}), ai, s.frames(2)});
  const auto b = morph(s, 0, s.path(0, data_of(kSquare)), s.path(0, data_of(kTriangle)), bi);
  s.tween(b, P::MorphProgress, bi, constant({0}), constant({1}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  const auto sq = s.path(card, data_of(kSquare));
  warp(s, sq, w);
  const auto c = s.expr_clip(card, P::Translation, drive,
                             {read(s, b, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id});
  s.track(card, P::Translation).clips[c]->release = true;
  const auto a = morph(s, 0, follower(s, sq), s.path(0, data_of(kTriangle)), ai);
  s.tween(a, P::MorphProgress, ai, constant({0}), constant({1}));
  ir::Diagnostics d;  // solved, so that each sample has its instant
  const std::vector<std::uint8_t> wire = s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d)) << messages(d);
  const auto levels = plan_morphs(pb->view(), d);
  ASSERT_TRUE(levels) << messages(d);
  EXPECT_EQ(*levels, (std::vector<std::vector<std::uint32_t>>{{b}, {a}}));
}

// A cycle among morphs: each one's source follows the other's box, so neither can be baked
// first. And a morph whose own source follows its box waits for itself.
TEST(Morph, ACycleAmongMorphsIsRefused) {
  {
    Package s;
    s.t().root = s.frames(10);
    const auto z = s.path(0, data_of(kSquare));
    const auto one = morph(s, 0, 0, z, 0), two = morph(s, 0, 0, z, 0);
    const auto follows_two = follower(s, two), follows_one = follower(s, one);
    s.pkg->composition->nodes[one]->kind.AsPath2D()->source.AsMorph()->source = follows_two;
    s.pkg->composition->nodes[two]->kind.AsPath2D()->source.AsMorph()->source = follows_one;
    const ir::Diagnostics d = refused(s);
    EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
    EXPECT_NE(messages(d).find("node " + std::to_string(one)), std::string::npos) << messages(d);
    EXPECT_NE(messages(d).find("node " + std::to_string(two)), std::string::npos) << messages(d);
  }
  {
    Package s;
    s.t().root = s.frames(10);
    const auto z = s.path(0, data_of(kSquare));
    const auto m = morph(s, 0, 0, z, 0);
    s.pkg->composition->nodes[m]->kind.AsPath2D()->source.AsMorph()->source = follower(s, m);
    const ir::Diagnostics d = refused(s);
    EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
    EXPECT_NE(messages(d).find("the morph itself"), std::string::npos) << messages(d);
  }
}

// The view-bake review's second round (C3 AD4, V2): where the bake takes nothing at or above
// the view group, nothing there orders it or ties it.

// A direct plan over a package whose morph names an endpoint it does not hold is refused as
// PACKAGE_INVALID, a view group or none: nothing is read of the missing node.
TEST(Morph, AnEndpointOutOfRangeUnderAViewGroupIsPackageInvalid) {
  Package s;
  s.t().root = s.frames(10);
  const std::uint32_t view = s.group();
  s.pkg->composition->view_group = view;
  const auto a = s.path(view, data_of(kSquare)), z = s.path(view, data_of(kTriangle));
  const auto m = morph(s, view, a, z, 0);
  s.pkg->composition->nodes[m]->kind.AsPath2D()->source.AsMorph()->source = 999;
  ir::Diagnostics d;
  EXPECT_FALSE(plan_morphs(s.pack(), d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
}

// A tie on the camera's translation at the source's instant, in a package with no reads: the
// morph, its endpoints and its parent all below the camera, takes nothing of the camera's
// place, so the tie is no concern of it. (A morph whose parent is the group itself is the
// next test's.)
TEST(Morph, ATieOnTheCameraIsNoConcernOfAMorphBelowIt) {
  for (const bool parent_is_group : {false, true}) {
    SCOPED_TRACE(parent_is_group ? "the morph's parent is the view group" : "the morph's parent is below it");
    Package s;
    const auto z1 = s.elastic(0), z2 = s.elastic(0), iv = s.frames(10);
    s.t().root = s.seq({s.frames(10), s.par({z1, z2, iv}), s.frames(5)});
    const std::uint32_t view = s.group();
    s.pkg->composition->view_group = view;
    s.tween(view, P::Translation, z1, constant({2, 0, 0}), constant({2, 0, 0}));
    s.tween(view, P::Translation, z2, constant({6, 0, 0}), constant({6, 0, 0}));
    // Then a pan over the morph: the tie is in the state before activation alone, which no
    // frame shows (as ATieInWhatASampleReachesIsRefused's).
    s.tween(view, P::Translation, iv, constant({1, 0, 0}), constant({0, 0, 0}));
    const std::uint32_t inner = parent_is_group ? view : s.group(view);
    const auto a = s.path(inner, data_of(kSquare)), z = s.path(inner, data_of(kTriangle));
    morph(s, inner, a, z, iv);
    ir::Diagnostics d;
    EXPECT_TRUE(ir::build_package(s.wire(), d).has_value()) << messages(d);
    EXPECT_FALSE(d.contains("AMBIGUOUS_PREDECESSOR")) << messages(d);
  }
}

// The morph's parent is the view group, whose opacity follows the morph's box in the group's
// own coordinates: the bake takes nothing of the group (the identity, in its coordinates), so
// the morph does not wait for itself.
TEST(Morph, AViewGroupThatIsTheMorphsParentAndReadsItIsNoCycle) {
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(2)});
  const std::uint32_t view = s.group();
  s.pkg->composition->view_group = view;
  const auto a = s.path(view, data_of(kSquare)), z = s.path(view, data_of(kTriangle));
  const auto m = morph(s, view, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  s.base(view, P::Opacity, expr({(read(s, m, C::PointsBox, 3) * 0.0 + 1.0).id}));
  s.pkg->composition->reads.back()->frame = view;
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(s.wire(), d).has_value()) << messages(d);
  EXPECT_FALSE(d.contains("EXPR_READ_CYCLE")) << messages(d);
}

// A warp held on the source captured its points below the view group (V1's warp_frames), in a
// package whose reads name no frame: the camera's translation reads the morph's stroke width.
// The warp's capture reaches the source's chain up to the group, not the camera, so the morph
// does not wait for itself.
TEST(Morph, AWarpedSourceUnderTheViewGroupReachesNoCameraThatReadsTheMorph) {
  Package s;
  const auto w = s.frames(4), iv = s.frames(10);
  s.t().root = s.seq({w, iv, s.frames(2)});
  const std::uint32_t view = s.group();
  s.pkg->composition->view_group = view;
  const auto a = s.path(view, data_of(kSquare)), z = s.path(view, data_of(kTriangle));
  warp(s, a, w);
  const auto m = morph(s, view, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  s.base(view, P::Translation,
         expr({(read(s, m, C::Property, 0, P::StrokeWidth) * 0.0).id, s.b.constant(0).id, s.b.constant(0).id}));
  ir::Diagnostics d;
  EXPECT_TRUE(ir::build_package(s.wire(), d).has_value()) << messages(d);
  EXPECT_FALSE(d.contains("EXPR_READ_CYCLE")) << messages(d);
}

// A state before activation may hold a value through two steps at one instant that nothing
// orders, where no frame shows it (a tween starts there too). The source is taken in that
// state: when what it reaches is tied, the morph is refused; the same tie on a node the morph
// does not reach is no concern of it.
TEST(Morph, ATieInWhatASampleReachesIsRefused) {
  for (const bool reached : {true, false}) {
    SCOPED_TRACE(reached);
    Package s;
    const auto z1 = s.elastic(0), z2 = s.elastic(0), iv = s.frames(10);
    s.t().root = s.seq({s.frames(10), s.par({z1, z2, iv}), s.frames(5)});
    const auto t = tracker(s);
    s.tween(t, P::Value, z1, constant({2, 0}), constant({2, 0}));
    s.tween(t, P::Value, z2, constant({6, 0}), constant({6, 0}));
    s.tween(t, P::Value, iv, constant({1, 0}), constant({0, 0}));
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kTriangle));
    const auto follows = s.group();  // reads the tracker: the morph's source, or a node apart
    s.base(reached ? a : follows, P::Translation,
           expr({read(s, t, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
    const auto m = morph(s, 0, a, z, iv);
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);
    EXPECT_EQ(built.has_value(), !reached) << messages(d);
    EXPECT_EQ(d.contains("AMBIGUOUS_PREDECESSOR"), reached) << messages(d);
    if (reached) {
      EXPECT_NE(messages(d).find("node " + std::to_string(m)), std::string::npos) << messages(d);
      EXPECT_NE(messages(d).find("node " + std::to_string(t)), std::string::npos) << messages(d);
    }
  }
}

// Springs are baked before morphs, each from its own track: a spring whose track reads
// nothing of the scene is baked whatever its node hangs under or sits beside. Here one is on
// a child of a group that follows a morph's box, one on a child of the morph, and one on the
// morph's own progress.
TEST(Morph, ASpringWhoseTrackReadsNoMorphIsBaked) {
  SquareToRing f;
  const auto parent = f.s.group();
  f.s.base(parent, P::Translation,
           expr({read(f.s, f.m, C::PointsBox, 3).id, f.s.b.constant(0).id, f.s.b.constant(0).id}));
  const auto under_follower = f.s.path(parent, data_of(kTriangle));
  f.s.spring(under_follower, P::Translation, f.iv, constant({0, 3, 0}), 120, 22);
  const auto under_morph = f.s.path(f.m, data_of(moved(kTriangle, 0.5, 0.5, 0, 0)));  // inside the morph's box in x
  f.s.spring(under_morph, P::Translation, f.iv, constant({0, 3, 0}), 120, 22);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene half = e->evaluate(15 * f.s.frame);
  for (const std::uint32_t n : {under_follower, under_morph}) {
    EXPECT_GT(half.nodes[n][P::Translation][1], 0);
    EXPECT_LT(half.nodes[n][P::Translation][1], 4.5);
  }
  // The follower's group stands at the right of the morph's box, and carries its child.
  double right = -INFINITY;
  for (std::size_t k = 0; k < geometry(half, f.m).points.size(); k += 2) right = std::max(right, geometry(half, f.m).points[k]);
  EXPECT_EQ(half.nodes[parent][P::Translation][0], right);
  EXPECT_EQ(half.nodes[under_follower].world[12], right);

  SquareToRing g;
  g.s.pkg->composition->tracks.clear();
  g.s.spring(g.m, P::MorphProgress, g.iv, constant({1}), 120, 22);
  built = build(g.s);
  ASSERT_TRUE(built);
  e = evaluator(*built);
  ASSERT_TRUE(e);
  const double p = e->evaluate(15 * g.s.frame).nodes[g.m][P::MorphProgress][0];
  EXPECT_GT(p, 0);
  EXPECT_LT(p, 1.5);
  EXPECT_EQ(geometry(e->evaluate(15 * g.s.frame), g.m).points, curve::morph_points(aligned(kSquare, kRing), p));
}

// The rule itself: a spring whose track reads a morph, or a node that depends on one, cannot
// be baked before it. What its track reads elsewhere does not matter (a read the build
// refuses for another reason today: the test below).
TEST(Morph, ASpringWhoseTrackReadsAMorphIsRefused) {
  struct Case {
    const char* what;
    bool refused;
    std::function<E(SquareToRing&)> x;  // the x of the spring's target
  };
  const std::vector<Case> cases = {
      {"the morph's box", true, [](SquareToRing& f) { return read(f.s, f.m, C::PointsBox, 3); }},
      {"the morph's style", true, [](SquareToRing& f) { return read(f.s, f.m, C::Property, 0, P::FillOpacity); }},
      {"the box of a group whose member follows the morph", true,
       [](SquareToRing& f) {
         const auto g = f.s.group();
         const auto member = f.s.path(g, data_of(kTriangle));
         f.s.base(member, P::Translation,
                  expr({read(f.s, f.m, C::PointsBox, 3).id, f.s.b.constant(0).id, f.s.b.constant(0).id}));
         return read(f.s, g, C::AnchorBox, 3);
       }},
      {"a tracker that follows the morph", true,
       [](SquareToRing& f) {
         const auto t = tracker(f.s);
         f.s.base(t, P::Value, expr({read(f.s, f.m, C::PointsBox, 3).id, f.s.b.constant(0).id}));
         return read(f.s, t, C::Property, 0, P::Value);
       }},
      {"the morph's source", false, [](SquareToRing& f) { return read(f.s, f.a, C::PointsBox, 3); }},
      {"a tracker apart", false,
       [](SquareToRing& f) {
         const auto t = tracker(f.s);
         f.s.base(t, P::Value, constant({2, 0}));
         return read(f.s, t, C::Property, 0, P::Value);
       }},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    SquareToRing f;
    const auto n = f.s.path(0, data_of(kTriangle));
    f.s.spring(n, P::Translation, f.iv, expr({c.x(f).id, f.s.b.constant(0).id, f.s.b.constant(0).id}), 120, 22);
    ir::Diagnostics d;
    EXPECT_EQ(check_springs_before_morphs(f.s.pack(), d), !c.refused) << messages(d);
    EXPECT_EQ(d.contains("BAKE_INPUT_UNAVAILABLE"), c.refused) << messages(d);
    if (c.refused) {
      EXPECT_NE(messages(d).find("Spring"), std::string::npos) << messages(d);
      EXPECT_NE(messages(d).find("node " + std::to_string(f.m)), std::string::npos) << messages(d);
    }
  }
}

// Through the build: the validation stage runs the check, before any bake, so the acceptance's
// case, a spring target that reads a morph's box, is refused by its own code. Until V1's
// spring bakes read the scene (its M4), validation also says that no spring's track reads
// another node yet; with them, this is the one refusal left.
TEST(Morph, ASpringTargetThatReadsAMorphsBoxIsRefusedBeforeAnyBake) {
  SquareToRing f;
  const auto n = f.s.path(0, data_of(kTriangle));
  f.s.spring(n, P::Translation, f.iv,
             expr({read(f.s, f.m, C::PointsBox, 3).id, f.s.b.constant(0).id, f.s.b.constant(0).id}), 120, 22);
  ir::Diagnostics d;
  const auto wire = f.s.wire();  // the build reads its resources in place (build.h)
  auto pb = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(pb) << messages(d);
  EXPECT_FALSE(ir::validate_stage(*pb, d));
  EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE")) << messages(d);
  EXPECT_TRUE(refused(f.s).contains("BAKE_INPUT_UNAVAILABLE"));
}

// A spring-driven source under a laid-out parent: the morph takes it where the layout's pose
// in force and the spring's bake put it at the morph's solved start.
TEST(Morph, ASpringDrivenSourceUnderALaidOutParentIsTakenAtItsSolvedStart) {
  Package s;
  S::NodeKindUnion flex;
  flex.Set(S::FlexContainerT{});
  const auto row = s.add(std::move(flex), 0, "Row");
  const auto a = s.path(row, data_of(kSquare));
  const auto z = s.path(0, data_of(kTriangle));
  const auto spring_span = s.frames(30), before = s.frames(10), iv = s.frames(10);
  s.t().root = s.par({spring_span, s.seq({before, iv})});
  s.spring(a, P::Translation, spring_span, constant({0, 3, 0}), 120, 22);
  const auto m = morph(s, 0, a, z, iv);
  ir::Diagnostics d;
  auto built = build_staged(s, {.layout = [&](ir::PackageBuild& pb) {
                              // The pose changes at the morph's start: the source is taken in the new one.
                              for (auto [frame, x] : {std::pair<std::int64_t, double>{0, 1}, {10, 7}}) {
                                auto box = std::make_unique<S::LayoutBoxT>();
                                box->node = a;
                                box->frame = frame;
                                box->origin = std::make_unique<S::Vec2>(x, 0);
                                box->min = std::make_unique<S::Vec2>(x - 1, -1);
                                box->max = std::make_unique<S::Vec2>(x + 1, 1);
                                pb.object().baked->layout.push_back(std::move(box));
                              }
                            }},
                            d);
  ASSERT_TRUE(built) << messages(d);
  const auto bake = bake_of(*built, m);
  ASSERT_TRUE(bake);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  ir::Diagnostics none;
  const EvaluatedScene at_start = e->evaluate_in(10 * s.frame, InstantState::StepsApplied, none);
  EXPECT_TRUE(none.items().empty()) << messages(none);
  const double y = at_start.nodes[a][P::Translation][1];
  EXPECT_GT(y, 0.1);  // the spring is under way
  EXPECT_NE(y, 3);
  EXPECT_EQ(at_start.nodes[a].world[12], 7);
  const curve::Aligned want = aligned(moved(kSquare, 1, 1, 7, y), kTriangle);
  EXPECT_EQ(bake->source, want.source);
}

// ------------------------------------------------------------------ a morph not baked yet

/// A morph in a group, built as the layout stage sees it (before the bake stage), or whole.
/// Around it: a shape that follows the morph's box (`reader`), one that follows the group's
/// (`boxer`, its box read the last read), a tween whose target reads the morph's box
/// (`chaser`, track 1), and a tweened shape that reads nothing (`free`, track 2).
struct MorphInAGroup {
  Package s;
  std::uint32_t g = 0, a = 0, z = 0, m = 0, reader = 0, boxer = 0, chaser = 0, free = 0, group_read = 0;
  MorphInAGroup() {
    const auto iv = s.frames(20);
    s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
    g = s.group();
    a = s.path(0, data_of(kSquare));
    z = s.path(0, data_of(kRing));
    m = morph(s, g, a, z, iv);
    s.pkg->composition->nodes[m]->provenance = at_line(57);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    reader = follower(s, m);
    boxer = follower(s, g);
    group_read = std::uint32_t(s.pkg->composition->reads.size() - 1);
    chaser = s.path(0, data_of(kTriangle));
    s.tween(chaser, P::Translation, iv, constant({0, 0, 0}),
            expr({read(s, m, C::PointsBox, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
    free = s.path(0, data_of(kTriangle));
    s.tween(free, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  }
  /// The package before the bake stage: solved, resolved, its entities made, no morph baked.
  std::unique_ptr<Built> unbaked() {
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    EXPECT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) &&
                ir::entity_stage(*pb, d))
        << messages(d);
    if (!pb || !d.items().empty()) return nullptr;
    auto so_far = pb->closed_so_far(d);
    EXPECT_TRUE(so_far) << messages(d);
    if (!so_far) return nullptr;
    auto out = std::make_unique<Built>();
    out->file = std::move(so_far->file);
    out->container = ir::parse_container(out->file, ir::Verify::Full, d);
    EXPECT_TRUE(out->container) << messages(d);
    return out->container ? std::move(out) : nullptr;
  }
};

std::optional<SceneEvaluator> deferred(const Built& b) {
  ir::Diagnostics d;
  auto e = SceneEvaluator::create(*b.container, d, {}, EvaluatorOptions{.defer_missing_bakes = true});
  EXPECT_TRUE(e) << messages(d);
  EXPECT_TRUE(d.items().empty()) << messages(d);
  return e;
}

bool nan(double x) { return std::isnan(x); }
bool all_nan(const std::vector<double>& v) { return !v.empty() && std::all_of(v.begin(), v.end(), nan); }
bool nan_bounds(const Bounds& b) {
  return std::all_of(b.min.begin(), b.min.end(), nan) && std::all_of(b.max.begin(), b.max.end(), nan);
}
/// Every property component, both transforms and the opacity of node `i` NaN.
bool masked(const EvaluatedScene& sc, std::uint32_t i) {
  const EvaluatedNode& n = sc.nodes[i];
  auto all = [](const auto& v) { return std::all_of(v.begin(), v.end(), nan); };
  return std::all_of(n.properties.begin(), n.properties.end(), all) && all(n.local) && all(n.world) && nan(n.opacity);
}

// AD8: no bake reads what is not there yet. Under defer_missing_bakes (the layout stage's
// evaluator, which runs before morphs bake) a Morph without its bake is what a Spring without
// its bake is: nothing stands in for it, so the morph and what reaches it are NaN, a box
// over it is NaN, and each query that needs it is refused naming it; the rest evaluates.
TEST(Morph, UnderDeferredBakesAMorphNotBakedYetIsNaNAndRefusedNamingIt) {
  MorphInAGroup f;
  auto b = f.unbaked();
  ASSERT_TRUE(b);
  auto e = deferred(*b);
  ASSERT_TRUE(e);
  const std::string morph_msg =
      "Morph (node " + std::to_string(f.m) +
      ") draws a Morph (its Path2D source) that is not baked yet: morphs are baked after this stage";
  for (const std::int64_t frame : {0, 15, 30}) {
    SCOPED_TRACE(frame);
    const EvaluatedScene sc = e->evaluate(frame * f.s.frame);
    // The morph's geometry is NaN, not the empty path: a reader of its points sees NaN.
    const EvaluatedPath& path = geometry(sc, f.m);
    EXPECT_TRUE(all_nan(path.points));
    EXPECT_TRUE(nan_bounds(sc.nodes[f.m].bounds));
    for (const std::uint32_t n : {f.m, f.reader, f.boxer}) EXPECT_TRUE(masked(sc, n)) << n;
    // A box read over the group holding it is NaN.
    EXPECT_TRUE(sc.has_read[f.group_read]);
    EXPECT_TRUE(nan(sc.reads[f.group_read]));
    // Its endpoints and a node that reads nothing are evaluated.
    for (const std::uint32_t n : {f.a, f.z, f.free}) {
      EXPECT_FALSE(nan(sc.nodes[n].world[12])) << n;
      EXPECT_FALSE(nan(sc.nodes[n].bounds.min[0])) << n;
    }
  }
  {
    const std::uint32_t asked[] = {f.m};
    ir::Diagnostics d;
    EXPECT_FALSE(e->bakes_available(asked, d));
    EXPECT_EQ(messages(d), "BAKE_INPUT_UNAVAILABLE: " + morph_msg + "\n");
    ASSERT_EQ(d.items().size(), 1u);
    EXPECT_EQ(d.items()[0].node_id, b->container->package()->composition()->nodes()->Get(f.m)->id());
    EXPECT_EQ(d.items()[0].line, 57u);  // where the morph was declared
  }
  {
    const std::uint32_t asked[] = {f.reader};
    ir::Diagnostics d;
    EXPECT_FALSE(e->bakes_available(asked, d));
    const std::string reader = "Path (node " + std::to_string(f.reader) + ")";
    EXPECT_EQ(messages(d), "BAKE_INPUT_UNAVAILABLE: " + reader + " reaches a value not baked yet, through " + reader +
                               " -> Morph (node " + std::to_string(f.m) + "): " + morph_msg + "\n");
  }
  for (const std::uint32_t n : {f.g, f.boxer, f.chaser}) {  // the group: its box covers its subtree
    const std::uint32_t asked[] = {n};
    ir::Diagnostics d;
    EXPECT_FALSE(e->bakes_available(asked, d)) << n;
    EXPECT_NE(messages(d).find(morph_msg), std::string::npos) << messages(d);
  }
  {
    const std::uint32_t asked[] = {f.a, f.z, f.free};
    ir::Diagnostics d;
    EXPECT_TRUE(e->bakes_available(asked, d));
    EXPECT_TRUE(d.items().empty()) << messages(d);
  }
  // A once-per-clip value that reads the morph is refused naming it; the free tween's is given.
  const auto* tracks = b->container->package()->composition()->tracks();
  ASSERT_EQ(tracks->Get(1)->node(), f.chaser);
  ASSERT_EQ(tracks->Get(2)->node(), f.free);
  {
    ir::Diagnostics d;
    EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 1, 0}, d));
    EXPECT_NE(messages(d).find(morph_msg), std::string::npos) << messages(d);
    ir::Diagnostics clean;
    const auto given = e->clip_memo({Memo::Kind::End, 2, 0}, clean);
    ASSERT_TRUE(given) << messages(clean);
    EXPECT_EQ(given->values, (std::vector<double>{1, 0, 0}));
    EXPECT_TRUE(clean.items().empty()) << messages(clean);
  }
  // A frame that draws it is refused, and evaluate_in reports it on its own node.
  ir::Diagnostics shot;
  EXPECT_FALSE(e->snapshot(15, 1, shot));
  EXPECT_NE(messages(shot).find(morph_msg), std::string::npos) << messages(shot);
  ir::Diagnostics in;
  (void)e->evaluate_in(15 * f.s.frame, InstantState::StepsApplied, in);
  EXPECT_EQ(messages(in), "BAKE_INPUT_UNAVAILABLE: " + morph_msg + "\n");
}

// The mask is per node: a node under a view whose place follows a morph not baked yet is
// NaN, its own placement included, so a read of it in the view's coordinates, which
// takes that placement, is NaN too, and the reader is masked and refused like any other.
TEST(Morph, UnderDeferredBakesAReadInAFrameOfANodeUnderAMaskedViewIsMasked) {
  MorphInAGroup f;
  const auto view = f.s.group();
  f.s.base(view, P::Translation, expr({read(f.s, f.m, C::PointsBox, 3).id, f.s.b.constant(0).id, f.s.b.constant(0).id}));
  const auto sq = f.s.path(view, data_of(kSquare));
  f.s.base(sq, P::Translation, constant({0.5, 0, 0}));
  const auto in_view = f.s.path(0, data_of(kTriangle));
  f.s.base(in_view, P::Translation, expr({read(f.s, sq, C::World, 12).id, f.s.b.constant(0).id, f.s.b.constant(0).id}));
  f.s.pkg->composition->reads.back()->frame = view;
  // Every component of sq's place in the view, and of its place in its own coordinates
  // (the identity, which no masked value enters), read by a node that reads nothing else.
  std::vector<std::uint32_t> placed, own;
  E sum = f.s.b.constant(1);
  for (std::uint32_t c = 0; c < 16; ++c)
    for (const std::uint32_t frame : {view, sq}) {
      sum = sum + read(f.s, sq, C::World, c) * 0.0;
      f.s.pkg->composition->reads.back()->frame = frame;
      (frame == view ? placed : own).push_back(std::uint32_t(f.s.pkg->composition->reads.size() - 1));
    }
  f.s.base(f.s.group(), P::Opacity, expr({sum.id}));
  auto b = f.unbaked();
  ASSERT_TRUE(b);
  auto e = deferred(*b);
  ASSERT_TRUE(e);
  const Mat4 identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (const std::int64_t frame : {0, 15, 30}) {
    const EvaluatedScene sc = e->evaluate(frame * f.s.frame);
    for (const std::uint32_t n : {view, sq, in_view}) EXPECT_TRUE(masked(sc, n)) << frame << " " << n;
    for (std::uint32_t c = 0; c < 16; ++c) {
      ASSERT_TRUE(sc.has_read[placed[c]] && sc.has_read[own[c]]) << c;
      EXPECT_TRUE(nan(sc.reads[placed[c]])) << frame << " " << c;
      EXPECT_EQ(sc.reads[own[c]], identity[c]) << frame << " " << c;
    }
  }
  const std::uint32_t asked[] = {in_view};
  ir::Diagnostics d;
  EXPECT_FALSE(e->bakes_available(asked, d));
  EXPECT_NE(messages(d).find("Morph (node " + std::to_string(f.m) + ") draws a Morph"), std::string::npos)
      << messages(d);
}

// Without the option, the build's own evaluator before a morph's level is as it was: the morph
// draws the empty path, says nothing, and every query is answered.
TEST(Morph, WithoutDeferredBakesAMorphNotBakedYetStillDrawsNothing) {
  MorphInAGroup f;
  auto b = f.unbaked();
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  auto e = SceneEvaluator::create(*b->container, d);
  ASSERT_TRUE(e) << messages(d);
  const EvaluatedScene sc = e->evaluate(15 * f.s.frame);
  EXPECT_TRUE(geometry(sc, f.m).verbs.empty());
  EXPECT_TRUE(geometry(sc, f.m).points.empty());
  EXPECT_TRUE(sc.nodes[f.m].bounds.empty());
  EXPECT_FALSE(nan(sc.nodes[f.m].world[12]));
  const std::uint32_t asked[] = {f.m, f.g, f.reader};
  EXPECT_TRUE(e->bakes_available(asked, d));
  EXPECT_TRUE(e->clip_memo({Memo::Kind::End, 1, 0}, d));
  EXPECT_FALSE(snapshot_of(*e, 15).empty());
  (void)e->evaluate_in(15 * f.s.frame, InstantState::StepsApplied, d);
  EXPECT_TRUE(d.items().empty()) << messages(d);
}

// With its bake, the option changes nothing: the same values and the same frame bytes.
TEST(Morph, UnderDeferredBakesABakedMorphEvaluatesAsWithout) {
  MorphInAGroup f;
  auto b = build(f.s);
  ASSERT_TRUE(b);
  auto plain = evaluator(*b);
  auto e = deferred(*b);
  ASSERT_TRUE(plain && e);
  const EvaluatedScene want = plain->evaluate(15 * f.s.frame), got = e->evaluate(15 * f.s.frame);
  EXPECT_FALSE(geometry(got, f.m).points.empty());
  EXPECT_EQ(geometry(got, f.m).points, geometry(want, f.m).points);
  EXPECT_EQ(got.nodes[f.reader].world, want.nodes[f.reader].world);
  EXPECT_EQ(got.reads[f.group_read], want.reads[f.group_read]);
  ir::Diagnostics d;
  const std::uint32_t asked[] = {f.m, f.g, f.reader, f.boxer, f.chaser};
  EXPECT_TRUE(e->bakes_available(asked, d));
  EXPECT_TRUE(e->clip_memo({Memo::Kind::End, 1, 0}, d));
  EXPECT_EQ(snapshot_of(*e, 15), snapshot_of(*plain, 15));
  EXPECT_TRUE(d.items().empty()) << messages(d);
}

// ------------------------------------------------------------------ paint on a held morph (C3 AD15)

/// Runs `body` with the self-check (ir/self_check.h) off and on, as PALLADION_SELF_CHECK 0
/// and 1 would set it, and restores it.
void each_self_check(const std::function<void()>& body) {
  const bool was = ir::self_check();
  for (const bool on : {false, true}) {
    SCOPED_TRACE(on ? "PALLADION_SELF_CHECK=1" : "PALLADION_SELF_CHECK=0");
    ir::set_self_check(on);
    body();
  }
  ir::set_self_check(was);
}

/// The five paint values of node `n` in a scene, in MorphData's order.
std::vector<double> paint_of(const EvaluatedScene& scene, std::uint32_t n) {
  const EvaluatedNode& x = scene.nodes[n];
  return {x[P::FillColor][0],   x[P::FillColor][1],   x[P::FillColor][2],   x[P::FillOpacity][0], x[P::StrokeColor][0],
          x[P::StrokeColor][1], x[P::StrokeColor][2], x[P::StrokeOpacity][0], x[P::StrokeWidth][0]};
}

/// A square that morphs into a ring over frames 2 to 12, its progress ending at `end`; then
/// `gap` frames, then `paint`, frames 12 + gap to 22 + gap, where the tests write on the morph.
struct Held {
  Package s;
  std::uint32_t a = 0, z = 0, m = 0, iv = 0, gap = 0, paint = 0;
  std::int64_t paint_start = 0;
  explicit Held(double end = 1, std::int64_t gap_frames = 2) {
    iv = s.frames(10);
    gap = s.frames(gap_frames);
    paint = s.frames(10);
    s.t().root = s.seq({s.frames(2), iv, gap, paint, s.frames(4)});
    paint_start = 12 + gap_frames;
    a = s.path(0, data_of(kSquare));
    z = s.path(0, data_of(kRing));
    style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
    style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
    m = morph(s, 0, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({end}));
  }
  /// The morph's paint at progress `p`: the bake's endpoints' styles interpolated.
  static std::vector<double> at(double p) {
    return lerp({1, 0, 0, 1, 0, 0, 1, 1, 0.04}, {0, 1, 0, 0.5, 1, 1, 0, 0.5, 0.12}, p);
  }
};

void expect_near(const std::vector<double>& got, const std::vector<double>& want, double tol = 1e-12) {
  ASSERT_EQ(got.size(), want.size());
  for (std::size_t k = 0; k < got.size(); ++k) EXPECT_NEAR(got[k], want[k], tol) << "value " << k;
}

// A morph with no paint track of its own draws as before schema version 21: the snapshots of a
// morph and of a chain, at one and at eight shutter steps, are those the engine gave at the
// endpoint head (ed4f484f), pinned here. Their frame keys are this branch's (C3 V1's view group,
// whose Draw2D.scene_map member moves the key of every frame with a Draw2D): ed4f484f's keys no
// longer reproduce.
TEST(MorphPaint, AMorphWithNoPaintTrackDrawsAsBefore) {
  struct Pin {
    const char* what;
    std::int64_t frame;
    std::uint32_t steps;
    const char* snapshot;
    const char* key;
  };
  const Pin pins[] = {
      {"ring", 0, 1, "0568f20c94fd86a230f5c8114ff5fa45b87375c18ac6c1b99d30028e035d37b9", "fc748f2c66ca61047ac5506e26ec80aa48652c298f45170a167de737c0579fff"},
      {"ring", 0, 8, "0568f20c94fd86a230f5c8114ff5fa45b87375c18ac6c1b99d30028e035d37b9", "fc748f2c66ca61047ac5506e26ec80aa48652c298f45170a167de737c0579fff"},
      {"ring", 5, 1, "0568f20c94fd86a230f5c8114ff5fa45b87375c18ac6c1b99d30028e035d37b9", "fc748f2c66ca61047ac5506e26ec80aa48652c298f45170a167de737c0579fff"},
      {"ring", 5, 8, "f66eef669d4894103501e28a458f268738648236e8ff802e6dfeeae92842cc72", "df900b2de03a1358f4ffd8f57630b4fe2107cfb2590a3f22a4acc2b75ae74301"},
      {"ring", 15, 1, "cbfca46adfa2e6a90ca07f5b1ae2e9ff468d515e262f54c62b9c1d9b7a784dfa", "bbf6844178b0ee0ccc2b37a06daf432136af1dc0b83f32050426cb0a50793e41"},
      {"ring", 15, 8, "d98ab98b2d952ca4b7cc8772fe9761e26b350eff6d9c3ffda6c7effabd45c5ea", "d81ec44e061b2d72ed13827f8d068f9cf4b8f195f401d0f44aa9b2ca0f67f7da"},
      {"ring", 25, 1, "e134ed97d58c7e1c8538ac15c16231ec046adec3dcc4f9250b21984b6dca1bb2", "99438c23efd11ecc92e04c4632090e6d8355d9b6683714db16dc0ac69ba046ac"},
      {"ring", 25, 8, "e134ed97d58c7e1c8538ac15c16231ec046adec3dcc4f9250b21984b6dca1bb2", "99438c23efd11ecc92e04c4632090e6d8355d9b6683714db16dc0ac69ba046ac"},
      {"ring", 28, 1, "e134ed97d58c7e1c8538ac15c16231ec046adec3dcc4f9250b21984b6dca1bb2", "99438c23efd11ecc92e04c4632090e6d8355d9b6683714db16dc0ac69ba046ac"},
      {"ring", 28, 8, "e134ed97d58c7e1c8538ac15c16231ec046adec3dcc4f9250b21984b6dca1bb2", "99438c23efd11ecc92e04c4632090e6d8355d9b6683714db16dc0ac69ba046ac"},
      {"chain", 0, 1, "c06b2b420d22b7ddf49af2ba7186d79c51c2c2769214de1ddd96cf541f597abe", "621e3d1ff0572fcab386acf24ac2f726b5bf23545288b4c10b37c46c93305e33"},
      {"chain", 0, 8, "c06b2b420d22b7ddf49af2ba7186d79c51c2c2769214de1ddd96cf541f597abe", "621e3d1ff0572fcab386acf24ac2f726b5bf23545288b4c10b37c46c93305e33"},
      {"chain", 5, 1, "faf71ee9e57e9201b938cdcdc30eacc5c08335dc089e470486c8453da60af530", "a922c8040e486c15005b7ecef79e453a4bf1cb6fc65ee694d45047828efe9261"},
      {"chain", 5, 8, "cdc7c0ee1ca5cc053476071911e5288182723caba85ff5cf2ff9c028788745bc", "bd623e51aaaff26468922997b885785d74eb8a6fba322932d31e69a9f8db91d5"},
      {"chain", 15, 1, "1f7d40d399d134002192290a1e9bc52f1d9bd23518bfab960efa7276a1be572e", "997e0daa9dd842352a5758ffc2a90b39b50dfc37ff3916a11e6031dbf815407d"},
      {"chain", 15, 8, "8bcb6d9da1cb15b23fab511e2e8f62424db57bdf97b81ac64bb440dff6aea8d6", "7fb66931806d62be23dafbecbcec85a46a306e693dfd725dc4b92f247c05788a"},
      {"chain", 25, 1, "0761f5e562a77e3eafda98b74eb9594e50d300367a76e02ffb5ab8a32f62c625", "dbae82ece4db109a22236534a90a0c6e350862be2d7043fc8a08b72ef6a5b31b"},
      {"chain", 25, 8, "0761f5e562a77e3eafda98b74eb9594e50d300367a76e02ffb5ab8a32f62c625", "dbae82ece4db109a22236534a90a0c6e350862be2d7043fc8a08b72ef6a5b31b"},
      {"chain", 28, 1, "0761f5e562a77e3eafda98b74eb9594e50d300367a76e02ffb5ab8a32f62c625", "dbae82ece4db109a22236534a90a0c6e350862be2d7043fc8a08b72ef6a5b31b"},
      {"chain", 28, 8, "0761f5e562a77e3eafda98b74eb9594e50d300367a76e02ffb5ab8a32f62c625", "dbae82ece4db109a22236534a90a0c6e350862be2d7043fc8a08b72ef6a5b31b"},
  };
  each_self_check([&] {
    SquareToRing ring;
    Chain chain(true, 0.5);
    auto r = build(ring.s), c = build(chain.s);
    ASSERT_TRUE(r && c);
    auto er = evaluator(*r), ec = evaluator(*c);
    ASSERT_TRUE(er && ec);
    std::string got;
    int unpinned = 0;
    for (const char* what : {"ring", "chain"})
      for (const std::int64_t frame : {0, 5, 15, 25, 28})
        for (const std::uint32_t steps : {1u, 8u}) {
          const SceneEvaluator& e = std::string(what) == "ring" ? *er : *ec;
          const auto bytes = snapshot_of(e, frame, steps);
          const std::string snap = ir::blake3(bytes).hex(), key = key_of(e, frame, steps).hex();
          got += "      {\"" + std::string(what) + "\", " + std::to_string(frame) + ", " + std::to_string(steps) +
                 ", \"" + snap + "\", \"" + key + "\"},\n";
          const Pin* pin = nullptr;
          for (const Pin& p : pins)
            if (std::string(p.what) == what && p.frame == frame && p.steps == steps) pin = &p;
          if (!pin) {
            ++unpinned;
            continue;
          }
          EXPECT_EQ(snap, pin->snapshot) << what << " frame " << frame << " steps " << steps;
          EXPECT_EQ(key, pin->key) << what << " frame " << frame << " steps " << steps;
        }
    EXPECT_EQ(unpinned, 0) << "the values here:\n" << got;
  });
}

// Paint written on a held morph from its end on applies over the paint it holds: a clip that
// starts from the current value with nothing before it starts from the morph's style at the
// progress in force there (its last, 1 or between), and holds its end after; before it the
// morph's style stands. A fade of the fill and stroke opacity to 0 is the terminal opacities
// interpolated toward 0 by the clip's rate, as Manim's set_opacity from the held paint.
TEST(MorphPaint, AClipFromTheCurrentValueStartsFromTheHeldPaint) {
  each_self_check([] {
    for (const double end : {1.0, 0.5}) {
      SCOPED_TRACE("progress ending at " + std::to_string(end));
      Held f(end);
      f.s.tween(f.m, P::FillColor, f.paint, from_current(), constant({0, 0, 1}));
      f.s.tween(f.m, P::FillOpacity, f.paint, from_current(), constant({0}));
      f.s.tween(f.m, P::StrokeOpacity, f.paint, from_current(), constant({0}));
      auto built = build(f.s);
      ASSERT_TRUE(built);
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      const std::vector<double> held = Held::at(end);
      // Inside the morph and after it, before the paint: the morph's style.
      expect_near(paint_of(e->evaluate(7 * f.s.frame), f.m), Held::at(end * 0.5));
      expect_near(paint_of(e->evaluate(13 * f.s.frame), f.m), held);
      // The clip's first value is the held paint; half way, half way from it.
      expect_near(paint_of(e->evaluate(f.paint_start * f.s.frame), f.m), held);
      const std::vector<double> half = paint_of(e->evaluate((f.paint_start + 5) * f.s.frame), f.m);
      expect_near(half, {held[0] / 2, held[1] / 2, 0.5 + held[2] / 2, held[3] / 2, held[4], held[5], held[6],
                         held[7] / 2, held[8]});
      // Held after it.
      expect_near(paint_of(e->evaluate((f.paint_start + 12) * f.s.frame), f.m),
                  {0, 0, 1, 0, held[4], held[5], held[6], 0, held[8]});
      // The frame draws it: the fill half way to blue at half the held opacity.
      const auto bytes = snapshot_of(*e, f.paint_start + 5);
      int fills = 0;
      for (const S::Draw2D* draw : *root(bytes).overlay()->steps()->Get(0)->draws())
        if (draw->geometry_as_InlinePath() && !draw->stroke()) {
          ++fills;
          EXPECT_FLOAT_EQ(draw->paint_as_SolidPaint()->color()->z(), float(0.5 + held[2] / 2));
          EXPECT_FLOAT_EQ(draw->paint_as_SolidPaint()->color()->w(), float(held[3] / 2));
        }
      EXPECT_EQ(fills, 1);
    }
  });
}

// The progress in force at the clip's start, not the morph's last: a later clip moves the
// progress back to 0.25 before the paint starts, and the paint starts from the style there.
TEST(MorphPaint, TheStartIsTheStyleAtTheProgressInForceThen) {
  each_self_check([] {
    Held f(1, 4);
    f.s.tween(f.m, P::MorphProgress, f.gap, from_current(), constant({0.25}));
    f.s.tween(f.m, P::StrokeWidth, f.paint, from_current(), constant({1}));
    f.s.tween(f.m, P::FillColor, f.paint, from_current(), constant({1, 1, 1}));
    auto built = build(f.s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    expect_near(paint_of(e->evaluate(12 * f.s.frame), f.m), Held::at(1));
    expect_near(paint_of(e->evaluate(14 * f.s.frame), f.m), Held::at(0.625));  // the progress half way back
    const std::vector<double> start = Held::at(0.25);
    expect_near(paint_of(e->evaluate(16 * f.s.frame), f.m), start);
    const std::vector<double> half = paint_of(e->evaluate(21 * f.s.frame), f.m);
    EXPECT_NEAR(half[8], (start[8] + 1) / 2, 1e-12);
    EXPECT_NEAR(half[0], (start[0] + 1) / 2, 1e-12);
    EXPECT_NEAR(half[1], (start[1] + 1) / 2, 1e-12);
    // The clip's start as the evaluator computes it once, from the state at its start.
    ir::Diagnostics d;
    const S::ScenePackage& pkg = *built->container->package();
    std::uint32_t track = 0;
    for (; track < pkg.composition()->tracks()->size(); ++track)
      if (pkg.composition()->tracks()->Get(track)->node() == f.m &&
          pkg.composition()->tracks()->Get(track)->property() == P::StrokeWidth)
        break;
    const auto memo = e->clip_memo({Memo::Kind::Start, track, 0}, d);
    ASSERT_TRUE(memo) << messages(d);
    EXPECT_NEAR(memo->values[0], start[8], 1e-12);
  });
}

// An additive clip adds to the morph's style; a released clip gives it back at its end.
TEST(MorphPaint, AnAdditiveClipAddsToTheStyleAndAReleasedOneGivesItBack) {
  each_self_check([] {
    Held f;
    f.s.tween(f.m, P::StrokeWidth, f.paint, constant({0}), constant({0.1}), S::ClipMode::Additive);
    const auto c = f.s.tween(f.m, P::FillOpacity, f.paint, from_current(), constant({0}));
    f.s.track(f.m, P::FillOpacity).clips[c]->release = true;
    auto built = build(f.s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const std::vector<double> held = Held::at(1);
    EXPECT_NEAR(paint_of(e->evaluate(13 * f.s.frame), f.m)[8], held[8], 1e-12);
    EXPECT_NEAR(paint_of(e->evaluate(19 * f.s.frame), f.m)[8], held[8] + 0.05, 1e-12);
    EXPECT_NEAR(paint_of(e->evaluate(19 * f.s.frame), f.m)[3], held[3] / 2, 1e-12);
    EXPECT_NEAR(paint_of(e->evaluate(26 * f.s.frame), f.m)[8], held[8] + 0.1, 1e-12);
    EXPECT_NEAR(paint_of(e->evaluate(26 * f.s.frame), f.m)[3], held[3], 1e-12);  // released: the style again
  });
}

// At eight shutter steps, the frames before the paint starts and the frame it starts in draw,
// step by step, what the evaluator gives at each step's time.
TEST(MorphPaint, ShutterStepsAroundThePaintsStartDrawEachStepsValue) {
  each_self_check([] {
    Held f;
    f.s.tween(f.m, P::FillColor, f.paint, from_current(), constant({0, 0, 1}));
    f.s.tween(f.m, P::MorphProgress, f.paint, from_current(), constant({0.5}));  // moves under the paint
    auto built = build(f.s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (const std::int64_t frame : {f.paint_start - 1, f.paint_start, f.paint_start + 1}) {
      SCOPED_TRACE(frame);
      const auto bytes = snapshot_of(*e, frame, 8);
      const std::vector<std::int64_t> times = e->step_times(frame, 8);
      const std::uint32_t n = root(bytes).overlay()->steps()->size();  // 1 where every step is the first
      ASSERT_TRUE(n == 1 || n == 8) << n;
      for (std::uint32_t k = 0; k < 8; ++k) {
        const std::vector<double> want = paint_of(e->evaluate(times[k]), f.m);
        int fills = 0;
        for (const S::Draw2D* draw : *root(bytes).overlay()->steps()->Get(std::min(k, n - 1))->draws())
          if (draw->geometry_as_InlinePath() && !draw->stroke()) {
            ++fills;
            const S::Vec4f& c = *draw->paint_as_SolidPaint()->color();
            EXPECT_FLOAT_EQ(c.x(), float(want[0])) << "step " << k;
            EXPECT_FLOAT_EQ(c.y(), float(want[1])) << "step " << k;
            EXPECT_FLOAT_EQ(c.z(), float(want[2])) << "step " << k;
          }
        EXPECT_EQ(fills, 1) << "step " << k;
      }
    }
  });
}

// Another node's reads of the morph's paint after its end see what the morph draws: a live
// read at each frame, and a capture at a clip's start equal to the value a frame gives there.
TEST(MorphPaint, ReadsOfAHeldMorphsPaintSeeWhatItDraws) {
  each_self_check([] {
    Package s;
    const auto iv = s.frames(10), paint = s.frames(10), later = s.frames(5);
    s.t().root = s.seq({s.frames(2), iv, s.frames(2), s.par({paint, s.seq({s.frames(5), later})}), s.frames(4)});
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing));
    style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
    style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
    const auto m = morph(s, 0, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    s.tween(m, P::FillOpacity, paint, from_current(), constant({0}));
    const auto live = tracker(s), cap = tracker(s);
    s.base(live, P::Value, expr({read(s, m, C::Property, 0, P::FillOpacity).id, s.b.constant(0).id}));
    progress(s, cap, P::Value, later, {captured(s, m, C::Property, 0, P::FillOpacity), s.b.constant(0)});
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (const std::int64_t frame : {13, 14, 19, 22, 25}) {
      const EvaluatedScene scene = e->evaluate(frame * s.frame);
      EXPECT_EQ(scene.nodes[live][P::Value][0], scene.nodes[m][P::FillOpacity][0]) << frame;
    }
    const double at_capture = e->evaluate(19 * s.frame).nodes[m][P::FillOpacity][0];
    EXPECT_NEAR(at_capture, Held::at(1)[3] / 2, 1e-12);
    EXPECT_EQ(e->evaluate(21 * s.frame).nodes[cap][P::Value][0], at_capture);
  });
}

// What is refused and what is not: a paint clip that starts inside the morph or before it
// (MORPH_PAINT_DURING, at build and by the daemon's check of a built package); one that starts
// at its end is accepted; a Spring on its paint starts from the bake (BAKE_INPUT_UNAVAILABLE).
// Node opacity is not paint: a fade of it over the morph's end, or after it, is accepted, and
// inside it the node's opacity is the clip's while the paint stays the bake's.
TEST(MorphPaint, PaintBeforeTheEndIsRefusedAndNodeOpacityIsNot) {
  for (const char* when : {"inside", "before", "over the end"}) {
    SCOPED_TRACE(when);
    Package s;
    const auto lead = s.frames(2), iv = s.frames(10), tail = s.frames(10);
    const std::string w = when;
    const auto over = s.frames(4);
    if (w == "over the end")
      s.t().root = s.seq({lead, s.par({iv, s.seq({s.frames(8), over})}), tail});
    else
      s.t().root = s.seq({lead, iv, tail});
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing));
    const auto m = morph(s, 0, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    s.tween(m, P::StrokeColor, w == "inside" ? iv : w == "before" ? lead : over, constant({0, 0, 0}),
            constant({1, 1, 1}));
    const ir::Diagnostics d = refused(s);
    EXPECT_TRUE(d.contains("MORPH_PAINT_DURING")) << messages(d);
    EXPECT_NE(messages(d).find("node " + std::to_string(m) + "): its stroke_color clip 0 starts at frame"),
              std::string::npos)
        << messages(d);
  }
  each_self_check([] {
    // At the end: accepted. A Spring there: refused before any bake.
    Held f(1, 0);
    f.s.tween(f.m, P::StrokeColor, f.paint, from_current(), constant({1, 1, 1}));
    EXPECT_TRUE(build(f.s));
    Held g(1, 0);
    g.s.spring(g.m, P::FillOpacity, g.paint, constant({0}), 100, 20);
    const ir::Diagnostics d = refused(g.s);
    EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE")) << messages(d);
    EXPECT_NE(messages(d).find("starts from that Morph's style"), std::string::npos) << messages(d);
  });
  // The daemon's check on a built package: the paint clip moved to start inside the morph.
  {
    Held f(1, 0);
    f.s.tween(f.m, P::StrokeColor, f.paint, from_current(), constant({1, 1, 1}));
    auto built = build(f.s);
    ASSERT_TRUE(built);
    std::unique_ptr<S::ScenePackageT> t(built->container->package()->UnPack());
    t->baked->solved[f.paint] = S::SolvedInterval(t->baked->solved[f.paint].start() - 1, t->baked->solved[f.paint].end());
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::ScenePackage::Pack(fbb, t.get()));
    ir::Diagnostics d;
    EXPECT_FALSE(check_morphs(*flatbuffers::GetRoot<S::ScenePackage>(fbb.GetBufferPointer()), d));
    EXPECT_TRUE(d.contains("MORPH_PAINT_DURING")) << messages(d);
  }
  // Node opacity over the morph's end and after it.
  each_self_check([] {
    Package s;
    const auto iv = s.frames(10), over = s.frames(6), after = s.frames(6);
    s.t().root = s.seq({s.frames(2), s.par({iv, s.seq({s.frames(6), over})}), after, s.frames(2)});
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing));
    style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
    style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
    const auto m = morph(s, 0, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
    s.tween(m, P::Opacity, over, constant({1}), constant({0.5}));
    s.tween(m, P::Opacity, after, from_current(), constant({0}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene inside = e->evaluate(10 * s.frame), later = e->evaluate(17 * s.frame);
    EXPECT_NEAR(inside.nodes[m][P::Opacity][0], 1 - 0.5 * 2 / 6, 1e-12);
    expect_near(paint_of(inside, m), Held::at(0.8));
    EXPECT_NEAR(later.nodes[m][P::Opacity][0], 0.5 * (1 - 3.0 / 6), 1e-12);
    expect_near(paint_of(later, m), Held::at(1));
  });
}

// A held morph's paint, as an endpoint of the next morph, is what it draws: a colour set on it
// after its end is the second morph's source style; an Indicate-like clip that went to yellow
// and back (a ProgressClip from the current value ending where it started) leaves the held one.
TEST(MorphPaint, AChainAlignsThePaintTheHeldMorphShows) {
  each_self_check([] {
    for (const bool indicate : {false, true}) {
      SCOPED_TRACE(indicate ? "indicate" : "set colour");
      Package s;
      const auto first = s.frames(10), paint = s.frames(4), second = s.frames(10);
      s.t().root = s.seq({s.frames(2), first, paint, second, s.frames(2)});
      const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing)),
                 tri = s.path(0, data_of(moved(kTriangle, 1, 1, 0.5, 0)));
      style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
      style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
      style(s, tri, {0, 0, 1}, 0.25, {1, 0, 1}, 0.75, 0.08);
      const auto one = morph(s, 0, a, z, first);
      s.tween(one, P::MorphProgress, first, constant({0}), constant({1}));
      if (indicate) {
        // current + 4 p (1 - p) (yellow - current), per channel: yellow half way, current at the end.
        const E p = s.b.param(0);
        const E k = p * (1.0 - p) * 4.0;
        std::vector<E> value;
        const double yellow[3] = {1, 1, 0};
        for (std::uint32_t j = 0; j < 3; ++j) value.push_back(s.b.param(1 + j) + k * (yellow[j] - s.b.param(1 + j)));
        progress(s, one, P::FillColor, paint, value);
      } else {
        s.tween(one, P::FillColor, paint, from_current(), constant({0.25, 0.5, 0.75}));
      }
      const auto two = morph(s, 0, one, tri, second);
      s.tween(two, P::MorphProgress, second, constant({0}), constant({1}));
      auto built = build(s);
      ASSERT_TRUE(built);
      const auto bake = bake_of(*built, two);
      ASSERT_TRUE(bake);
      std::vector<double> want = Held::at(1);
      if (!indicate) want[0] = 0.25, want[1] = 0.5, want[2] = 0.75;
      expect_near(bake->source_style, want);
      if (indicate) {  // yellow half way through the Indicate
        auto e = evaluator(*built);
        ASSERT_TRUE(e);
        const std::vector<double> mid = paint_of(e->evaluate(14 * s.frame), one);
        expect_near({mid[0], mid[1], mid[2]}, {1, 1, 0});
      }
    }
  });
}

// A paint clip that starts from a held morph's style depends on what its progress depends on at
// the clip's start, though the clip reads nothing: here A's progress follows B's stroke width
// through a released clip, a paint clip holds A's colour from inside it, and B, a morph from A,
// samples A after the progress clip is over. B's stroke width is B's bake, so B would be baked
// from itself: a cycle, refused naming both, nothing baked.
TEST(MorphPaint, APaintClipsStartDependsOnTheProgressThen) {
  Package s;
  const auto first = s.frames(10), drive = s.frames(6), paint = s.frames(2), second = s.frames(10);
  s.t().root = s.seq({s.frames(2), first, s.par({drive, s.seq({s.frames(2), paint})}), s.frames(2), second,
                      s.frames(2)});
  const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing)),
             tri = s.path(0, data_of(moved(kTriangle, 1, 1, 0.5, 0)));
  style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
  style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
  const auto one = morph(s, 0, a, z, first);
  s.tween(one, P::MorphProgress, first, constant({0}), constant({1}));
  const auto two = morph(s, 0, one, tri, second);
  s.tween(two, P::MorphProgress, second, constant({0}), constant({1}));
  // A's progress: B's stroke width, while `drive` runs; released at its end.
  progress(s, one, P::MorphProgress, drive, {read(s, two, C::Property, 0, P::StrokeWidth)});
  s.track(one, P::MorphProgress).clips.back()->release = true;
  // A's colour held from inside `drive`: its current value, at every progress of the clip.
  progress(s, one, P::FillColor, paint, {s.b.param(1), s.b.param(2), s.b.param(3)});
  const ir::Diagnostics d = refused(s);
  EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
  EXPECT_NE(messages(d).find("node " + std::to_string(one) + ")"), std::string::npos) << messages(d);
  EXPECT_NE(messages(d).find("node " + std::to_string(two) + ")"), std::string::npos) << messages(d);
}

// A runtime input in a held morph's progress reaches the paint a clip starting from its style
// holds, and a later morph that samples it is refused, though the progress clip is released by
// then: the paint clip starts while the slider drives the progress and holds the colour it
// captured there (a ProgressClip that returns its start), and the second morph samples the node
// after the drive is released. A morph driven by a slider, with such a paint clip, that no
// morph names, builds.
TEST(MorphPaint, ARuntimeInputInTheProgressAPaintClipStartsFromIsRefusedWhereBaked) {
  for (const bool named : {true, false}) {
    SCOPED_TRACE(named ? "named by a later morph" : "standalone");
    Package s;
    const auto first = s.frames(10), drive = s.frames(6), paint = s.frames(2), second = s.frames(10);
    s.t().root = s.seq({s.frames(2), first, s.par({drive, s.seq({s.frames(2), paint})}), s.frames(2), second,
                        s.frames(2)});
    const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing)),
               tri = s.path(0, data_of(moved(kTriangle, 1, 1, 0.5, 0)));
    style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 1, 0.04);
    style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.5, 0.12);
    const auto one = morph(s, 0, a, z, first);
    s.tween(one, P::MorphProgress, first, constant({0}), constant({1}));
    s.tween(one, P::MorphProgress, drive, from_current(), expr({s.slider("k").id}));
    s.track(one, P::MorphProgress).clips.back()->release = true;
    progress(s, one, P::FillColor, paint, {s.b.param(1), s.b.param(2), s.b.param(3)});
    if (named) {
      const auto two = morph(s, 0, one, tri, second);
      s.tween(two, P::MorphProgress, second, constant({0}), constant({1}));
      const ir::Diagnostics d = refused(s);
      EXPECT_TRUE(d.contains("RUNTIME_INPUT_IN_BAKED_SINK")) << messages(d);
    } else {
      EXPECT_TRUE(build(s));
    }
  }
}

// The daemon's check of a built package refuses a Spring on a morph's paint as the build does:
// here one baked on another path's fill opacity, moved onto the held morph's after its end.
TEST(MorphPaint, ABuiltPackagesSpringOnAMorphsPaintIsRefused) {
  Held f(1, 0);
  const auto other = f.s.path(0, data_of(kTriangle));
  f.s.base(other, P::FillOpacity, constant({1}));
  f.s.spring(other, P::FillOpacity, f.paint, constant({0}), 100, 20);
  auto built = build(f.s);
  ASSERT_TRUE(built);
  ASSERT_TRUE(built->container->package()->baked()->tracks() &&
              built->container->package()->baked()->tracks()->size() == 1);
  std::unique_ptr<S::ScenePackageT> t(built->container->package()->UnPack());
  for (auto& tr : t->composition->tracks)
    if (tr->node == other && tr->property == P::FillOpacity) tr->node = f.m;
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::ScenePackage::Pack(fbb, t.get()));
  ir::Diagnostics d;
  EXPECT_FALSE(check_morphs(*flatbuffers::GetRoot<S::ScenePackage>(fbb.GetBufferPointer()), d));
  EXPECT_TRUE(d.contains("BAKE_INPUT_UNAVAILABLE")) << messages(d);
  EXPECT_NE(messages(d).find("starts from that Morph's style"), std::string::npos) << messages(d);
}

// What the morph bakes cost: N morphs between N pairs of shapes under one parent, each
// endpoint a node of its own. Prints the stage's time and the time to create an evaluator.
TEST(MorphCost, DISABLED_ManyMorphs) {
  struct Size {
    std::uint32_t morphs;
    bool live_read;  // one read elsewhere in the scene, of nothing a morph depends on
  };
  for (const Size size : {Size{100, false}, Size{1000, false}, Size{1000, true}, Size{10000, false}, Size{10000, true}}) {
    const std::uint32_t n = size.morphs;
    Package s;
    const auto iv = s.frames(20);
    s.t().root = s.seq({iv});
    const auto t = tracker(s);
    s.base(t, P::Value, expr({s.slider("k").id, s.b.constant(0).id}));  // a runtime input, so binding times are checked
    for (std::uint32_t k = 0; k < n; ++k) {
      const auto a = s.path(0, data_of(kSquare)), z = s.path(0, data_of(kRing));
      s.base(a, P::Translation, constant({double(k), 0, 0}));
      s.tween(morph(s, 0, a, z, iv), P::MorphProgress, iv, constant({0}), constant({1}));
    }
    if (size.live_read) follower(s, s.path(0, data_of(kTriangle)));
    const std::vector<std::uint8_t> wire = s.wire();
    ir::Diagnostics d;
    auto pb = ir::PackageBuild::from_wire(wire, d);
    using clock = std::chrono::steady_clock;
    auto ms = [](clock::duration x) { return std::chrono::duration<double, std::milli>(x).count(); };
    const auto t0 = clock::now();
    ASSERT_TRUE(pb && ir::validate_stage(*pb, d)) << messages(d);
    const auto t1 = clock::now();
    ASSERT_TRUE(ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d)) << messages(d);
    const auto t2 = clock::now();
    ASSERT_TRUE(plan_morphs(pb->view(), d)) << messages(d);
    const auto planned = clock::now();
    ASSERT_TRUE(ir::bake_stage(*pb, d)) << messages(d);  // no spring here: the morph bakes, their order included
    const auto t3 = clock::now();
    ASSERT_TRUE(ir::entity_stage(*pb, d));
    const auto built = pb->finish(d);
    ASSERT_TRUE(built);
    const auto container = ir::parse_container(built->file, ir::Verify::Full, d);
    ASSERT_TRUE(container);
    const auto t4 = clock::now();
    ASSERT_TRUE(SceneEvaluator::create(*container, d)) << messages(d);
    const auto t5 = clock::now();
    std::printf("%u morphs%s: validate %.1f ms, solve and resolve %.1f ms, the bake order %.1f ms, bake stage "
                "%.1f ms, evaluator creation %.1f ms\n",
                n, size.live_read ? " and a live read" : "", ms(t1 - t0), ms(t2 - t1), ms(planned - t2),
                ms(t3 - planned), ms(t5 - t4));
  }
}

}  // namespace
}  // namespace palladion::eval::test
