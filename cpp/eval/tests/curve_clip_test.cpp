// The clip of a plotted curve to a box about the view (C3 V7, M2; curve_clip.h): the
// function alone, and through the evaluator on built packages.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "palladion/eval/curve_clip.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

constexpr Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

std::shared_ptr<const EvaluatedPath> polyline(std::initializer_list<std::pair<V, std::array<double, 2>>> pts,
                                              bool complete = true) {
  auto p = std::make_shared<EvaluatedPath>();
  for (const auto& [verb, xy] : pts) {
    p->verbs.push_back(std::uint8_t(verb));
    p->points.insert(p->points.end(), {xy[0], xy[1]});
  }
  p->complete = complete;
  return p;
}

Bounds bounds_of(const EvaluatedPath& p) {
  Bounds b;
  for (std::size_t i = 0; i < p.points.size(); i += 2) {
    b.min = {std::min(b.min[0], p.points[i]), std::min(b.min[1], p.points[i + 1]), 0};
    b.max = {std::max(b.max[0], p.points[i]), std::max(b.max[1], p.points[i + 1]), 0};
  }
  return b;
}

std::vector<std::uint8_t> verbs(std::initializer_list<V> v) {
  std::vector<std::uint8_t> out;
  for (V x : v) out.push_back(std::uint8_t(x));
  return out;
}

TEST(CurveClip, TheBoxIsTwoHundredFiftySixFramesAboutTheCentre) {
  const auto half = curve_clip_half_extents({16, 9});
  EXPECT_EQ(half[0], 128 * 16.0);
  EXPECT_EQ(half[1], 128 * 9.0);
  // No frame size: the 8-unit-high frame the curve tolerance falls back to.
  const auto fallback = curve_clip_half_extents({0, 0});
  EXPECT_EQ(fallback[1], 128 * 8.0);
}

TEST(CurveClip, APathWhollyInsideIsReturnedItself) {
  const auto p = polyline({{V::MoveTo, {-5, -5}}, {V::LineTo, {5, 5}}, {V::LineTo, {9, -9}}});
  EXPECT_EQ(clip_curve(p, bounds_of(*p), kIdentity, {10, 10}).get(), p.get());
}

TEST(CurveClip, AnIncompletePathPassesUntouched) {
  // PLOT_UNRESOLVED stays so: the clip never makes such a path drawable.
  const auto p = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {0, 1e12}}}, false);
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {10, 10});
  EXPECT_EQ(out.get(), p.get());
  EXPECT_FALSE(out->complete);
}

TEST(CurveClip, ARunThatLeavesAndComesBackIsTwoRuns) {
  const auto p = polyline({{V::MoveTo, {-5, 0}}, {V::LineTo, {0, 1e9}}, {V::LineTo, {5, 0}}, {V::LineTo, {6, 1}}});
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {10, 10});
  EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo, V::LineTo}));
  // Out through y = 10 and back in through it: nothing joins across the box.
  EXPECT_EQ(out->points[0], -5);
  EXPECT_EQ(out->points[3], 10);
  EXPECT_EQ(out->points[5], 10);
  EXPECT_EQ(out->points[6], 5);
  EXPECT_EQ(out->points[9], 1);
  EXPECT_TRUE(out->complete);
}

TEST(CurveClip, TheBoxIsTakenThroughTheWorldTransform) {
  // Local units scaled by 4 and moved by (100, 0): the box |x'|, |y'| <= 10 is local
  // x in [-27.5, -22.5] and |y| <= 2.5. The cut points are formed in local units.
  Mat4 m = kIdentity;
  m[0] = m[5] = 4;
  m[12] = 100;
  const auto p = polyline({{V::MoveTo, {-25, 0}}, {V::LineTo, {-25, 100}}, {V::MoveTo, {0, 0}}, {V::LineTo, {1, 1}}});
  const auto out = clip_curve(p, bounds_of(*p), m, {10, 10});
  EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
  EXPECT_EQ(out->points, (std::vector<double>{-25, 0, -25, 2.5}));
}

TEST(CurveClip, PointsOutsideAndNotFiniteAreDropped) {
  const auto p = polyline({{V::MoveTo, {50, 50}}, {V::LineTo, {60, 50}}, {V::MoveTo, {1, 1}}});
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {10, 10});
  EXPECT_EQ(out->verbs, verbs({V::MoveTo}));  // the lone point inside stays
  Mat4 bad = kIdentity;
  bad[0] = std::numeric_limits<double>::quiet_NaN();
  const auto q = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {20, 0}}});
  EXPECT_TRUE(clip_curve(q, bounds_of(*q), bad, {10, 10})->verbs.empty());
}

// ------------------------------------------------------------------ through the evaluator

/// The largest |x| and |y| of a path's points through a world matrix's 2D affine.
std::array<double, 2> world_reach(const EvaluatedPath& p, const Mat4& m) {
  std::array<double, 2> r{0, 0};
  for (std::size_t i = 0; i < p.points.size(); i += 2) {
    const double x = p.points[i], y = p.points[i + 1];
    r[0] = std::max(r[0], std::abs(m[0] * x + m[4] * y + m[12]));
    r[1] = std::max(r[1], std::abs(m[1] * x + m[5] * y + m[13]));
  }
  return r;
}

TEST(CurveClip, APoleIsDrawnOnlyToTheBox) {
  // 1/x on the default axes' scale (x 12/14 and y 0.75 units a unit): unclipped, its
  // polyline reaches 1e8 units. Clipped, nothing lies beyond 2^7 frame heights; the
  // plot is complete and draws.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * (12.0 / 14.0), (1.0 / t) * 0.75, -7, 7);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const auto& path = *sc.nodes[plot].geometry.path;
  EXPECT_TRUE(path.complete);
  const auto reach = world_reach(path, sc.nodes[plot].world);
  EXPECT_EQ(reach[1], 128 * 8.0);
  EXPECT_LE(reach[0], 128 * 8.0 * 16 / 9);
  EXPECT_EQ(std::count(path.verbs.begin(), path.verbs.end(), std::uint8_t(V::MoveTo)), 2);
  EXPECT_EQ(sc.nodes[plot].bounds.max[1], 128 * 8.0);
  ir::Diagnostics d;
  EXPECT_TRUE(e->snapshot(0, 1, d)) << messages(d);
}

TEST(CurveClip, APlotInsideTheBoxKeepsItsHeldSampling) {
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, sin(t), -7, 7);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto first = e->evaluate(0).nodes[plot].geometry.path;
  EXPECT_EQ(e->evaluate(e->grid().frame_start(3)).nodes[plot].geometry.path.get(), first.get());
}

TEST(CurveClip, AnUnresolvedPlotStaysUnresolved) {
  // An oscillation the budget cannot resolve, a million units tall: refused whole, not
  // drawn in part, the clip notwithstanding.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, sin(t * std::ldexp(std::numbers::pi, 20)) * 1e6, 0, 1);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_FALSE(e->evaluate(0).nodes[plot].geometry.path->complete);
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(0, 1, d));
  EXPECT_NE(messages(d).find("PLOT_UNRESOLVED"), std::string::npos) << messages(d);
}

TEST(CurveClip, TheCutFollowsAParentTheTimelineMoves) {
  // A static traced curve and a SampledCurve under a group whose translation is tweened
  // by 500 units: each is cut differently at two times, so what classifies a node's
  // geometry as static must count the world matrix among the clip's inputs.
  Package s;
  const auto iv = s.frames(10, "move");
  s.t().root = s.seq({iv});
  const auto group = s.group();
  s.tween(group, P::Translation, iv, constant({0, 0, 0}), constant({0, 500, 0}));
  const E t = s.b.param(0);
  const auto traced = s.curve(group, t, t * t * t, -20, 20);
  std::vector<double> xy;
  for (int k = 0; k <= 40; ++k) xy.insert(xy.end(), {k - 20.0, (k - 20.0) * (k - 20.0) * (k - 20.0)});
  const auto sampled = s.sampled(group, 0, 1, 2, xy);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene at0 = e->evaluate(0), at10 = e->evaluate(e->grid().frame_start(10));
  for (std::uint32_t node : {traced, sampled}) {
    const auto& p0 = *at0.nodes[node].geometry.path;
    const auto& p1 = *at10.nodes[node].geometry.path;
    EXPECT_NE(p0.points, p1.points) << node;
    EXPECT_EQ(world_reach(p0, at0.nodes[node].world)[1], 1024) << node;
    EXPECT_EQ(world_reach(p1, at10.nodes[node].world)[1], 1024) << node;
  }
}

TEST(CurveClip, AWholeFrameShiftOfTheViewMovesTheCutWithIt) {
  // The same curve under a parent moved by whole box widths' worth of frames: the cut
  // stays a function of the matrix and the polyline, so two evaluators agree.
  auto cut = [] {
    Package s;
    const auto group = s.group();
    s.base(group, P::Translation, constant({0, -3000, 0}));
    const E t = s.b.param(0);
    const auto plot = s.curve(group, t, t * t * t, -20, 20);
    auto b = build(s);
    auto e = evaluator(*b);
    return *e->evaluate(0).nodes[plot].geometry.path;
  };
  const EvaluatedPath a = cut(), b = cut();
  EXPECT_EQ(a.verbs, b.verbs);
  EXPECT_EQ(a.points, b.points);
  ASSERT_FALSE(a.points.empty());
}

}  // namespace
}  // namespace palladion::eval::test
