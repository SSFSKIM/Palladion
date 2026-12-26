// The clip of a plotted curve to a box about the view (C3 V7, M2; curve_clip.h): the
// function alone, and through the evaluator on built packages.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <cstdio>
#include <cstring>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "k5d_clip_fixtures.h"
#include "palladion/curve/stroke.h"
#include "palladion/eval/curve_clip.h"
#include "palladion/ir/self_check.h"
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

TEST(CurveClip, TheBoundsItReturnsAreAPassOverWhatItReturns) {
  // K5.d's switch reads them in place of a pass over the cut, so they must be that pass's bit for
  // bit: the same comparisons in the order the points are written, so of -0 and +0 the first written
  // is kept, by min and by max alike (std::min and std::max keep their first argument on a tie).
  const std::array<double, 2> half{10, 10};
  auto check = [&](const std::shared_ptr<const EvaluatedPath>& p, const char* what) {
    Bounds got;
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, half, nullptr, &got);
    const Bounds want = out == p ? bounds_of(*p) : bounds_of(*out);
    EXPECT_EQ(std::memcmp(&want, &got, sizeof want), 0) << what;
    return got;
  };
  // A segment wholly inside, written as it is, x = -0 then x = +0 (and the reverse), with a run
  // wholly outside so the clip cuts rather than returning the source: both bounds keep the sign
  // written first.
  auto zeros = [&](double first, double second, const char* what) {
    const auto p = polyline({{V::MoveTo, {first, 5}}, {V::LineTo, {second, 6}}, {V::MoveTo, {30, 30}},
                             {V::LineTo, {40, 40}}});
    Bounds got;
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, half, nullptr, &got);
    EXPECT_NE(out, p) << what;
    EXPECT_EQ(out->points.size(), 4u) << what;
    if (out->points.size() != 4u) return got;
    EXPECT_EQ(std::signbit(out->points[0]), std::signbit(first)) << what;  // written as given
    EXPECT_EQ(std::signbit(out->points[2]), std::signbit(second)) << what;
    const Bounds want = bounds_of(*out);
    EXPECT_EQ(std::memcmp(&want, &got, sizeof want), 0) << what;
    return got;
  };
  const Bounds neg = zeros(-0.0, 0.0, "-0 first");
  EXPECT_TRUE(std::signbit(neg.min[0]) && std::signbit(neg.max[0]));
  const Bounds pos = zeros(0.0, -0.0, "+0 first");
  EXPECT_TRUE(!std::signbit(pos.min[0]) && !std::signbit(pos.max[0]));
  // The source returned whole: its own bounds as given, not its points'.
  const auto inside = polyline({{V::MoveTo, {-1, -1}}, {V::LineTo, {1, 1}}});
  Bounds given;
  given.min = {-5, -5, 0};
  given.max = {5, 5, 0};
  Bounds got;
  EXPECT_EQ(clip_curve(inside, given, kIdentity, half, nullptr, &got), inside);
  EXPECT_EQ(std::memcmp(&given, &got, sizeof got), 0);
  // An empty cut: a pass over no points (empty, z as Bounds{} holds it).
  const Bounds none = check(polyline({{V::MoveTo, {20, 20}}, {V::LineTo, {30, 1e9}}}), "empty");
  EXPECT_TRUE(none.empty());
  // A run that leaves and comes back: two runs, one bounds.
  check(polyline({{V::MoveTo, {-5, 0}}, {V::LineTo, {0, 1e9}}, {V::LineTo, {5, 0}}, {V::LineTo, {6, 1}}}), "two runs");
  // A closed subpath the clip cuts and welds (the closure): its runs are reordered, the run back to
  // the seam written first, so the bounds are the pass over the welded runs. The first point, -0, is
  // written first and the last, +0, then (+0, then -0 for the closing edge) once welded: x's
  // minimum is +0. It comes back 3 from where it left, so the welded run's ends do not close.
  const auto seam =
      polyline({{V::MoveTo, {-0.0, 0}}, {V::LineTo, {20, 0}}, {V::LineTo, {20, 6}}, {V::LineTo, {0.0, 0}}});
  const auto out = clip_curve(seam, bounds_of(*seam), kIdentity, half);
  ASSERT_EQ(out->points, (std::vector<double>{10, 3, 0, 0, -0.0, 0, 10, 0}));
  EXPECT_FALSE(std::signbit(out->points[2]));
  EXPECT_TRUE(std::signbit(out->points[4]));
  const Bounds welded = check(seam, "welded about -0 and +0");
  EXPECT_FALSE(std::signbit(welded.min[0]));
}

TEST(CurveClip, APathNotToBeDrawnPassesUntouched) {
  // A path with nothing to draw stays so: the clip never makes it drawable.
  auto not_kept = std::make_shared<EvaluatedPath>(*polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {0, 1e12}}}, false));
  not_kept->refusal = EvaluatedPath::Refusal::TrimUnderWarp;
  const std::shared_ptr<const EvaluatedPath> p = not_kept;
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {10, 10});
  EXPECT_EQ(out.get(), p.get());
  EXPECT_FALSE(out->complete);
  // An unresolved curve's line is cut as any is, and stays unresolved.
  const auto line = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {0, 1e12}}}, false);
  const auto cut = clip_curve(line, bounds_of(*line), kIdentity, {10, 10});
  EXPECT_FALSE(cut->complete);
  EXPECT_LT(cut->points.back(), 1e12);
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

TEST(CurveClip, ABoxThatIsNotFiniteKeepsNoSegmentWhoseImageOverflows) {
  // x' = 1e300 (x - y): (1e10, 0)'s image is infinite, which an infinite box does not put
  // outside, and (1e10, 1e10)'s is not a number, so the path is not wholly inside. Neither segment
  // is drawn: an image that is not finite refuses its segment (cut_line), whatever the box.
  Mat4 m = kIdentity;
  m[0] = 1e300;
  m[4] = -1e300;
  const double inf = std::numeric_limits<double>::infinity();
  const auto p = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {1e10, 0}}, {V::LineTo, {1e10, 1e10}}});
  const auto out = clip_curve(p, bounds_of(*p), m, {inf, inf});
  EXPECT_NE(out.get(), p.get());
  EXPECT_TRUE(out->verbs.empty());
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

TEST(CurveClip, AChordAcrossTheWholeBoxIsCutAtBothEdges) {
  // Both crossings of a chord 2e17 long lie within 1e-14 of its middle's parameter, the
  // ends 1e17 out (under the far ratio's 2^48 half extents, 2.9e17: curve_clip.h): each is
  // solved from its nearer end, exactly.
  for (double dir : {1.0, -1.0}) {
    const auto p = polyline({{V::MoveTo, {-1e17 * dir, 0}}, {V::LineTo, {1e17 * dir, 0}}});
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, {2048, 1024});
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo})) << dir;
    const std::array<double, 4> want = {-2048 * dir, 0, 2048 * dir, 0};
    for (std::size_t k = 0; k < 4; ++k) EXPECT_NEAR(out->points[k], want[k], 1e-9) << dir << " " << k;
  }
  // A diagonal: it enters and leaves through y = -1024 and y = 1024, not at x = -2048.
  const auto d = polyline({{V::MoveTo, {-1e17, -1e17}}, {V::LineTo, {1e17, 1e17}}});
  const auto out = clip_curve(d, bounds_of(*d), kIdentity, {2048, 1024});
  ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
  for (std::size_t k = 0; k < 4; ++k)
    EXPECT_NEAR(out->points[k], (std::array<double, 4>{-1024, -1024, 1024, 1024})[k], 1e-9) << k;
  // Through a zoom of 1000 and a shift: the box is |x| <= 2.048, |y - 1| <= 1.024
  // locally. The ends' world coordinates (1e12) are exact to 1e-4, so the cuts to 1e-7.
  const auto far = polyline({{V::MoveTo, {-1e9, -1e9}}, {V::LineTo, {1e9, 1e9}}});
  Mat4 m = kIdentity;
  m[0] = m[5] = 1000;
  m[13] = -1000;
  const auto z = clip_curve(far, bounds_of(*far), m, {2048, 1024});
  ASSERT_EQ(z->verbs, verbs({V::MoveTo, V::LineTo}));
  for (std::size_t k = 0; k < 4; ++k)
    EXPECT_NEAR(z->points[k], (std::array<double, 4>{-0.024, -0.024, 2.024, 2.024})[k], 1e-7) << k;
}

TEST(CurveClip, ACubicIsCutWhereItLeavesTheBox) {
  // What lies in the box is the cubic's own pieces, halved from it; the last of them, over the edge,
  // ends on it as a chord. A path with a quadratic or a Close passes as it is.
  auto p = std::make_shared<EvaluatedPath>();
  p->verbs = verbs({V::MoveTo, V::CubicTo, V::CubicTo, V::LineTo});
  p->points = {-2, -2, 0, 6, 4, -8, 5, 1e3, 6, 1e3, 7, 1e3, 8, 0, 9, 1};
  p->complete = true;
  Bounds cut;
  const auto out = clip_curve(std::shared_ptr<const EvaluatedPath>(p), bounds_of(*p), kIdentity, {10, 10}, nullptr, &cut);
  ASSERT_EQ(std::size_t(std::count(out->verbs.begin(), out->verbs.end(), std::uint8_t(V::MoveTo))), 2u);
  EXPECT_GT(std::count(out->verbs.begin(), out->verbs.end(), std::uint8_t(V::CubicTo)), 1);
  EXPECT_EQ(out->points[0], -2);
  const EvaluatedPath fine = in_chords(*out, 64);
  const std::size_t second = std::size_t(std::find(fine.verbs.begin() + 1, fine.verbs.end(), std::uint8_t(V::MoveTo)) -
                                         fine.verbs.begin());
  EXPECT_EQ(fine.points[2 * second - 1], 10);  // the way out, and the way back in
  EXPECT_EQ(fine.points[2 * second + 1], 10);
  EXPECT_EQ(fine.points[fine.points.size() - 2], 9);
  EXPECT_EQ(fine.points.back(), 1);
  EXPECT_LE(cut.max[1], 10);
  const EvaluatedPath whole = in_chords(*p, 1 << 16);
  for (std::size_t k = 0; k < fine.points.size(); k += 2) {
    double off = 1e9;
    for (std::size_t i = 0; i < whole.points.size(); i += 2)
      off = std::min(off, std::hypot(whole.points[i] - fine.points[k], whole.points[i + 1] - fine.points[k + 1]));
    EXPECT_LE(off, std::abs(fine.points[k + 1]) < 7.5 ? 0.03 : 0.3) << k / 2;
  }
  p->verbs.back() = std::uint8_t(V::Close), p->points.resize(p->points.size() - 2);
  const std::shared_ptr<const EvaluatedPath> closed = p;
  EXPECT_EQ(clip_curve(closed, bounds_of(*closed), kIdentity, {10, 10}), closed);
}

TEST(CurveClip, APointThatIsNotFiniteBreaksTheRunAsTheSnapshotWould) {
  // The snapshot drops the segments at a point that is not finite and starts again at
  // the next point (frame_snapshot.cpp); the clip leaves the same runs.
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  const auto p = polyline({{V::MoveTo, {0, 0}},
                           {V::LineTo, {1, 1}},
                           {V::LineTo, {nan, 0}},
                           {V::LineTo, {2, 2}},
                           {V::LineTo, {3, 3}},
                           {V::LineTo, {inf, 3}},
                           {V::LineTo, {4, 4}},
                           {V::LineTo, {1e9, 4}}});
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {10, 10});
  EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
  EXPECT_EQ(out->points, (std::vector<double>{0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 10, 4}));
}

// ------------------------------------------------------------------ the closure through the clip
// The stroker (curve::stroke_draw) closes a subpath that draws when manim_points_equal_2d(first,
// last) passes on its points as the snapshot narrows them, placed in scene units by the draw's
// scene map in double. Where the clip cuts such a subpath and keeps its first and last segments,
// it writes the run that comes back to the seam and the run that leaves it as one run, the seam an
// interior vertex (curve_clip.h). One case for each item of cpp/curve's closure contract, (i) to (iv).

std::size_t runs_of(const EvaluatedPath& p) {
  return std::size_t(std::count(p.verbs.begin(), p.verbs.end(), std::uint8_t(V::MoveTo)));
}

/// A loop from `first` that leaves the box of half extents 10 upward (to y = `far`), comes back
/// from the right (x = `far`) and ends at `last`: the clip cuts it at y = 10 and x = 10 and drops
/// its far chord, which passes outside the box.
std::shared_ptr<const EvaluatedPath> far_loop(std::array<double, 2> first, std::array<double, 2> last,
                                              double far = 1e3) {
  return polyline({{V::MoveTo, first}, {V::LineTo, {first[0], far}}, {V::LineTo, {far, last[1]}}, {V::LineTo, last}});
}

/// `a` then `b`, as one path.
std::shared_ptr<const EvaluatedPath> joined(const EvaluatedPath& a, const EvaluatedPath& b) {
  auto p = std::make_shared<EvaluatedPath>(a);
  p->verbs.insert(p->verbs.end(), b.verbs.begin(), b.verbs.end());
  p->points.insert(p->points.end(), b.points.begin(), b.points.end());
  return p;
}

TEST(CurveClip, AClosedLoopThatLeavesTheBoxIsOneRunThroughItsSeam) {
  // Closure (i): the ends are one point, so the stroker joins them. The run back to the seam and the
  // run away from it are written as one, the seam once, between them; the run's ends are cuts on the
  // box, which the stroker leaves open. Today's two runs both ended at the seam, two caps there.
  const auto p = far_loop({-2, -1}, {-2, -1});
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {10, 10});
  EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo, V::LineTo}));
  EXPECT_EQ(out->points, (std::vector<double>{10, -1, -2, -1, -2, 10}));
  EXPECT_FALSE(curve::manim_points_equal_2d(10, -1, -2, 10));
  // Ends the stroker keeps apart: two runs, as before.
  const auto open = far_loop({-2, -1}, {-2, -0.5});
  const auto two = clip_curve(open, bounds_of(*open), kIdentity, {10, 10});
  EXPECT_EQ(two->verbs, verbs({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
  EXPECT_EQ(two->points, (std::vector<double>{-2, -1, -2, 10, 10, -0.5, -2, -0.5}));
}

TEST(CurveClip, TheWeldTestsTheFirstPointAgainstTheLast) {
  // Closure (i): manim_points_equal_2d takes its relative term against its second point, so it is
  // not symmetric, and the stroker passes the first point then the last. At x = 1.0000049997e-6 (a
  // float32 exactly), (0, 0) then (x, 0) passes and (x, 0) then (0, 0) does not.
  const double x = 0x1.0c6fd2p-20;
  ASSERT_EQ(double(float(x)), x);
  ASSERT_TRUE(curve::manim_points_equal_2d(0, 0, x, 0));
  ASSERT_FALSE(curve::manim_points_equal_2d(x, 0, 0, 0));
  const auto closes = far_loop({0, 0}, {x, 0});
  const auto one = clip_curve(closes, bounds_of(*closes), kIdentity, {10, 10});
  // Both ends kept, the line between them the one the stroker's close would draw.
  EXPECT_EQ(one->verbs, verbs({V::MoveTo, V::LineTo, V::LineTo, V::LineTo}));
  EXPECT_EQ(one->points, (std::vector<double>{10, 0, x, 0, 0, 0, 0, 10}));
  const auto apart = far_loop({x, 0}, {0, 0});
  EXPECT_EQ(runs_of(*clip_curve(apart, bounds_of(*apart), kIdentity, {10, 10})), 2u);
}

TEST(CurveClip, TheWeldTestsTheNarrowedPointsInSceneUnits) {
  // Closure (i): the test runs on the draw's float32 points placed in scene units by its scene map,
  // in double. (a) Ends 2e-6 apart in local units are 5e-7 apart under a map that scales by 1/4,
  // which passes, and not under the identity. Without a view group the scene map is the draw's
  // transform, its world narrowed: clip_curve's own when none is given.
  const Mat4 quarter = {0.25, 0, 0, 0, 0, 0.25, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const auto loop = far_loop({0, 0}, {2e-6, 0}, 1e5);
  EXPECT_EQ(runs_of(*clip_curve(loop, bounds_of(*loop), quarter, {10, 10})), 1u);
  EXPECT_EQ(runs_of(*clip_curve(loop, bounds_of(*loop), kIdentity, {10, 10})), 2u);
  // (b) The map is the draw's scene map, not its world: under a view group the view is left out
  // (curve::scene_map). The same world under two maps.
  EXPECT_EQ(runs_of(*clip_curve(loop, bounds_of(*loop), kIdentity, curve::Affine::scale(0.25f), {10, 10})), 1u);
  EXPECT_EQ(runs_of(*clip_curve(loop, bounds_of(*loop), quarter, curve::Affine{}, {10, 10})), 2u);
  // (c) The points as float32 holds them: (2, 0) then (x, 0) fails in double, and x narrows to
  // 0x1.0000bp+1, which passes.
  const double x = 0x1.0000b0fffffffp+1;
  ASSERT_FALSE(curve::manim_points_equal_2d(2, 0, x, 0));
  ASSERT_TRUE(curve::manim_points_equal_2d(2, 0, double(float(x)), 0));
  const auto narrowed = far_loop({2, 0}, {x, 0});
  const auto out = clip_curve(narrowed, bounds_of(*narrowed), kIdentity, {10, 10});
  EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo, V::LineTo, V::LineTo}));
  EXPECT_EQ(out->points, (std::vector<double>{10, 0, x, 0, 2, 0, 2, 10}));
}

TEST(CurveClip, ACircleClosedToRoundingIsWelded) {
  // A unit circle sampled from t = 0 to 2 pi ends at (1, sin 2 pi) = (1, -2.4e-16), which float32
  // holds, so its narrowed ends differ; in scene units they pass, and the stroker closes it. Cut by
  // a box 0.3 high, its right-hand arcs become one run through the seam, both ends kept there, and
  // its left-hand arc a run of its own.
  auto p = std::make_shared<EvaluatedPath>();
  for (int k = 0; k <= 64; ++k) {
    const double t = 2 * std::numbers::pi * k / 64;
    p->verbs.push_back(std::uint8_t(k ? V::LineTo : V::MoveTo));
    p->points.insert(p->points.end(), {std::cos(t), std::sin(t)});
  }
  const double ly = p->points.back();
  ASSERT_EQ(p->points[128], 1.0);
  ASSERT_NE(float(ly), 0.0f);
  ASSERT_TRUE(curve::manim_points_equal_2d(1, 0, 1, double(float(ly))));
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {1.2, 0.3});
  EXPECT_EQ(runs_of(*out), 2u);
  // The seam: the last point, then the first, in one run.
  std::size_t seams = 0;
  for (std::size_t k = 1; k + 1 < out->verbs.size(); ++k)
    if (out->points[2 * k] == 1 && out->points[2 * k + 1] == ly) {
      ++seams;
      EXPECT_EQ(out->verbs[k + 1], std::uint8_t(V::LineTo));
      EXPECT_EQ(out->points[2 * k + 2], 1.0);
      EXPECT_EQ(out->points[2 * k + 3], 0.0);
    }
  EXPECT_EQ(seams, 1u);
}

TEST(CurveClip, TheWeldNeitherDropsNorAddsAClose) {
  // Closure (ii): a path with a Close is passed whole (only an open polyline is cut), so no Close
  // is dropped; a welded run is written with MoveTo and LineTo alone, so none is added.
  auto closed = std::make_shared<EvaluatedPath>(*far_loop({-2, -1}, {-2, -1}));
  closed->verbs.push_back(std::uint8_t(V::Close));
  EXPECT_EQ(clip_curve(closed, bounds_of(*closed), kIdentity, {10, 10}).get(), closed.get());
  const auto p = far_loop({-2, -1}, {-2, -1});
  for (std::uint8_t v : clip_curve(p, bounds_of(*p), kIdentity, {10, 10})->verbs)
    EXPECT_TRUE(v == std::uint8_t(V::MoveTo) || v == std::uint8_t(V::LineTo)) << int(v);
}

TEST(CurveClip, TheWeldJoinsTheEndsOfOneSubpathOnly) {
  // Closure (iii): a Move starts a subpath, and the stroker tests each subpath's own ends. Two open
  // subpaths whose ends meet crosswise (the first ends where the second starts, and the second ends
  // where the first starts) are not welded to each other: they are cut as each alone.
  const auto a = far_loop({3, 3}, {4, 4}), b = far_loop({4, 4}, {3, 3});
  const auto ab = joined(*a, *b);
  const auto ca = clip_curve(a, bounds_of(*a), kIdentity, {10, 10});
  const auto cb = clip_curve(b, bounds_of(*b), kIdentity, {10, 10});
  const auto cab = clip_curve(ab, bounds_of(*ab), kIdentity, {10, 10});
  EXPECT_EQ(runs_of(*cab), 4u);
  EXPECT_EQ(cab->verbs, joined(*ca, *cb)->verbs);
  EXPECT_EQ(cab->points, joined(*ca, *cb)->points);
  // A closed loop, then a subpath that starts at its seam and leaves the box: the loop is welded
  // within itself, and the second keeps its own run from the seam.
  const auto tail = polyline({{V::MoveTo, {-2, -1}}, {V::LineTo, {-2, -1e3}}});
  const auto loop_tail = joined(*far_loop({-2, -1}, {-2, -1}), *tail);
  const auto out = clip_curve(loop_tail, bounds_of(*loop_tail), kIdentity, {10, 10});
  EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo, V::LineTo, V::MoveTo, V::LineTo}));
  EXPECT_EQ(out->points, (std::vector<double>{10, -1, -2, -1, -2, 10, -2, -1, -2, -10}));
}

TEST(CurveClip, ASubpathTheClipDoesNotCutReachesTheStrokerAsItIs) {
  // Closure (iv): the stroker decides a closed subpath's snap from its exact points, so a subpath
  // the clip does not cut is written with its verbs and points as they are, a closed one included,
  // beside one it cuts and welds. A cut piece's ends are its crossings, on the box, and the stroker
  // closes it only if they pass (i): these do not.
  const auto square = polyline({{V::MoveTo, {0.1, 0.1}},
                                {V::LineTo, {0.1, 2.3}},
                                {V::LineTo, {2.3, 2.3}},
                                {V::LineTo, {2.3, 0.1}},
                                {V::LineTo, {0.1, 0.1}}});
  const auto p = joined(*square, *far_loop({-2, -1}, {-2, -1}));
  const auto out = clip_curve(p, bounds_of(*p), kIdentity, {10, 10});
  ASSERT_EQ(out->verbs.size(), 8u);
  EXPECT_TRUE(std::equal(square->verbs.begin(), square->verbs.end(), out->verbs.begin()));
  EXPECT_EQ(std::memcmp(out->points.data(), square->points.data(), square->points.size() * sizeof(double)), 0);
  EXPECT_EQ(std::vector<double>(out->points.begin() + 10, out->points.end()),
            (std::vector<double>{10, -1, -2, -1, -2, 10}));
  EXPECT_FALSE(curve::manim_points_equal_2d(10, -1, -2, 10));
  // A closed loop whose seam lies outside the box has no join in it to keep: its pieces are cut as
  // before, each its own run.
  const auto outside = polyline({{V::MoveTo, {50, 0}}, {V::LineTo, {-50, 2}}, {V::LineTo, {50, 0}}});
  const auto pieces = clip_curve(outside, bounds_of(*outside), kIdentity, {10, 10});
  EXPECT_EQ(pieces->verbs, verbs({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
}

TEST(CurveClip, TheWeldClosesWhereTheStrokerClosesTheUncutCurve) {
  // The weld's test is the stroker's own: for each pair of ends and scene map, the clip welds a loop
  // that leaves the box exactly where curve::stroke_draw, given an uncut subpath with those ends
  // under that map, strokes it closed (its outline then differs from the open stroke's).
  struct Case {
    std::array<double, 2> first, last;
    curve::Affine map;
    const char* what;
  };
  const double sin2pi = std::sin(2 * std::numbers::pi);
  const Case cases[] = {
      {{-2, -1}, {-2, -1}, {}, "equal"},
      {{1, 0}, {1, sin2pi}, {}, "the circle's"},
      {{0, 0}, {0x1.0c6fd2p-20, 0}, {}, "first then last passes"},
      {{0x1.0c6fd2p-20, 0}, {0, 0}, {}, "first then last fails"},
      {{2, 0}, {0x1.0000b0fffffffp+1, 0}, {}, "passes as float32"},
      {{0, 0}, {2e-6, 0}, {}, "2e-6 apart"},
      {{0, 0}, {2e-6, 0}, curve::Affine::scale(0.25f), "2e-6 apart under 1/4"},
      {{0, 3}, {0, 3.5}, {}, "apart"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    const auto loop = far_loop(c.first, c.last);
    const bool welded = runs_of(*clip_curve(loop, bounds_of(*loop), kIdentity, c.map, {10, 10})) == 1;
    const curve::Point f{float(c.first[0]), float(c.first[1])}, l{float(c.last[0]), float(c.last[1])};
    const curve::Path local = curve::Path().move_to(f).line_to({f.x, f.y + 1}).line_to({f.x + 1, f.y}).line_to(l);
    const curve::Affine to_px = curve::Affine::scale(135);
    curve::Path device;
    device.move_to(to_px.apply(f)).line_to(to_px.apply({f.x, f.y + 1})).line_to(to_px.apply({f.x + 1, f.y}));
    device.line_to(to_px.apply(l));
    const curve::StrokeStyle style{8, curve::Cap::Butt, curve::Join::Miter, 4};
    const curve::Path open = curve::stroke(device, style, 0.1f);
    const curve::Path drawn = curve::stroke_draw(local, c.map, device, style, 0.1f);
    const bool closed = drawn.verbs() != open.verbs() || drawn.points() != open.points();
    EXPECT_EQ(welded, closed);
  }
}

TEST(CurveClip, TheStrokersClosingEdgeIsCutAsAnAuthoredSegmentIs) {
  // A subpath the stroker closes draws its closing edge, from its last point to its first, whether or
  // not any authored edge reaches the box: the clip cuts that edge as it cuts the others. The review's
  // case: three sides of a square 0.625 across, scaled by 1024 (640 out), against a box of half
  // extents 512. Its authored edges all lie outside. Its ends, (0, -0.625) and (0, 0.625), are 1.25
  // apart, which the stroker's test passes under a scene map placing them about y = 131072 (its
  // relative term there is about 1.31). So the closing edge, x = 0 from y = 640 to -640, is drawn
  // from 512 to -512, as the stroker draws it from the whole curve; trunk drew it whole.
  const Mat4 big = {1024, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const curve::Affine lifted{1, 0, 0, 1, 0, 131072};
  const std::array<double, 2> half{512, 512};
  auto sides = [](double x) {
    return polyline({{V::MoveTo, {x, -0.625}},
                     {V::LineTo, {x + 0.625, -0.625}},
                     {V::LineTo, {x + 0.625, 0.625}},
                     {V::LineTo, {x, 0.625}}});
  };
  ASSERT_TRUE(curve::manim_points_equal_2d(0, 131072 - 0.625, 0, 131072 + 0.625));
  const auto p = sides(0);
  const auto edge = clip_curve(p, bounds_of(*p), big, lifted, half);
  EXPECT_EQ(edge->verbs, verbs({V::MoveTo, V::LineTo}));
  ASSERT_EQ(edge->points.size(), 4u);
  EXPECT_EQ(edge->points[0], 0);
  EXPECT_NEAR(edge->points[1], 0.5, 1e-12);
  EXPECT_EQ(edge->points[2], 0);
  EXPECT_NEAR(edge->points[3], -0.5, 1e-12);
  // Ends the stroker keeps apart (its scene map the world's, 1280 apart): nothing reaches the box.
  EXPECT_TRUE(clip_curve(p, bounds_of(*p), big, half)->verbs.empty());
  // The closing edge outside the box as well: nothing is drawn.
  const auto beyond = sides(0.55);
  EXPECT_TRUE(clip_curve(beyond, bounds_of(*beyond), big, lifted, half)->verbs.empty());
  // The last point outside and the first inside: the closing edge's piece, from the box to the first
  // point, is joined to the run that leaves from it, one run through the seam.
  const double inner = 9.999999, outer = 10.000001;
  ASSERT_TRUE(curve::manim_points_equal_2d(double(float(inner)), 0, double(float(outer)), 0));
  ASSERT_TRUE(curve::manim_points_equal_2d(double(float(outer)), 0, double(float(inner)), 0));
  const auto in_first = polyline(
      {{V::MoveTo, {inner, 0}}, {V::LineTo, {inner, 1e3}}, {V::LineTo, {outer, 1e3}}, {V::LineTo, {outer, 0}}});
  const auto a = clip_curve(in_first, bounds_of(*in_first), kIdentity, {10, 10});
  EXPECT_EQ(a->verbs, verbs({V::MoveTo, V::LineTo, V::LineTo}));
  ASSERT_EQ(a->points.size(), 6u);
  EXPECT_NEAR(a->points[0], 10, 1e-9);  // the closing edge's crossing
  EXPECT_EQ(a->points[1], 0);
  EXPECT_EQ(a->points[2], inner);  // the seam, once
  EXPECT_EQ(a->points[3], 0);
  EXPECT_EQ(a->points[4], inner);
  EXPECT_NEAR(a->points[5], 10, 1e-9);
  // The last point inside and the first outside: the last run goes on along the closing edge to the box.
  const auto out_first = polyline(
      {{V::MoveTo, {outer, 0}}, {V::LineTo, {outer, 1e3}}, {V::LineTo, {inner, 1e3}}, {V::LineTo, {inner, 0}}});
  const auto b = clip_curve(out_first, bounds_of(*out_first), kIdentity, {10, 10});
  EXPECT_EQ(b->verbs, verbs({V::MoveTo, V::LineTo, V::LineTo}));
  ASSERT_EQ(b->points.size(), 6u);
  EXPECT_EQ(b->points[0], inner);
  EXPECT_NEAR(b->points[1], 10, 1e-9);
  EXPECT_EQ(b->points[2], inner);  // the last point
  EXPECT_EQ(b->points[3], 0);
  EXPECT_NEAR(b->points[4], 10, 1e-9);  // the closing edge's crossing
  EXPECT_EQ(b->points[5], 0);
}

/// The world x, y of local (x, y) through a matrix's 2D affine.
std::array<double, 2> to_world(const Mat4& m, double x, double y) {
  return {m[0] * x + m[4] * y + m[12], m[1] * x + m[5] * y + m[13]};
}

/// A double-double: hi + lo, about 106 bits. The sweep's reference arithmetic: exact
/// images of local doubles (each product split by a fused multiply-add) and the exact
/// crossing parameters of a chord with a box, far below the bound they check.
struct DD {
  double hi = 0, lo = 0;
};
DD two_sum(double a, double b) {
  const double s = a + b, bb = s - a;
  return {s, (a - (s - bb)) + (b - bb)};
}
DD norm(double hi, double lo) { return two_sum(hi, lo); }
DD add(DD a, DD b) {
  const DD s = two_sum(a.hi, b.hi);
  return norm(s.hi, s.lo + a.lo + b.lo);
}
double value_of(DD a) { return a.hi + a.lo; }
DD neg(DD a) { return {-a.hi, -a.lo}; }
DD sub(DD a, DD b) { return add(a, neg(b)); }
DD mul(DD a, double b) {
  const double p = a.hi * b;
  return norm(p, std::fma(a.hi, b, -p) + a.lo * b);
}
DD div(DD a, DD b) {
  const double q1 = a.hi / b.hi;
  const DD r = sub(a, add(mul(DD{b.hi, 0}, q1), mul(DD{b.lo, 0}, q1)));
  return norm(q1, r.hi / b.hi);
}
bool less(DD a, DD b) { return value_of(sub(a, b)) < 0; }
DD prod(double a, double b) {
  const double p = a * b;
  return {p, std::fma(a, b, -p)};
}
/// The exact image (to 2^-104) of local (x, y) on world axis k.
DD image(const Mat4& m, int k, double x, double y) {
  return add(add(prod(m[std::size_t(k)], x), prod(m[std::size_t(4 + k)], y)), DD{m[std::size_t(12 + k)], 0});
}

double spacing_at(double x) {
  const double a = std::abs(x);
  if (!std::isfinite(a)) return std::numeric_limits<double>::infinity();
  return std::nextafter(a, std::numeric_limits<double>::infinity()) - a;
}

/// The clip's displacement unit on world axis k at local point (x, y): the spacing of the
/// local doubles there through the matrix's row, plus the spacing of the world doubles
/// the image is rounded to. The clip states its bounds in these (curve_clip.h).
double unit(const Mat4& m, int k, double x, double y) {
  const double a = m[std::size_t(k)], c = m[std::size_t(4 + k)], e = m[std::size_t(12 + k)];
  return spacing_at(std::max(std::abs(x), std::abs(y))) * (std::abs(a) + std::abs(c)) +
         spacing_at(std::abs(a * x) + std::abs(c * y) + std::abs(e));
}
constexpr double kBound = 1;    // a cut's image from the edge it is cut on
constexpr double kOutside = 1;  // any written point's image outside the box
constexpr double kOffChord = 2; // any written point's image off the exact chord's line
constexpr double kFarRatio = 0x1p48;  // half extents out, past which an end is far (curve_clip.h)
constexpr double kGrown = 1 + 0x1p-10;  // the grown box, in half extents (curve_clip.h)
/// How many of the segment's term (below) the fine bounds allow beyond the unit at the
/// point (curve_clip.h; measured with the grown box's comparison off: V7 M2's report).
constexpr double kTermFactor = 1;

/// The larger magnitude of a segment's local ends' coordinates.
double ends_size(const std::array<double, 2>& a, const std::array<double, 2>& b) {
  return std::max({std::abs(a[0]), std::abs(a[1]), std::abs(b[0]), std::abs(b[1])});
}

constexpr double kExtremeRatio = 0x1p1016;  // past which one end alone keeps a segment from being drawn

/// Whether a binary64 world image is far, or extreme, as the clip decides it (curve_clip.h).
bool beyond(const std::array<double, 2>& w, const std::array<double, 2>& half, double ratio) {
  return !(std::abs(w[0]) <= ratio * half[0] && std::abs(w[1]) <= ratio * half[1]);
}
bool far(const std::array<double, 2>& w, const std::array<double, 2>& half) { return beyond(w, half, kFarRatio); }
bool extreme(const std::array<double, 2>& w, const std::array<double, 2>& half) {
  return beyond(w, half, kExtremeRatio);
}

double image_rounding(const Mat4& m, int k, const std::array<double, 2>& e);

/// A segment's term on axis k (curve_clip.h's bounds): what the decision and the cut's
/// arithmetic carry that the unit at a written point does not. The larger rounding of
/// its ends' binary64 images (the decision is taken on them, and where an image's terms
/// cancel it can put an end in the box that lies far out), and the combination's error:
/// a cut's local coordinates are each the ends combined at a double-double parameter,
/// to about 2^-104 of the ends' size, which the matrix's row multiplies.
double term(const Mat4& m, int k, const std::array<double, 2>& a, const std::array<double, 2>& b) {
  if (!(std::isfinite(a[0] + a[1]) && std::isfinite(b[0] + b[1]))) return 0;
  return std::max(image_rounding(m, k, a), image_rounding(m, k, b)) +
         0x1p-104 * ends_size(a, b) * (std::abs(m[std::size_t(k)]) + std::abs(m[std::size_t(4 + k)]));
}

/// The unit at a written point with the segment's term (curve_clip.h's bounds).
double unit_on(const Mat4& m, int k, double x, double y, const std::array<double, 2>& a,
               const std::array<double, 2>& b) {
  return unit(m, k, x, y) + kTermFactor * term(m, k, a, b);
}

/// Whether a written point's binary64 image, taken as the clip takes it, lies in the grown box.
bool in_grown(const Mat4& m, double x, double y, const std::array<double, 2>& half) {
  const auto w = to_world(m, x, y);
  return std::abs(w[0]) <= kGrown * half[0] && std::abs(w[1]) <= kGrown * half[1];
}

/// The clip's outcode of a binary64 world image (curve_clip.cpp `outcode`).
int outcode_of(const std::array<double, 2>& w, const std::array<double, 2>& half) {
  return (!(w[0] >= -half[0]) ? 1 : 0) | (!(w[0] <= half[0]) ? 2 : 0) | (!(w[1] >= -half[1]) ? 4 : 0) |
         (!(w[1] <= half[1]) ? 8 : 0);
}

/// The spacing of doubles at the sum of the terms of an end's image on axis k: what the
/// image, rounded to binary64, can be off by, and so where the decision, taken on the
/// rounded images, can put the chord.
double image_rounding(const Mat4& m, int k, const std::array<double, 2>& e) {
  return spacing_at(std::abs(m[std::size_t(k)] * e[0]) + std::abs(m[std::size_t(4 + k)] * e[1]) +
                    std::abs(m[std::size_t(12 + k)]));
}

/// The box less what curve_clip.h's coverage clause allows on every side: 5 units (at
/// `reach`, the local size of the box's corners, where |local| is largest in the box,
/// |local| being convex) and twice the larger rounding of the chord's ends' images.
std::array<double, 2> shrunk_box(const Mat4& m, const std::array<double, 2>& half, const std::array<double, 2>& a,
                                 const std::array<double, 2>& b, double reach) {
  std::array<double, 2> h{};
  for (int k = 0; k < 2; ++k)
    h[std::size_t(k)] = half[std::size_t(k)] - 5 * unit_on(m, k, reach, reach, a, b) -
                        2 * std::max(image_rounding(m, k, a), image_rounding(m, k, b));
  return h;
}


/// The parameter of the chord a -> b's exact crossing interval with the box of half
/// extents `h` (Liang–Barsky in double-double on the exact images), or nothing.
/// The exact chord a -> b's crossing interval with the box of half extents `h`, as
/// parameters (Liang–Barsky in double-double on the exact images), with the edge that
/// sets each end: its axis and side (-1, +1), or axis -1 where the interval's end is
/// the chord's own (0 or 1). Nothing where it misses the box.
struct Crossing {
  DD t[2];
  int axis[2] = {-1, -1};
  double side[2] = {0, 0};
};
std::optional<Crossing> crossing(const Mat4& m, const std::array<double, 2>& a, const std::array<double, 2>& b,
                                 const std::array<double, 2>& h) {
  if (!(h[0] > 0 && h[1] > 0)) return std::nullopt;  // a margin wider than the box: nothing to cover
  Crossing c;
  c.t[0] = {0, 0}, c.t[1] = {1, 0};
  for (int k = 0; k < 2; ++k) {
    const DD ia = image(m, k, a[0], a[1]), ib = image(m, k, b[0], b[1]);
    const DD d = sub(ib, ia);
    const DD lo{-h[std::size_t(k)], 0}, hi{h[std::size_t(k)], 0};
    if (value_of(d) == 0) {
      if (less(ia, lo) || less(hi, ia)) return std::nullopt;
      continue;
    }
    DD t1 = div(sub(lo, ia), d), t2 = div(sub(hi, ia), d);
    double s1 = -1, s2 = 1;
    if (less(t2, t1)) std::swap(t1, t2), std::swap(s1, s2);
    if (less(c.t[0], t1)) c.t[0] = t1, c.axis[0] = k, c.side[0] = s1;
    if (less(t2, c.t[1])) c.t[1] = t2, c.axis[1] = k, c.side[1] = s2;
  }
  if (!less(c.t[0], c.t[1])) return std::nullopt;
  return c;
}
std::optional<std::array<DD, 2>> visible(const Mat4& m, const std::array<double, 2>& a, const std::array<double, 2>& b,
                                         const std::array<double, 2>& h) {
  const auto c = crossing(m, a, b, h);
  if (!c) return std::nullopt;
  return std::array<DD, 2>{c->t[0], c->t[1]};
}

/// Shewchuk's expansion: an exact sum of doubles, held as nonoverlapping components.
struct Expansion {
  std::vector<double> e;
  void add(double x) {
    std::vector<double> out;
    for (double c : e) {
      const DD s = two_sum(x, c);
      if (s.lo != 0) out.push_back(s.lo);
      x = s.hi;
    }
    if (x != 0) out.push_back(x);
    e = std::move(out);
  }
  void add_product(DD a, DD b) {  // (a.hi + a.lo)(b.hi + b.lo), exactly
    for (double x : {a.hi, a.lo})
      for (double y : {b.hi, b.lo}) {
        const DD p = prod(x, y);
        add(p.hi), add(p.lo);
      }
  }
  double value() const {
    double v = 0;
    for (double c : e) v += c;  // smallest first
    return v;
  }
};

/// The world distance of local point p's exact image from the exact chord a -> b's line
/// (perpendicular to it). Local p's offset from the chord, measured along the coordinate
/// the chord moves least in at the parameter set by the other, is exact (an expansion);
/// the matrix maps that offset, and its part across the chord's image is taken.
/// Any finite local doubles: where they are large enough for a product to overflow, the
/// three points are first scaled down by one power of two (exactly, no more than that
/// needs, so a point near the box keeps its bits), and the offset scaled back.
double off_chord(const Mat4& m, const std::array<double, 2>& a0, const std::array<double, 2>& b0,
                 const std::array<double, 2>& p0) {
  int e_max = -1074;
  for (const auto* q : {&a0, &b0, &p0})
    for (double v : *q)
      if (v != 0) e_max = std::max(e_max, std::ilogb(v));
  const int shift = std::min(0, 509 - e_max);  // every difference under 2^511, every product under 2^1022
  auto scaled = [&](const std::array<double, 2>& q) {
    return std::array<double, 2>{std::ldexp(q[0], shift), std::ldexp(q[1], shift)};
  };
  const auto a = scaled(a0), b = scaled(b0), p = scaled(p0);
  const std::size_t j = std::abs(b[1] - a[1]) > std::abs(b[0] - a[0]) ? 1 : 0, o = 1 - j;
  const DD pj = two_sum(p[j], -a[j]), po = two_sum(p[o], -a[o]), bj = two_sum(b[j], -a[j]),
           bo = two_sum(b[o], -a[o]);
  Expansion e;  // (p_o - a_o)(b_j - a_j) - (p_j - a_j)(b_o - a_o) = offset * (b_j - a_j)
  e.add_product(po, bj);
  e.add_product(pj, DD{-bo.hi, -bo.lo});
  const double offset = std::ldexp(e.value() / value_of(bj), -shift);
  // The matrix's 2x2 part scaled by a power of two to a largest entry near 1 (exactly, so the
  // sweep's matrices give the same bits), and the distance scaled back: under a matrix near
  // the double limit col x d would overflow before the division by |d|.
  double big = 0;
  for (int k : {0, 1, 4, 5}) big = std::max(big, std::abs(m[std::size_t(k)]));
  const int ms = big > 0 && std::isfinite(big) ? -std::ilogb(big) : 0;
  const double w0 = std::ldexp(m[0], ms), w1 = std::ldexp(m[1], ms), w4 = std::ldexp(m[4], ms),
               w5 = std::ldexp(m[5], ms);
  const double col[2] = {o == 0 ? w0 : w4, o == 0 ? w1 : w5};  // the image of a unit step in coordinate o
  // The chord's world direction (its length does not matter, so the scaled one serves).
  const double d[2] = {w0 * (b[0] - a[0]) + w4 * (b[1] - a[1]), w1 * (b[0] - a[0]) + w5 * (b[1] - a[1])};
  return std::ldexp(std::abs(offset) * std::abs(col[0] * d[1] - col[1] * d[0]) / std::hypot(d[0], d[1]), -ms);
}

/// The parameter of local point p along a -> b, by the coordinate the chord moves most in.
DD parameter(const std::array<double, 2>& a, const std::array<double, 2>& b, const std::array<double, 2>& p) {
  const int j = std::abs(b[1] - a[1]) > std::abs(b[0] - a[0]) ? 1 : 0;
  return div(two_sum(p[std::size_t(j)], -a[std::size_t(j)]), two_sum(b[std::size_t(j)], -a[std::size_t(j)]));
}

/// Every point of `p` is finite, float32 holds it, and its exact image lies within
/// kOutside units of the closed box (curve_clip.h: the clip states containment to that
/// bound, not exactly).
void expect_in_box(const EvaluatedPath& p, const Mat4& m, const std::array<double, 2>& half, const char* what) {
  for (std::size_t i = 0; i < p.points.size(); i += 2) {
    const double x = p.points[i], y = p.points[i + 1];
    ASSERT_TRUE(std::isfinite(float(x)) && std::isfinite(float(y))) << what << " point " << i / 2;
    for (int k = 0; k < 2; ++k) {
      const double w = std::abs(value_of(image(m, k, x, y))) - half[std::size_t(k)];
      EXPECT_LE(std::max(0.0, w) / unit(m, k, x, y), kOutside) << what << " point " << i / 2;
    }
  }
}

TEST(CurveClip, AnEndIsACutWhereItLiesOutsideTheBox) {
  // From y = -1e20 to 6000: the exit through y = 1024 lies 5e-17 short of the far end in
  // the parameter, which rounds to it. Whether an end is kept or cut is decided by where
  // it lies, so the run ends on the box, not at 6000. Both directions, both axes.
  const std::array<double, 2> half = {2048, 1024};
  for (int axis = 0; axis < 2; ++axis)
    for (bool reversed : {false, true}) {
      std::array<double, 2> a = {0, 0}, b = {0, 0};
      a[std::size_t(axis)] = -1e20;
      b[std::size_t(axis)] = 6000 * (axis == 0 ? 2 : 1);
      if (reversed) std::swap(a, b);
      const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
      const auto out = clip_curve(p, bounds_of(*p), kIdentity, half);
      ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo})) << axis << reversed;
      expect_in_box(*out, kIdentity, half, "steep");
      const double lo = std::min(out->points[std::size_t(axis)], out->points[std::size_t(2 + axis)]);
      const double hi = std::max(out->points[std::size_t(axis)], out->points[std::size_t(2 + axis)]);
      EXPECT_NEAR(lo, -half[std::size_t(axis)], 1e-9) << axis << reversed;
      EXPECT_NEAR(hi, half[std::size_t(axis)], 1e-9) << axis << reversed;
    }
}

TEST(CurveClip, AChordWithEndsUpTo1e18OutCoversTheFrameExactly) {
  // The domain the clip holds to (curve_clip.h): a chord whose world ends lie 1e15 and
  // 1e18 units out, under a zoom of 1000 and a shift of 2000, through the frame's
  // centre. Its ends are exact doubles on the line through P = (-2, 2) along d (so the
  // chord is that line), but their difference is not exact. What the clip returns
  // covers the chord's part in the frame to well under a pixel (8/1080), every point in
  // the box. Both directions; shallow and steep.
  Mat4 m = kIdentity;
  m[0] = m[5] = 1000;
  m[12] = 2000;
  m[13] = -2000;  // P to the frame's centre
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  const double T = 0x1p50 + 0x1p10 * 5, U = 0x1p40 + 0x1p-9 * 7;  // the far end 1.1e18 out, the near 1.1e15
  for (bool steep : {false, true}) {
    const std::array<double, 2> d = steep ? std::array<double, 2>{0.375, 1} : std::array<double, 2>{1, 0.375};
    const std::array<double, 2> a = {-2 - T * d[0], 2 - T * d[1]}, b = {-2 + U * d[0], 2 + U * d[1]};
    ASSERT_EQ(a[0] + 2, -T * d[0]);  // the ends are on the line exactly
    ASSERT_EQ(b[1] - 2, U * d[1]);
    for (bool reversed : {false, true}) {
      const auto p = reversed ? polyline({{V::MoveTo, b}, {V::LineTo, a}}) : polyline({{V::MoveTo, a}, {V::LineTo, b}});
      const auto out = clip_curve(p, bounds_of(*p), m, half);
      ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo})) << steep << reversed;
      expect_in_box(*out, m, half, "chord");
      for (std::size_t i = 0; i < 4; i += 2) {
        // Off the line through P along d, in world units (local times 1000).
        const double x = out->points[i] + 2, y = out->points[i + 1] - 2;
        EXPECT_LT(std::abs(x * d[1] - y * d[0]) * 1000, 1e-4) << steep << reversed << " point " << i / 2;
      }
      // It reaches past the frame on both sides along the chord.
      const auto w0 = to_world(m, out->points[0], out->points[1]), w1 = to_world(m, out->points[2], out->points[3]);
      const int k = steep ? 1 : 0;
      EXPECT_GT(std::max(w0[std::size_t(k)], w1[std::size_t(k)]), steep ? 4.0 : 8.0 * 8 / 9);
      EXPECT_LT(std::min(w0[std::size_t(k)], w1[std::size_t(k)]), steep ? -4.0 : -8.0 * 8 / 9);
    }
  }
}

TEST(CurveClip, BeyondItsDomainWhatTheClipWritesStillLiesInTheBox) {
  // Outside the domain (curve_clip.h): every point written is finite and within the
  // bound of the box, and the clip returns. (a) misses the box; (b) has both ends far.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  {  // (a) the exact chord misses the box by 8192; its ends' doubles put it through.
    const auto p = polyline({{V::MoveTo, {-1e20, -1e20}}, {V::LineTo, {1e20, std::nextafter(1e20, 2e20)}}});
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, half);
    EXPECT_TRUE(out->verbs.empty());  // the exact chord misses the box, and the crossings are solved on it
  }
  {  // (b) a vertical chord under a translation the ends' doubles lose: both ends far, so
     // not drawn; from one end 1e17 out, cut exactly at y = -1024 and 1024 (local -3024, -976).
    Mat4 m = kIdentity;
    m[13] = 2000;
    const auto p = polyline({{V::MoveTo, {0, -1e20}}, {V::LineTo, {0, 1e20}}});
    EXPECT_TRUE(clip_curve(p, bounds_of(*p), m, half)->verbs.empty());
    const auto q = polyline({{V::MoveTo, {0, -1e17}}, {V::LineTo, {0, 1e20}}});
    const auto out = clip_curve(q, bounds_of(*q), m, half);
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    EXPECT_EQ(out->points[1], -3024);
    EXPECT_EQ(out->points[3], -976);
  }
  // Any well-formed input: chords between points of every magnitude to 1e292 half
  // extents, and now and then 1e20, 1e300, the largest double, infinity or NaN, under
  // zooms of 2^-20..2^20 and, every fourth, a scale down to 2^-1000 (a node whose local
  // coordinates are enormous, its image near the box); each segment clipped alone so its
  // ends are known; at four frame sizes. Every point the clip writes: float32 holds it,
  // its exact image lies within kOutside units of the box, and, where both ends are
  // finite, within kOffChord units of the exact chord's line; where the images are exact
  // (a diagonal matrix of powers of two, no product subnormal), each end of what is
  // written is what the reference designates (as in the sweep's (iv)). A path returned
  // whole: every finite point of it is one float32 holds, its exact image within
  // kOutside units of the box (curve_clip.h). Recorded: the worst by the farther end's
  // ratio to the half extent, by frame size, and in float32.
  std::uint64_t state = 0x9E3779B97F4A7C15ull;
  auto next = [&] {
    state ^= state << 13, state ^= state >> 7, state ^= state << 17;
    return state;
  };
  const double extremes[] = {1e20, 1e300, std::numeric_limits<double>::max(), std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()};
  const std::pair<const char*, std::array<double, 2>> sizes[] = {
      {"half 1e-16", {1e-16 * 16 / 9, 1e-16}},
      {"half 0.1", {0.1 * 16 / 9, 0.1}},
      {"default", half},
      {"half 3e18", {3e18 * 16 / 9, 3e18}},
  };
  std::string bands;
  double cut_image_max = 0;  // in half extents
  std::size_t not_f32 = 0, returned = 0, designated = 0;
  for (const auto& [size, box] : sizes) {
    const double s = box[1] / 1024;  // coordinates in the default box's terms
    auto coordinate = [&] {
      if (next() % 16 == 0) {
        const double e = extremes[next() % 5];
        return next() % 2 ? e : -e;
      }
      const double mantissa = double(next() >> 11) * 0x1p-53 * 2 - 1;
      return std::ldexp(mantissa, int(next() % 1000) - 30) * s;
    };
    // By the farther end's ratio to the half extent: to the far ratio, to 1e100, to 1e300, beyond.
    std::array<double, 4> worst_units{}, worst_world{};
    std::array<std::size_t, 4> written{};
    for (int k = 0; k < 100000; ++k) {
      Mat4 m = kIdentity;
      m[0] = m[5] = k % 4 == 3 ? std::ldexp(1.0, -int(next() % 1000)) : std::ldexp(1.0, int(next() % 40) - 20);
      m[4] = (k % 3 == 0) ? 0.25 * m[0] : 0.0;  // a shear now and then
      if (k % 5 == 4) {  // mixed axes: y' = 2^e (1.5 x - y), e up to 108
        const int e = int(next() % 109);
        m[1] = std::ldexp(1.5, e), m[5] = -std::ldexp(1.0, e);
      }
      m[12] = coordinate() * 1e-290, m[13] = double(int(next() % 4001) - 2000) * s;
      if (!std::isfinite(m[12])) m[12] = 0;
      const std::array<std::array<double, 2>, 3> pts = {{{coordinate(), coordinate()},
                                                         {coordinate(), coordinate()},
                                                         {coordinate() * 1e-300, coordinate() * 1e-300}}};
      for (int seg = 0; seg < 2; ++seg) {
        const auto& a = pts[std::size_t(seg)];
        const auto& b = pts[std::size_t(seg + 1)];
        const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
        const auto out = clip_curve(p, bounds_of(*p), m, box);
        auto where = [&](const char* what) {
          char w[320];
          std::snprintf(w, sizeof w, "%s, %s: (%.17g, %.17g) -> (%.17g, %.17g)", size, what, a[0], a[1], b[0], b[1]);
          return std::string(w);
        };
        if (out == p) {
          // Returned whole (its bounds' corners in the box): the caller's own points; every
          // finite one float32 holds and lies within the bound of the box.
          ++returned;
          for (std::size_t i = 0; i < p->points.size(); i += 2) {
            const double x = p->points[i], y = p->points[i + 1];
            if (!(std::isfinite(x) && std::isfinite(y))) continue;
            ASSERT_TRUE(std::isfinite(float(x)) && std::isfinite(float(y))) << where("returned");
            for (int c = 0; c < 2; ++c) {
              const double w = std::max(0.0, std::abs(value_of(image(m, c, x, y))) - box[std::size_t(c)]);
              ASSERT_LE(w / unit(m, c, x, y), kOutside) << where("returned");
            }
          }
          continue;
        }
        double ratio = 0;
        for (const auto& e : {a, b}) {
          const auto w = to_world(m, e[0], e[1]);
          ratio = std::max({ratio, std::abs(w[0]) / box[0], std::abs(w[1]) / box[1]});
        }
        const std::size_t band = !(ratio > kFarRatio) ? 0 : ratio <= 1e100 ? 1 : ratio <= 1e300 ? 2 : 3;
        if (!out->points.empty()) ++written[band];
        const bool ends_finite = std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(b[0]) &&
                                 std::isfinite(b[1]) && (a[0] != b[0] || a[1] != b[1]);
        for (std::size_t i = 0; i < out->points.size(); i += 2) {
          const double x = out->points[i], y = out->points[i + 1];
          if (!(std::isfinite(float(x)) && std::isfinite(float(y)))) ++not_f32;
          ASSERT_TRUE(std::isfinite(float(x)) && std::isfinite(float(y))) << where("not float32");
          ASSERT_TRUE(in_grown(m, x, y, box)) << where("beyond the grown box") << " point " << i / 2;
          for (int c = 0; c < 2; ++c) {
            const double w = std::max(0.0, std::abs(value_of(image(m, c, x, y))) - box[std::size_t(c)]);
            const double u = w / unit_on(m, c, x, y, a, b);
            worst_units[band] = std::max(worst_units[band], u), worst_world[band] = std::max(worst_world[band], w);
            cut_image_max = std::max(cut_image_max, std::abs(value_of(image(m, c, x, y))) / box[std::size_t(c)]);
            ASSERT_LE(u, kOutside) << where("outside") << " point " << i / 2;
          }
          if (ends_finite)
            ASSERT_LE(off_chord(m, a, b, {x, y}) / (unit_on(m, 0, x, y, a, b) + unit_on(m, 1, x, y, a, b)),
                      kOffChord)
                << where("off the chord") << " point " << i / 2;
        }
        // The designation, where the reference's images are exact: a diagonal matrix of
        // powers of two, every product normal (so its split has no low part) and finite.
        if (!ends_finite || m[4] != 0 || m[1] != 0 || out->points.size() != 4) continue;
        bool exact = true;
        for (const auto& e : {a, b})
          for (int c = 0; c < 2; ++c) {
            const double v = e[std::size_t(c)], prod = m[std::size_t(5 * c)] * v;
            exact = exact && ((v == 0) || (std::abs(prod) >= 0x1p-1022 && std::isfinite(prod)));
          }
        if (!exact) continue;
        const auto ref = crossing(m, a, b, box);
        if (!ref) continue;
        ++designated;
        const int c0 = outcode_of(to_world(m, a[0], a[1]), box), c1 = outcode_of(to_world(m, b[0], b[1]), box);
        for (int e = 0; e < 2; ++e) {
          const std::array<double, 2> pt = {out->points[std::size_t(2 * e)], out->points[std::size_t(2 * e + 1)]};
          const int k = ref->axis[e];
          if (k < 0) {
            if ((e == 0 ? c0 : c1) == 0) ASSERT_EQ(pt, (e == 0 ? a : b)) << where("end");
            continue;
          }
          const double d =
              std::abs(value_of(sub(image(m, k, pt[0], pt[1]), DD{ref->side[e] * box[std::size_t(k)], 0})));
          ASSERT_LE(d / unit_on(m, k, pt[0], pt[1], a, b), kBound) << where("from the designated edge") << " end " << e;
        }
      }
    }
    const char* names[] = {"to the far ratio", "to 1e100", "to 1e300", "beyond"};
    bands += std::string(size) + ": ";
    for (std::size_t i = 0; i < 4; ++i) {
      char row[160];
      std::snprintf(row, sizeof row, "%s %zu written, worst %.3g units, %.3g world; ", names[i], written[i],
                    worst_units[i], worst_world[i]);
      bands += row;
    }
  }
  EXPECT_GT(returned, 0u);
  EXPECT_GT(designated, 1000u);
  RecordProperty("outside_by_farther_end", bands);
  RecordProperty("largest_written_image_in_half_extents", std::to_string(cut_image_max));
  RecordProperty("written_not_in_float32", std::to_string(not_f32));
}

TEST(CurveClip, ADecisionIsAComparisonOfWorldCoordinates) {
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  {  // Wholly below the box: its entry parameter rounds to 1. Nothing is drawn.
    const auto p = polyline({{V::MoveTo, {0, -10000}}, {V::LineTo, {0, std::nextafter(-half[1], -2e3)}}});
    EXPECT_TRUE(clip_curve(p, bounds_of(*p), kIdentity, half)->verbs.empty());
  }
  {  // World ends exactly 0 and 4000 through a local offset of 1e12: local doubles there are
     // coarser than the edge; the part in the box is drawn, not dropped.
     // Float32's step at 1e12 is 65536, so the snapshot narrows both ends, and the crossings, to one
     // point at the frame's centre, and the stroker closes the chord drawn whole; the clip writes
     // the authored piece alone, since its closed form's run would end at two points the guard
     // cannot place off the frame (the closure, curve_clip.h).
    Mat4 m = kIdentity;
    m[12] = -1e12;
    const auto p = polyline({{V::MoveTo, {1e12, 0}}, {V::LineTo, {1e12 + 4000, 0}}});
    const auto out = clip_curve(p, bounds_of(*p), m, half);
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    expect_in_box(*out, m, half, "offset");
    EXPECT_EQ(out->points[0], 1e12);
    EXPECT_GT(m[0] * out->points[2] + m[12], half[0] - 1e-3);
  }
}

// ---- the widened sweep (fix wave 4) ---------------------------------------------------

TEST(CurveClip, AStepThatLeavesTheImageUnmovedStillReachesTheEdge) {
  // W1: a shear (world x = x - y, y = x - 5y + 40000) under which the chord from local
  // (10000, 10000) to (15000, 11000) images exactly (0, 0) -> (4000, 0). A step of both
  // local coordinates by one double leaves x - y where it was; the cut, solved once on
  // the ends' exact images, lies on the edge at x = half to the bound.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  Mat4 m = kIdentity;
  m[0] = 1, m[4] = -1, m[1] = 1, m[5] = -5, m[13] = 40000;
  const auto p = polyline({{V::MoveTo, {10000, 10000}}, {V::LineTo, {15000, 11000}}});
  const auto out = clip_curve(p, bounds_of(*p), m, half);
  ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
  EXPECT_EQ(out->points[0], 10000);
  EXPECT_EQ(out->points[1], 10000);
  const double x = value_of(image(m, 0, out->points[2], out->points[3]));
  EXPECT_LE(std::abs(half[0] - x), kBound * unit(m, 0, out->points[2], out->points[3]));
  expect_in_box(*out, m, half, "W1");
}

TEST(CurveClip, EndsFartherApartThanADoubleHoldsAreNotDrawn) {
  // W2: local (-1e308, 0) -> (1e308, 0) under x' = 1e-304 x images (-10000, 0) ->
  // (10000, 0), but the ends' difference is not a double: nothing of it is written (the
  // domain's clause, curve_clip.h), and nothing that is not a number is.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  Mat4 m = kIdentity;
  m[0] = 1e-304;
  const auto p = polyline({{V::MoveTo, {-1e308, 0}}, {V::LineTo, {1e308, 0}}, {V::LineTo, {1e308, 10}}});
  const auto out = clip_curve(p, bounds_of(*p), m, half);
  EXPECT_TRUE(out->verbs.empty());
}

TEST(CurveClip, LocalDoublesCoarserThanTheMarginCannotCoverTheFrame) {
  // Local (2^65, 0) -> (2^65 + 8192, 0) under a translation of -2^65: world (0, 0) ->
  // (8192, 0). The local doubles there are 8192 apart, so none lies between the centre
  // and the box's edge at 1820: no clip that writes local points can cover the frame
  // (curve_clip.h's domain). What holds: the end in the box is written as it is, and the
  // cut, a local double, lies within the bound of the box in units. Float32 narrows both ends to
  // 2^65, so the stroker closes the chord drawn whole; the clip writes the authored piece alone,
  // since its closed form's run would end at two cuts the stroker closes too (the closure,
  // curve_clip.h), and the stroker closes the piece itself.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  Mat4 m = kIdentity;
  m[12] = -0x1p65;
  const auto p = polyline({{V::MoveTo, {0x1p65, 0}}, {V::LineTo, {0x1p65 + 8192, 0}}});
  const auto out = clip_curve(p, bounds_of(*p), m, half);
  ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
  EXPECT_EQ(out->points[0], 0x1p65);
  EXPECT_EQ(out->points[2], 0x1p65);  // the nearest local double to the edge: the centre itself
  expect_in_box(*out, m, half, "2^65");
}

TEST(CurveClip, AFarChordIsDrawnOnlyWhereFloat32HoldsIt) {
  // The far case, on the float32 the snapshot writes (frame_snapshot.cpp narrows the
  // local points; a segment with a point float32 cannot hold is left out).
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  auto f32_points = [](const EvaluatedPath& p) {
    std::vector<float> out;
    for (double v : p.points) out.push_back(float(v));
    return out;
  };
  {  // Both ends far (1e20 out) across the frame: the bridge of a pole. Not drawn.
    const auto p = polyline({{V::MoveTo, {-1e20, 5}}, {V::LineTo, {1e20, 5}}});
    EXPECT_TRUE(clip_curve(p, bounds_of(*p), kIdentity, half)->verbs.empty());
  }
  {  // One end in the frame, the other at the largest double: cut at the edge, exactly.
    const auto p = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {0, std::numeric_limits<double>::max()}}});
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, half);
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    EXPECT_EQ(f32_points(*out), (std::vector<float>{0, 0, 0, 1024}));
  }
  {  // A pole's sample 1e300 out from one in the frame: the cut, in float32, on the edge.
    const auto p = polyline({{V::MoveTo, {0.5, 2}}, {V::LineTo, {1e-300, 1e300}}});
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, half);
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    const auto f = f32_points(*out);
    EXPECT_EQ(f[0], 0.5f);
    EXPECT_EQ(f[1], 2.0f);
    EXPECT_EQ(f[3], 1024.0f);
    EXPECT_TRUE(std::isfinite(f[2]) && f[2] >= 0 && f[2] <= 0.5f);
  }
  {  // Local coordinates float32 cannot hold, their images in the box (a scale of 1e-297):
     // nothing written, as the snapshot would leave the segment out without the clip.
    Mat4 m = kIdentity;
    m[0] = m[5] = 1e-297;
    const auto p = polyline({{V::MoveTo, {-1e300, 0}}, {V::LineTo, {1e300, 5e299}}, {V::LineTo, {1e303, 0}}});
    const auto out = clip_curve(p, bounds_of(*p), m, half);
    EXPECT_TRUE(out->verbs.empty());
  }
}

TEST(CurveClip, TheFarRuleIsARatioToTheBox) {
  // An end is far beyond 2^48 half extents on an axis (curve_clip.h): a cut solved from an
  // end r half extents out is held to about 2^-52 r units, whatever the box's size.
  for (double h : {0.1, 1e-16}) {
    const std::array<double, 2> half = {h, h};
    {  // Both ends 5e17 and 8e17 out: far, at any box this size. Nothing is drawn.
      const auto p = polyline({{V::MoveTo, {-5e17, 0}}, {V::LineTo, {8e17, 0}}});
      EXPECT_TRUE(clip_curve(p, bounds_of(*p), kIdentity, half)->verbs.empty()) << h;
    }
    {  // One end just inside the far ratio: cut at both edges, within the bound.
      const auto p = polyline({{V::MoveTo, {-h * 0x1p47, h / 3}}, {V::LineTo, {8e17, h / 3}}});
      const auto out = clip_curve(p, bounds_of(*p), kIdentity, half);
      ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo})) << h;
      expect_in_box(*out, kIdentity, half, "near the ratio");
      EXPECT_LE(std::abs(out->points[0] + h), kBound * unit(kIdentity, 0, out->points[0], out->points[1])) << h;
      EXPECT_LE(std::abs(out->points[2] - h), kBound * unit(kIdentity, 0, out->points[2], out->points[3])) << h;
    }
  }
  {  // Extreme: from the centre of a box of half extent 1e-16 to an end 1e300 out (1e316
     // half extents, past 2^1016): the exit's parameter, 1e-316, would be subnormal, and
     // a cut solved at it lands 6.6e7 units short of the edge. Not drawn. At half extent
     // 0.1 the same end is 1e301 half extents out, and the cut lies on the edge.
    const auto p = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {1.9557141330027111e+269, -1e300}}});
    EXPECT_TRUE(clip_curve(p, bounds_of(*p), kIdentity, {1e-16, 1e-16})->verbs.empty());
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, {0.1, 0.1});
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    EXPECT_LE(std::abs(out->points[3] + 0.1), kBound * unit(kIdentity, 1, out->points[2], out->points[3]));
    expect_in_box(*out, kIdentity, {0.1, 0.1}, "1e301 half extents");
  }
  {  // Extreme bounds the ends' scale, not every parameter: at half extent 1, from just
     // inside the edge to 2^1015 (not extreme), the exit's parameter from the nearer end is
     // about 2^-1068, subnormal. What is written lies in the grown box (curve_clip.h).
    const std::array<double, 2> a = {std::nextafter(1.0, 0.0), 0};
    const auto p = polyline({{V::MoveTo, a}, {V::LineTo, {0x1p1015, 0}}});
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, {1, 1});
    for (std::size_t i = 0; i < out->points.size(); i += 2)
      EXPECT_TRUE(in_grown(kIdentity, out->points[i], out->points[i + 1], {1, 1})) << i / 2;
    if (!out->points.empty()) EXPECT_EQ((std::array<double, 2>{out->points[0], out->points[1]}), a);
    RecordProperty("subnormal_exit_written", std::to_string(out->points.size() / 2));
  }
  {  // The rule concerns a segment that needs cutting: inside a box of half extent 3e18,
     // ends at 2e18 are in it, and are written as they are whether the path is returned
     // whole (its bounds in the box) or cut beside a run that lies out of it.
    const std::array<double, 2> half = {3e18, 3e18};
    const auto inside = polyline({{V::MoveTo, {-2e18, 0}}, {V::LineTo, {2e18, 1e18}}});
    EXPECT_EQ(clip_curve(inside, bounds_of(*inside), kIdentity, half), inside);
    const auto beside = polyline({{V::MoveTo, {-2e18, 0}}, {V::LineTo, {2e18, 1e18}}, {V::MoveTo, {1e40, 0}},
                                  {V::LineTo, {2e40, 0}}});
    const auto out = clip_curve(beside, bounds_of(*beside), kIdentity, half);
    EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    EXPECT_EQ(out->points, (std::vector<double>{-2e18, 0, 2e18, 1e18}));
  }
  {  // Whether a chord is drawn is its own: a run elsewhere in the polyline, in the box or
     // far out of it, changes nothing of what is written for it.
    const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
    const std::array<double, 2> a = {-1e17, 3}, b = {1e19, 5};  // drawn: a is within the ratio
    const std::array<double, 2> c = {-1e19, 3}, d = {1e19, 5};  // not drawn: both far
    for (const auto& [from, to] : {std::pair{a, b}, std::pair{c, d}}) {
      const auto alone = polyline({{V::MoveTo, from}, {V::LineTo, to}});
      const auto with_far = polyline({{V::MoveTo, {1e40, 0}}, {V::LineTo, {2e40, 0}}, {V::MoveTo, from},
                                      {V::LineTo, to}});
      const auto with_near = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {1, 1}}, {V::MoveTo, from}, {V::LineTo, to}});
      const auto one = clip_curve(alone, bounds_of(*alone), kIdentity, half);
      EXPECT_EQ(one->points.empty(), from == c);
      const auto two = clip_curve(with_far, bounds_of(*with_far), kIdentity, half);
      EXPECT_EQ(two->points, one->points);
      const auto three = clip_curve(with_near, bounds_of(*with_near), kIdentity, half);
      ASSERT_GE(three->points.size(), 4u);
      EXPECT_EQ(std::vector<double>(three->points.begin() + 4, three->points.end()), one->points);
    }
  }
}

TEST(CurveClip, ImagesRoundedPastTheMarginPromiseNoCoverage) {
  // Coverage holds where 5 units and twice the rounding of the ends' images fit between
  // the frame and the box (curve_clip.h); the size of an image does not bound the rounding
  // of the terms that made it. x' = k x - y + 2048 (k = 1 + 2^-52), y' = y / 1024, ends
  // at local x = 1.5 * 2^64 (one ulp either way) and y = k x rounded: both binary64 x
  // images are 2048, beyond the right edge, so the chord is dropped; exactly, x' = 2^-40
  // at both ends, and the chord crosses the frame's centre. The condition fails: the x
  // images are rounded to 8192 (their terms are 5.5e19), wider than the margin of 1,813.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  const double k = 1 + 0x1p-52;
  Mat4 m = kIdentity;
  m[0] = k, m[4] = -1, m[12] = 2048, m[5] = 0x1p-10;
  const double x0 = 0x1.8000000000001p+64, x1 = -0x1.7ffffffffffffp+64;
  const std::array<double, 2> a = {x0, k * x0}, b = {x1, k * x1};
  ASSERT_EQ(to_world(m, a[0], a[1])[0], 2048);
  ASSERT_EQ(to_world(m, b[0], b[1])[0], 2048);
  ASSERT_EQ(value_of(image(m, 0, a[0], a[1])), 0x1p-40);  // exactly, by the reference
  ASSERT_EQ(value_of(image(m, 0, b[0], b[1])), 0x1p-40);
  EXPECT_FALSE(far(to_world(m, a[0], a[1]), half) && far(to_world(m, b[0], b[1]), half));
  const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
  EXPECT_TRUE(clip_curve(p, bounds_of(*p), m, half)->verbs.empty());
  // The condition, as the sweep computes it, fails on x: the shrunk box is narrower than the frame.
  double reach = 0;
  for (double sx : {-1.0, 1.0})
    for (double sy : {-1.0, 1.0}) {
      const double y = sy * half[1] * 1024, x = (sx * half[0] - 2048 + y) / k;
      reach = std::max({reach, std::abs(x), std::abs(y)});
    }
  EXPECT_LT(shrunk_box(m, half, a, b, reach)[0], half[0] / 256);
}

TEST(CurveClip, WhatFloat32HoldsOfALocalCoordinateLimitsCoverage) {
  // The snapshot narrows a path's local points and its transform to float32: a cut covers
  // the frame as displayed where float32's rounding of the cut's terms through the matrix
  // is under the box's margin over the frame (about 3e10 world units of terms at the
  // default frame; curve_clip.h). The world image of a narrowed point through the
  // narrowed matrix, in float32 as the renderer takes it.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  const float frame = float(8.0 * 16 / 9 / 2);
  auto shown = [](const Mat4& m, double x) { return float(m[0]) * float(x) + float(m[12]); };
  {  // A local origin 1e6 off: within the domain. The cut, narrowed, still lies past the frame.
    Mat4 m = kIdentity;
    m[12] = -1e6;
    const auto p = polyline({{V::MoveTo, {1e6, 0}}, {V::LineTo, {1e6 + 0x1p20, 0}}});
    const auto out = clip_curve(p, bounds_of(*p), m, half);
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    EXPECT_EQ(shown(m, out->points[0]), 0.0f);
    EXPECT_GT(shown(m, out->points[2]), frame);
  }
  {  // The named limit: a local origin 2^40 off. Unclipped, the narrowed line reaches
     // 2^20 = 1048576; clipped, its cut at 2^40 + 1820 narrows back to 2^40 (float32's
     // spacing there is 2^17), and both ends are drawn at the origin: what was in view is lost.
    Mat4 m = kIdentity;
    m[12] = -0x1p40;
    const auto p = polyline({{V::MoveTo, {0x1p40, 0}}, {V::LineTo, {0x1p40 + 0x1p20, 0}}});
    EXPECT_EQ(shown(m, p->points[2]), 1048576.0f);
    const auto out = clip_curve(p, bounds_of(*p), m, half);
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    EXPECT_GT(m[0] * out->points[2] + m[12], frame);  // in doubles, past the frame
    EXPECT_EQ(shown(m, out->points[0]), 0.0f);
    EXPECT_EQ(shown(m, out->points[2]), 0.0f);  // narrowed, at the origin
  }
  {  // Reach, not position: a cut is a new vertex, which float32 rounds to the node's local
     // spacing like every other vertex (2^-4 at a local origin 2^19 off). The chord from
     // (B - 10240, B - 2048) to (B + 10240, B + 2048) under a translation of (-B, -B),
     // B = 2^19, is y = x / 5 exactly in float32; clipped and narrowed, its ends show at
     // (-1820.4375, -364.09375) and (1820.4375, 364.0625), and the stroke crosses x = 0 at
     // y = -1/64 (about 2 pixels at 1080p): it still runs across the frame.
    const double B = 0x1p19;
    Mat4 m = kIdentity;
    m[12] = m[13] = -B;
    const auto p = polyline({{V::MoveTo, {B - 10240, B - 2048}}, {V::LineTo, {B + 10240, B + 2048}}});
    const auto out = clip_curve(p, bounds_of(*p), m, half);
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
    auto shown_at = [&](std::size_t i) {
      return std::array<float, 2>{float(out->points[i]) + float(m[12]), float(out->points[i + 1]) + float(m[13])};
    };
    const auto s0 = shown_at(0), s1 = shown_at(2);
    EXPECT_EQ(s0, (std::array<float, 2>{-1820.4375f, -364.09375f}));
    EXPECT_EQ(s1, (std::array<float, 2>{1820.4375f, 364.0625f}));
    EXPECT_LT(s0[0], -frame);
    EXPECT_GT(s1[0], frame);
    const double at_zero = s0[1] + (0.0 - s0[0]) * (double(s1[1]) - s0[1]) / (double(s1[0]) - s0[0]);
    EXPECT_EQ(at_zero, -0.015625);
  }
}

TEST(CurveClip, ACutTheArithmeticPutsBeyondTheGrownBoxIsDropped) {
  // x' = x / 2 + 2048, y' = 2^108 (1.5 x - y), half extents (2048, 1024): the chord from
  // local (-4096, -6144) to (139264, 208896) images exactly (0, 0) -> (71680, 0). At the
  // exit, parameter 1/35, the two local coordinates are combined each to the rounding of
  // the ends' size, (0, -2^-95) for (0, 0), and the 2^108 row makes that 8192 world units
  // of y: 2^50 units at the point, but 2^-100 of the ends' size through the row is 2^27
  // (curve_clip.h's combination term). Its binary64 image lies beyond the box grown by
  // 2^-10, so the segment is dropped, and the run ends there: the runs before and after it
  // stay apart, nothing joins across the gap, and every written point is in the grown box.
  const std::array<double, 2> half = {2048, 1024};
  Mat4 m = kIdentity;
  m[0] = 0.5, m[12] = 2048, m[1] = 1.5 * 0x1p108, m[5] = -0x1p108;
  const std::array<double, 2> a = {-4096, -6144}, b = {139264, 208896};
  ASSERT_EQ(to_world(m, a[0], a[1]), (std::array<double, 2>{0, 0}));
  ASSERT_EQ(to_world(m, b[0], b[1]), (std::array<double, 2>{71680, 0}));
  {
    const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
    std::size_t drops = 0;
    const auto out = clip_curve(p, bounds_of(*p), m, half, &drops);
    EXPECT_TRUE(out->verbs.empty());
    EXPECT_EQ(drops, 1u);
  }
  {  // Inside a longer polyline: a run on y' = 0 before it, the dropped segment, a run after.
    const std::array<double, 2> before = {-4096 + 2048, -6144 + 3072};  // images (1024, 0)
    const std::array<double, 2> after = {-4096 + 1024, -6144 + 1536};   // images (512, 0)
    ASSERT_EQ(to_world(m, before[0], before[1]), (std::array<double, 2>{1024, 0}));
    ASSERT_EQ(to_world(m, after[0], after[1]), (std::array<double, 2>{512, 0}));
    const auto p = polyline({{V::MoveTo, before}, {V::LineTo, a}, {V::LineTo, b}, {V::LineTo, a}, {V::LineTo, after}});
    std::size_t drops = 0;
    const auto out = clip_curve(p, bounds_of(*p), m, half, &drops);
    EXPECT_EQ(drops, 2u);  // b -> a cut the same way, entering
    EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
    ASSERT_EQ(out->points.size(), 8u);
    EXPECT_EQ((std::array<double, 2>{out->points[0], out->points[1]}), before);
    EXPECT_EQ((std::array<double, 2>{out->points[2], out->points[3]}), a);
    EXPECT_EQ((std::array<double, 2>{out->points[4], out->points[5]}), a);
    EXPECT_EQ((std::array<double, 2>{out->points[6], out->points[7]}), after);
    for (std::size_t i = 0; i < out->points.size(); i += 2)
      EXPECT_TRUE(in_grown(m, out->points[i], out->points[i + 1], half)) << i / 2;
  }
}

TEST(CurveClip, TheGrownBoxDropsNothingInAnAuthorsRange) {
  // The range curve_clip.h names: a frame with half extents from 1 to 1e4, zooms of
  // 2^-20..2^20 (uniform scales), turned and sheared; local coordinates within 1e6 of the
  // node's origin; ends' images within 1e15 of the box. Chords from a point of the box (or
  // near it) to anywhere in that range: the comparison drops none, and every point written
  // lies in the grown box.
  std::uint64_t state = 0xD1B54A32D192ED03ull;
  auto next = [&] {
    state ^= state << 13, state ^= state >> 7, state ^= state << 17;
    return state;
  };
  auto unif = [&] { return double(next() >> 11) * 0x1p-53; };
  std::size_t segments = 0, cut = 0, drops = 0;
  double largest = 0;  // a written point's binary64 image, in half extents
  std::string at;
  for (int k = 0; k < 400000; ++k) {
    // A quarter at the range's hardest corner: the smallest frame, the largest zoom, the
    // node's origin 1e6 off in local units (so its world origin 1e12 off).
    const bool corner = k % 4 == 0;
    const double hy = corner ? 1 : std::pow(10.0, 4 * unif()), zoom = corner ? 0x1p20 : std::exp2(40 * unif() - 20);
    const std::array<double, 2> half = {hy * 16 / 9, hy};
    const double turn = 2 * std::numbers::pi * unif(), shear = k % 2 ? 4 * unif() - 2 : 0;
    Mat4 m = kIdentity;  // zoom times a turn times a shear (x + shear y)
    m[0] = zoom * std::cos(turn), m[1] = zoom * std::sin(turn);
    m[4] = zoom * (shear * std::cos(turn) - std::sin(turn)), m[5] = zoom * (shear * std::sin(turn) + std::cos(turn));
    m[12] = (corner ? (unif() < 0.5 ? -1 : 1) : 2 * unif() - 1) * zoom * 1e6,
    m[13] = (corner ? (unif() < 0.5 ? -1 : 1) : 2 * unif() - 1) * zoom * 1e6;
    const double det = m[0] * m[5] - m[4] * m[1];
    auto local = [&](double x, double y) -> std::array<double, 2> {
      const double u = x - m[12], v = y - m[13];
      return {(m[5] * u - m[4] * v) / det, (-m[1] * u + m[0] * v) / det};
    };
    auto any = [&] {
      const double r = std::exp2(-20 + unif() * (20 + std::log2(1e6)));
      return (2 * unif() - 1) * r;
    };
    const auto a = local((2 * unif() - 1) * half[0] * 1.5, (2 * unif() - 1) * half[1] * 1.5);
    const std::array<double, 2> b = {any(), any()};
    if (std::max({std::abs(a[0]), std::abs(a[1])}) > 1e6) continue;
    const auto wa = to_world(m, a[0], a[1]), wb = to_world(m, b[0], b[1]);
    if (std::max({std::abs(wa[0]) - half[0], std::abs(wa[1]) - half[1], std::abs(wb[0]) - half[0],
                  std::abs(wb[1]) - half[1]}) > 1e15)
      continue;
    ++segments;
    const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
    std::size_t d = 0;
    const auto out = clip_curve(p, bounds_of(*p), m, half, &d);
    if (out != p && !out->points.empty() &&
        (outcode_of(wa, half) != 0 || outcode_of(wb, half) != 0))
      ++cut;
    if (d) {
      drops += d;
      char w[300];
      std::snprintf(w, sizeof w, "half %.17g zoom %.17g turn %.17g shear %.17g: (%.17g, %.17g) -> (%.17g, %.17g)", hy,
                    zoom, turn, shear, a[0], a[1], b[0], b[1]);
      at = w;
    }
    if (out != p)
      for (std::size_t i = 0; i < out->points.size(); i += 2) {
        ASSERT_TRUE(in_grown(m, out->points[i], out->points[i + 1], half)) << i / 2;
        const auto w = to_world(m, out->points[i], out->points[i + 1]);
        largest = std::max({largest, std::abs(w[0]) / half[0], std::abs(w[1]) / half[1]});
      }
  }
  EXPECT_EQ(drops, 0u) << "as at " << at;
  EXPECT_GT(segments, 150000u);
  EXPECT_GT(cut, 50000u);
  RecordProperty("segments", std::to_string(segments));
  RecordProperty("cut", std::to_string(cut));
  char l[64];
  std::snprintf(l, sizeof l, "%.17g", largest);
  RecordProperty("largest_image_in_half_extents", l);
}

TEST(CurveClip, AReturnedPathIsTheCallersOwnANaNIncluded) {
  // A path whose bounds lie in the box is returned itself, unread: the bounds skip a point
  // that is not finite, so a NaN between in-box points comes back as it was given
  // (curve_clip.h). The other half of the claim is the snapshot's writer, which leaves out
  // a segment touching a point float32 does not hold (frame_snapshot.cpp narrowed_path;
  // TheSnapshotLeavesOutASegmentFloat32CannotHold). A sampling and a SampledCurve bring
  // no NaN to the clip (ASampledPlotReachesTheClipWithFinitePointsOnly); a warp can, as
  // a map such as sqrt(x - 1/2) gives, and the writer leaves it out
  // (AWarpedPlotsPointThatIsNotFiniteIsLeftOutByTheSnapshot).
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto p = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {nan, 0}}, {V::LineTo, {1, 1}}});
  EXPECT_EQ(clip_curve(p, bounds_of(*p), kIdentity, half), p);
}

TEST(CurveClip, ANaNTheClipReturnsIsLeftOutByTheNarrowing) {
  // The two halves of AReturnedPathIsTheCallersOwnANaNIncluded's claim, end to end: a NaN
  // between in-box points comes back from clip_curve as it was given, and the snapshot's
  // narrowing (frame_snapshot.cpp narrowed_path) leaves out the segments touching it, so
  // every float it writes is finite. A polyline, and a cubic path (passed whole by the
  // clip) with a control point that is not finite.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  auto finite_floats = [](const S::InlinePathT& g) {
    for (const auto& q : g.points)
      if (!std::isfinite(q.x()) || !std::isfinite(q.y())) return false;
    return true;
  };
  {
    const auto p = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {1, 1}}, {V::LineTo, {nan, 0}}, {V::LineTo, {2, 0}},
                             {V::LineTo, {3, 1}}});
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, half);
    ASSERT_EQ(out, p);
    const S::InlinePathT g = narrowed_path(*out);
    EXPECT_TRUE(finite_floats(g));
    // (0,0) -> (1,1), then the run starts again at (2,0) -> (3,1).
    EXPECT_EQ(g.verbs, verbs({V::MoveTo, V::LineTo, V::MoveTo, V::LineTo}));
    ASSERT_EQ(g.points.size(), 4u);
    EXPECT_EQ(g.points[2].x(), 2.0f);
  }
  {
    auto p = std::make_shared<EvaluatedPath>();
    p->verbs = verbs({V::MoveTo, V::CubicTo, V::CubicTo});
    p->points = {0, 0, 1, 1, inf, 2, 3, 3, 4, 4, 5, 5, 6, 6};
    p->complete = true;
    const std::shared_ptr<const EvaluatedPath> cp = p;
    const auto out = clip_curve(cp, bounds_of(*cp), kIdentity, half);
    // The first cubic is left out by the clip as by the writer; the second starts at its end.
    EXPECT_EQ(out->verbs, verbs({V::MoveTo, V::CubicTo}));
    EXPECT_EQ(out->points, (std::vector<double>{3, 3, 4, 4, 5, 5, 6, 6}));
    const S::InlinePathT g = narrowed_path(*cp);
    EXPECT_TRUE(finite_floats(g));
    EXPECT_EQ(g.verbs, verbs({V::MoveTo, V::MoveTo, V::CubicTo}));
    ASSERT_EQ(g.points.size(), 5u);
    EXPECT_EQ(g.points[1].x(), 3.0f);
  }
}

TEST(CurveClip, TheSnapshotLeavesOutASegmentFloat32CannotHold) {
  // The writer's half: a curve that can show a fill is not clipped, so its point at 1e39
  // (finite in binary64, not in float32) reaches the snapshot's writer, which narrows the
  // points and leaves out the two segments touching it. Every float the snapshot holds is
  // finite.
  Package s;
  const auto plot = s.sampled(0, 0, 1, 2, {0, 0, 1, 1, 1e39, 2, 2, 2, 3, 3});
  s.base(plot, P::FillOpacity, constant({0.5}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->evaluate(0).nodes[plot].geometry.path->points[4], 1e39);
  const auto bytes = snapshot_of(*e, 0);
  const auto& draws = *root(bytes).overlay()->steps()->Get(0)->draws();
  ASSERT_GE(draws.size(), 1u);
  for (std::uint32_t i = 0; i < draws.size(); ++i) {
    const auto* g = draws.Get(i)->geometry_as_InlinePath();
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->points()->size(), 4u);  // (0, 0) -> (1, 1), then (2, 2) -> (3, 3)
    for (const auto* pt : *g->points()) EXPECT_TRUE(std::isfinite(pt->x()) && std::isfinite(pt->y()));
  }
}

TEST(CurveClip, ASampledPlotReachesTheClipWithFinitePointsOnly) {
  // What can bring a point that is not finite to the clip, by source (curve_clip.h): a
  // ParametricCurve's sampling and a SampledCurve's resource are both written through
  // PolylineWriter (scene.cpp), which drops such a point and starts a new run. A warp can
  // (AWarpedPlotsPointThatIsNotFiniteIsLeftOutByTheSnapshot).
  Package s;
  const E t = s.b.param(0);
  const auto traced = s.curve(0, t, sqrt(t), -1, 1);  // NaN for t < 0
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  const auto sampled = s.sampled(0, 0, 1, 2, {0, 0, nan, 1, 1, 1, 2, inf, 3, 0.5});
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  for (std::uint32_t node : {traced, sampled}) {
    const auto& path = *sc.nodes[node].geometry.path;
    ASSERT_FALSE(path.points.empty()) << node;
    for (double v : path.points) EXPECT_TRUE(std::isfinite(v)) << node;
  }
  EXPECT_EQ(sc.nodes[sampled].geometry.path->points, (std::vector<double>{0, 0, 1, 1, 3, 0.5}));
}

TEST(CurveClip, AWarpedPlotsPointThatIsNotFiniteIsLeftOutByTheSnapshot) {
  // A warp (path_ops.cpp apply_warp) writes what its map gives, a point that is not finite
  // included: a warped plot is the one producer that can bring such a point to the clip.
  // The map x' = sqrt(x - 1/2) sends local x = 0 to NaN. Two plots: one whose polyline is
  // a lone point and a segment (warped: a lone MoveTo and a cubic, which the clip passes
  // whole, as a path with a verb other than MoveTo and LineTo), and one of lone points
  // only (warped: MoveTos alone, whose finite points lie in the box, so the clip returns
  // it whole, its NaN included). The snapshot's writer leaves out what float32 does not
  // hold: every float the snapshot holds is finite.
  Package s;
  const auto clip = s.frames(10);
  s.t().root = s.seq({clip});
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto with_segment = s.sampled(0, 0, 1, 2, {0, 0, nan, 1, 1, 1, 2, 2});  // M(0,0), M(1,1) L(2,2)
  const auto lone_only = s.sampled(0, 0, 1, 2, {0, 0, nan, 1, 1, 1});           // M(0,0), M(1,1)
  for (std::uint32_t node : {with_segment, lone_only}) {
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    w.map->outputs = {sqrt(s.b.param(1) - 0.5).id, s.b.param(2).id};
    S::ClipContentUnion u;
    u.Set(std::move(w));
    s.clip(node, P::Geometry, clip, std::move(u));
  }
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t frame = 5;
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(frame));
  for (std::uint32_t node : {with_segment, lone_only}) {
    const auto& g = *sc.nodes[node].geometry.path;
    EXPECT_TRUE(std::any_of(g.points.begin(), g.points.end(), [](double v) { return std::isnan(v); })) << node;
  }
  const auto& lone = *sc.nodes[lone_only].geometry.path;
  EXPECT_EQ(lone.verbs, verbs({V::MoveTo, V::MoveTo}));
  const auto bytes = snapshot_of(*e, frame);
  const auto& draws = *root(bytes).overlay()->steps()->Get(0)->draws();
  ASSERT_GE(draws.size(), 1u);
  for (std::uint32_t i = 0; i < draws.size(); ++i)
    if (const auto* g = draws.Get(i)->geometry_as_InlinePath())
      for (const auto* pt : *g->points()) EXPECT_TRUE(std::isfinite(pt->x()) && std::isfinite(pt->y())) << i;
}

/// A property's failures over the sweep: how many, and the worst with its input.
struct Tally {
  explicit Tally(const char* w) : what(w) {}
  const char* what;
  std::size_t n = 0;
  double worst = 0;
  std::string at;
  void note(double amount, const std::string& where) {
    ++n;
    if (amount > worst) worst = amount, at = where;
  }
};

/// A scene map through which the stroker closes nothing: its y is NaN, which fails manim's test on
/// y. Under it the clip writes a cut's authored pieces alone (the closure, curve_clip.h).
const curve::Affine kNoClosure{1, 0, 0, std::numeric_limits<float>::quiet_NaN(), 0, 0};

/// Whether the stroker closes the chord from local `a` to local `b` drawn whole under `m`: its ends
/// narrowed to float32 as the snapshot narrows them (each must hold), through the draw's scene map
/// (narrowed_transform), by curve::stroker_closures.
bool stroker_closes_chord(const Mat4& m, const std::array<double, 2>& a, const std::array<double, 2>& b) {
  for (double v : {a[0], a[1], b[0], b[1]})
    if (!std::isfinite(float(v))) return false;
  const curve::Verb verbs[2] = {curve::Verb::Move, curve::Verb::Line};
  const curve::Point points[2] = {{float(a[0]), float(a[1])}, {float(b[0]), float(b[1])}};
  const auto r = curve::stroker_closures(curve::Path::from(verbs, points), narrowed_transform(m));
  return r.size() == 1 && r[0].closes;
}

/// Point `p`, float32 as the snapshot writes it, imaged through `t`, a float32 transform as the
/// snapshot writes it (Draw2D.transform), in double: where the renderer's placement starts.
std::array<double, 2> placed(const curve::Affine& t, const curve::Point& p) {
  return {double(t.a) * p.x + double(t.c) * p.y + double(t.e), double(t.b) * p.x + double(t.d) * p.y + double(t.f)};
}

/// Whether the clip's guard takes the stroker's test on a closed run from local `a` to local `b`
/// under `m` (curve_clip.h, the closure): unless both ends, narrowed to float32 and imaged through
/// the transform the snapshot writes (narrowed_transform), lie beyond three quarters of the box
/// `half` on one side of one axis, each by more than 2^-20 of the magnitudes its image sums, where
/// the chord between them stays off the frame. Tested where an end does not hold
/// in float32 or an image's magnitudes leave float32's range.
bool guard_tests_run(const Mat4& m, const std::array<double, 2>& a, const std::array<double, 2>& b,
                     const std::array<double, 2>& half) {
  for (double v : {a[0], a[1], b[0], b[1]})
    if (!std::isfinite(float(v))) return true;
  const curve::Affine t = narrowed_transform(m);
  const curve::Point na{float(a[0]), float(a[1])}, nb{float(b[0]), float(b[1])};
  const auto sum = [&](const curve::Point& n, int k) {
    return k ? std::abs(double(t.b) * n.x) + std::abs(double(t.d) * n.y) + std::abs(double(t.f))
             : std::abs(double(t.a) * n.x) + std::abs(double(t.c) * n.y) + std::abs(double(t.e));
  };
  const std::array<double, 2> ia = placed(t, na), ib = placed(t, nb);
  bool off = false;
  for (int k = 0; k < 2; ++k) {
    const double sa = sum(na, k), sb = sum(nb, k);
    if (!(sa <= std::numeric_limits<float>::max() && sb <= std::numeric_limits<float>::max())) return true;
    const double edge = 0.75 * half[std::size_t(k)];
    if (!std::isfinite(edge)) continue;
    const double ta = edge + 0x1p-20 * sa, tb = edge + 0x1p-20 * sb;
    const double xa = ia[std::size_t(k)], xb = ib[std::size_t(k)];
    off = off || (xa >= ta && xb >= tb) || (xa <= -ta && xb <= -tb);
  }
  return !off;
}

/// The closed form of a chord's cut (curve_clip.h's closure), from its authored piece `A` (the
/// chord cut with nothing closed) and its closing piece `C` (the chord reversed, cut alike): the
/// two joined at the chord's first end where it lies in the box (`a_in`: C ends there and A starts
/// there, so C's run then A's, one run), continued at its last end where that does (`b_in`), else
/// one run each, A's first. Either alone where the other is not drawn.
EvaluatedPath closed_form(const EvaluatedPath& A, const EvaluatedPath& C, bool a_in, bool b_in) {
  if (A.verbs.empty()) return C;
  if (C.verbs.empty()) return A;
  EvaluatedPath o;
  if (a_in) {
    o.verbs = {std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo), std::uint8_t(V::LineTo)};
    o.points = {C.points[0], C.points[1], A.points[0], A.points[1], A.points[2], A.points[3]};
  } else if (b_in) {
    o.verbs = {std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo), std::uint8_t(V::LineTo)};
    o.points = {A.points[0], A.points[1], A.points[2], A.points[3], C.points[2], C.points[3]};
  } else {
    o = A;
    o.verbs.insert(o.verbs.end(), C.verbs.begin(), C.verbs.end());
    o.points.insert(o.points.end(), C.points.begin(), C.points.end());
  }
  return o;
}

/// The adversarial sweep, at four frame sizes (half extents 1e-16, 0.1, the default
/// composition's and 3e18 high, each 16:9): every chord, equal ends included, between
/// local points whose images are (near) a set of world coordinates in half extents (the
/// edges and their neighbours, 2, 3, 5e5 and 5e11 half extents, just under the far ratio
/// and twice it, and 1), through twenty matrices: diagonal ones, rotations (45 degrees,
/// and 0.3 rad), the shear above, a reflection, a rotation with unequal scales; each new
/// one also scaled by 1000 and under a far translation undone by a local offset. Local
/// points through the full affine inverse. Against a double-double and exact-expansion
/// reference, on every input (curve_clip.h's bounds): (i) what is written is finite in
/// float32, and its exact image lies outside the box by at most kOutside units; (ii) on
/// the original segment, its image off the exact chord's line by at most kOffChord units
/// at the point; (iii) nothing where both ends lie beyond one edge or both are far, and,
/// with neither end far, nothing for a chord wholly outside the box widened by the
/// bound; an original end the outcodes put in the box is written as it is; (iv) each end
/// of what is written is what the reference designates: where the exact interval ends at
/// a crossing, the written point lies within kBound units of that edge, along its axis;
/// order: the written piece runs in the segment's direction; (v) nothing in view
/// dropped, where the unit at the box is under its margin over the frame: the exact
/// chord's part in the box, less 5 units and twice the rounding of its ends' images on
/// every side, lies within what is written. All of these on the chord's authored piece (cut
/// with nothing closed); and the closure: where the clip cut the chord and the stroker closes
/// it whole, the drawn cut is the closed form of the authored piece and of the chord reversed,
/// cut alike (curve_clip.h), else the authored piece itself. Every failure is counted, the
/// first named, and the sweep runs on.
struct Sweep {
  std::size_t segments = 0, both_far = 0;
  std::size_t grown_drops = 0;     // segments the clip's grown-box comparison dropped
  std::size_t bounds_checked = 0, bounds_differ = 0;  // the clip's returned bounds against a pass's
  std::size_t nonfinite_written = 0;  // coordinates the clip wrote that are not finite (the pass skipped them)
  std::string drops_by_matrix;     // where they were
  std::size_t ordinary = 0, ordinary_drops = 0;  // in the ordinary range, and dropped there
  std::string ordinary_drop_at;
  double largest_image = 0;        // a written point's binary64 image, in half extents
  double largest_ordinary_image = 0;  // the same, over the ordinary range
  double worst_factor = 0;         // the combination term's factor the points need (2^-104 units)
  std::string worst_factor_at;
  double worst_outside = 0;       // in units, over every point written
  double worst_displacement = 0;  // in units, over every cut written
  double worst_off_chord = 0;     // in units, over every point written
  double worst_outside_world = 0;  // in world units
  std::string worst_outside_world_at;
  Tally outside{"(i) outside the box, units"}, off{"(ii) off the chord, units"},
      displaced{"(iv) from the designated crossing's edge, world units"},
      ends{"(iv) a designated end of the chord not written as it is"},
      backwards{"order: written backwards, world units"}, dropped{"(v) a piece in view dropped whole"},
      short_{"(v) in view not covered, world units along the chord"},
      grown{"a written point's binary64 image beyond the grown box, half extents"},
      failed{"a property every chord holds (its first failure named)"},
      closure{"the closure: the drawn cut is not the closed form of its authored and closing pieces"};
  std::size_t closed = 0;  // chords the stroker closes whose drawn cut has its closing piece
  std::size_t reopened = 0;  // chords the stroker closes written open: their closed run's ends close
  void run(const std::array<double, 2>& half, const std::string& size);
};

void Sweep::run(const std::array<double, 2>& half, const std::string& size) {
  // In half extents, per axis.
  const double near_far = kFarRatio * (1 - 0x1p-20), beyond_far = 2 * kFarRatio;
  std::vector<double> xs, ys;
  for (int k = 0; k < 2; ++k) {
    const double h = half[std::size_t(k)];
    auto& v = k == 0 ? xs : ys;
    v = {0, 1, h, std::nextafter(h, 0.0), std::nextafter(h, 1e300), 2 * h, 3 * h, 5e5 * h, 5e11 * h, near_far * h,
         beyond_far * h};
    const std::size_t n = v.size();
    for (std::size_t i = 1; i < n; ++i) v.push_back(-v[i]);
  }
  struct Case {
    std::string name;
    Mat4 m;
  };
  std::vector<Case> cases;
  {
    Mat4 m = kIdentity;
    cases.push_back({"identity", m});
    m[12] = 2000;
    cases.push_back({"translation", m});
    m = kIdentity;
    m[0] = m[5] = 1000;
    cases.push_back({"scale", m});
    m[12] = 2000, m[13] = -2000;
    cases.push_back({"scale and shift", m});
    m = kIdentity;
    m[12] = -1e12, m[13] = -1e12;
    cases.push_back({"local offset", m});
  }
  auto linear = [](double a, double b, double c, double d) {  // x' = a x + c y, y' = b x + d y
    Mat4 m = kIdentity;
    m[0] = a, m[1] = b, m[4] = c, m[5] = d;
    return m;
  };
  const double r = std::sqrt(0.5), t = 0.3, f = 1.4, q = 0.4;
  const std::vector<std::pair<std::string, Mat4>> linears = {
      {"rotation 45", linear(r, r, -r, r)},
      {"rotation 0.3", linear(std::cos(t), std::sin(t), -std::sin(t), std::cos(t))},
      {"shear", linear(1, 1, -1, -5)},
      {"reflection", linear(std::cos(f), std::sin(f), std::sin(f), -std::cos(f))},
      {"rotation, unequal scales", linear(3 * std::cos(q), 3 * std::sin(q), -0.2 * std::sin(q), 0.2 * std::cos(q))}};
  for (const auto& [name, l] : linears) {
    cases.push_back({name, l});
    Mat4 s = l;
    for (int k : {0, 1, 4, 5}) s[std::size_t(k)] *= 1000;
    cases.push_back({name + " x1000", s});
    Mat4 o = l;  // a far translation undone by a local offset of (1e12, -7e11)
    o[12] = -(l[0] * 1e12 + l[4] * -7e11), o[13] = -(l[1] * 1e12 + l[5] * -7e11);
    cases.push_back({name + ", local offset", o});
  }
  // Mixed axes with large coefficients: x' = x / 2, y' = 2^108 (1.5 x - y), and a shear
  // with a 2^60 and a 2^108 coefficient on one axis. A cut's local error, relative to its
  // ends, is multiplied by 2^108 (curve_clip.h's combination term).
  cases.push_back({"mixed 2^108", linear(0.5, 1.5 * 0x1p108, 0, -0x1p108)});
  cases.push_back({"mixed 2^60 and 2^108", linear(0.5, 0x1p60, 0, -0x1p108)});
  EXPECT_EQ(cases.size(), 22u);
  // The ordinary range, where the grown box's comparison drops nothing (curve_clip.h): a
  // frame with half extents between 1 and 1e4, matrix coefficients to 1e6, local
  // coordinates within 1e6 of the node's origin, ends' images within 1e15 of the box.
  const bool ordinary_frame = half[1] >= 1 && half[0] <= 1e4;
  const std::array<double, 2> frame = {half[0] / 256, half[1] / 256};
  for (const Case& c : cases) {
    const std::size_t drops_before = grown_drops;
    const Mat4& m = c.m;
    auto code = [&](const std::array<double, 2>& w) { return outcode_of(w, half); };
    bool ordinary_matrix = ordinary_frame;
    for (int k : {0, 1, 4, 5, 12, 13}) ordinary_matrix = ordinary_matrix && std::abs(m[std::size_t(k)]) <= 1e6;
    const double det = m[0] * m[5] - m[4] * m[1];
    auto local = [&](double x, double y) -> std::array<double, 2> {
      const double u = x - m[12], v = y - m[13];
      return {(m[5] * u - m[4] * v) / det, (-m[1] * u + m[0] * v) / det};
    };
    // The local size of the box's corners: where every cut lies, so the unit of (v)'s shrink.
    double reach = 0;
    for (double sx : {-1.0, 1.0})
      for (double sy : {-1.0, 1.0}) {
        const auto p = local(sx * half[0], sy * half[1]);
        reach = std::max({reach, std::abs(p[0]), std::abs(p[1])});
      }
    std::vector<std::array<double, 2>> pts;
    for (double x : xs)
      for (double y : ys) pts.push_back(local(x, y));
    for (const auto& a : pts)
      for (const auto& b : pts) {
        ++segments;
        const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
        // The chord as drawn, and its authored piece alone: the same cut under a scene map through
        // which the stroker closes nothing (kNoClosure). Every property below but the closure's is
        // the authored piece's; the closure's is that the drawn cut is the closed form of it and the
        // closing piece where the stroker closes the uncut chord, and it alone elsewhere.
        std::size_t drops = 0, drawn_drops = 0;
        Bounds cut_bounds, drawn_bounds;
        const auto drawn = clip_curve(p, bounds_of(*p), m, half, &drawn_drops, &drawn_bounds);
        const auto out = clip_curve(p, bounds_of(*p), m, kNoClosure, half, &drops, &cut_bounds);
        grown_drops += drops;
        // The bounds the clip returns are, bit for bit, a pass's over what it returns (K5.d's
        // switch reads them in that pass's place): the source's own when it is returned whole.
        {
          ++bounds_checked;
          bool differ = false;
          for (const auto& [cut, got] : {std::pair{out, cut_bounds}, std::pair{drawn, drawn_bounds}}) {
            const Bounds want = cut == p ? bounds_of(*p) : bounds_of(*cut);
            differ = differ || std::memcmp(&want, &got, sizeof want) != 0;
            // This reference pass, unlike the one the clip's bounds replace, does not skip a point
            // that is not finite; the clip writes none, which is what lets the two agree.
            if (cut != p)
              for (double v : cut->points) nonfinite_written += !std::isfinite(v);
          }
          bounds_differ += differ;
        }
        const auto world_a = to_world(m, a[0], a[1]), world_b = to_world(m, b[0], b[1]);
        const int c0 = code(world_a), c1 = code(world_b);
        const double size_ab = ends_size(a, b);
        auto where = [&] {
          char s[320];
          std::snprintf(s, sizeof s, "%s, %s (%.17g, %.17g) -> (%.17g, %.17g)", size.c_str(), c.name.c_str(), a[0],
                        a[1], b[0], b[1]);
          return std::string(s);
        };
        // The closure (curve_clip.h): where the clip cut the chord and the stroker closes it whole,
        // the closing edge, the chord reversed, is cut as an authored segment is and joined.
        {
          // Written as it is (both ends kept, bit for bit), the chord is not cut, and the stroker
          // decides its closure itself.
          const double ab[4] = {a[0], a[1], b[0], b[1]};
          const bool uncut =
              out == p || (out->verbs.size() == 2 && std::memcmp(out->points.data(), ab, sizeof ab) == 0);
          const bool closes = !uncut && std::memcmp(&a, &b, sizeof a) != 0 && stroker_closes_chord(m, a, b);
          EvaluatedPath want = *out;
          if (closes) {
            const auto reversed = polyline({{V::MoveTo, b}, {V::LineTo, a}});
            const auto C = clip_curve(reversed, bounds_of(*reversed), m, kNoClosure, half);
            want = closed_form(*out, *C, c0 == 0, c1 == 0);
            // One run of three points (an end in the box): where the stroker closes its ends, two
            // cuts, and the chord between them can reach the frame, the clip writes the authored
            // piece alone (curve_clip.h, the closure). Two cuts on one edge of the box keep it,
            // unless narrowing moves one off it (guard_tests_run).
            if (!out->verbs.empty() && !C->verbs.empty() && (c0 == 0 || c1 == 0)) {
              const std::array<double, 2> e0 = c0 == 0 ? std::array<double, 2>{C->points[0], C->points[1]}
                                                       : std::array<double, 2>{out->points[0], out->points[1]};
              const std::array<double, 2> e1 = c0 == 0 ? std::array<double, 2>{out->points[2], out->points[3]}
                                                       : std::array<double, 2>{C->points[2], C->points[3]};
              if (guard_tests_run(m, e0, e1, half) && stroker_closes_chord(m, e0, e1)) want = *out, ++reopened;
            }
            closed += want.verbs.size() > out->verbs.size();
          }
          if (drawn->verbs != want.verbs || drawn->points.size() != want.points.size() ||
              (!want.points.empty() &&
               std::memcmp(drawn->points.data(), want.points.data(), want.points.size() * sizeof(double)) != 0))
            closure.note(1, where());
        }
        const double dx = b[0] - a[0], dy = b[1] - a[1];
        const double len = std::hypot(dx, dy);
        const bool in_ordinary = ordinary_matrix && size_ab <= 1e6 &&
                                 std::max({std::abs(world_a[0]) - half[0], std::abs(world_a[1]) - half[1],
                                           std::abs(world_b[0]) - half[0], std::abs(world_b[1]) - half[1]}) <= 1e15;
        if (in_ordinary) {
          ++ordinary;
          if (drops) ++ordinary_drops, ordinary_drop_at = where();
        }
        // The factor of the segment's term that the fine bounds need beyond the unit at the
        // point (measured; kTermFactor states it).
        auto need = [&](double excess, double row) {
          const double f = excess / row;
          if (f > worst_factor) worst_factor = f, worst_factor_at = where();
        };
        const std::size_t n = out->points.size();
        for (std::size_t i = 0; i < n; i += 2) {
          const double x = out->points[i], y = out->points[i + 1];
          const std::array<double, 2> pt = {x, y};
          // The hard bound: the binary64 image within the grown box.
          {
            const auto w = to_world(m, x, y);
            const double r = std::max(std::abs(w[0]) / half[0], std::abs(w[1]) / half[1]);
            largest_image = std::max(largest_image, r);
            if (in_ordinary) largest_ordinary_image = std::max(largest_ordinary_image, r);
            if (!in_grown(m, x, y, half)) grown.note(r, where());
          }
          // (i) finite in float32, its exact image within kOutside units of the box.
          if (!(std::isfinite(float(x)) && std::isfinite(float(y)))) {
            failed.note(1, where() + ": (i) a point float32 does not hold");
            continue;
          }
          for (int k = 0; k < 2; ++k) {
            const double w = std::abs(value_of(image(m, k, x, y))) - half[std::size_t(k)];
            need(w - kOutside * unit(m, k, x, y), term(m, k, a, b));
            const double o = std::max(0.0, w) / unit_on(m, k, x, y, a, b);
            worst_outside = std::max(worst_outside, o);
            if (w > worst_outside_world) worst_outside_world = w, worst_outside_world_at = where();
            if (o > kOutside) outside.note(o, where());
          }
          // (ii) on the original segment: its parameter in [0, 1], its image off the exact
          // chord's line by no more than kOffChord units at the point itself.
          if (len > 0) {
            const DD t = parameter(a, b, pt);
            if (less(t, DD{-1e-15, 0}) || less(DD{1 + 1e-15, 0}, t)) {
              failed.note(1, where() + ": (ii) a parameter outside [0, 1]");
              continue;
            }
            const double oc = off_chord(m, a, b, pt);
            need(oc - kOffChord * (unit(m, 0, x, y) + unit(m, 1, x, y)), term(m, 0, a, b) + term(m, 1, a, b));
            const double r = oc / (unit_on(m, 0, x, y, a, b) + unit_on(m, 1, x, y, a, b));
            worst_off_chord = std::max(worst_off_chord, r);
            if (r > kOffChord) off.note(r, where());
          } else {
            if (!(x == a[0] && y == a[1])) failed.note(1, where() + ": (ii) a point of a chord of no length moved");
          }
        }
        // (iii) no false stroke: both beyond one edge, or both far (curve_clip.h's far
        // rule, on the same binary64 images), writes nothing; nothing more is asked of it.
        if (c0 & c1) {
          if (!out->verbs.empty()) failed.note(1, where() + ": (iii) written where nothing is");
          continue;
        }
        const bool far_a = far(world_a, half), far_b = far(world_b, half);
        if ((far_a && far_b) || extreme(world_a, half) || extreme(world_b, half)) {
          ++both_far;
          if (!out->verbs.empty()) failed.note(1, where() + ": (iii) written where nothing is");
          continue;
        }
        // A segment the grown box dropped writes nothing; nothing more is asked of it (its cut's
        // binary64 image lay beyond the grown box: curve_clip.h; coverage is promised only
        // where that cannot happen, (v)'s condition).
        if (drops) {
          if (!out->verbs.empty()) failed.note(1, where() + ": (iii) written where nothing is");
          continue;
        }
        // An original end in the box (its outcode 0) is written as it is.
        if (c0 == 0) {
          if (out->verbs.empty() || !(out->points[0] == a[0] && out->points[1] == a[1])) {
            failed.note(1, where() + ": the first end, in the box, not written as it is");
            continue;
          }
        }
        if (c1 == 0) {
          if (out->verbs.empty() || !(out->points[n - 2] == b[0] && out->points[n - 1] == b[1])) {
            failed.note(1, where() + ": the last end, in the box, not written as it is");
            continue;
          }
        }
        if (len == 0) continue;
        // A chord wholly outside the box widened by the bound writes nothing, where neither
        // end is far: an end r half extents out is held in double-double to about 2^-54 r
        // units, so beyond the far ratio a grazing chord's decision may be a few units off.
        if (c0 && c1 && !far_a && !far_b &&
            !visible(m, a, b, {half[0] + kOutside * unit_on(m, 0, reach, reach, a, b),
                               half[1] + kOutside * unit_on(m, 1, reach, reach, a, b)}))
          if (!out->verbs.empty()) failed.note(1, where() + ": (iii) written where nothing is");
        // (iv) each end of the written piece against the reference's designation of the
        // exact interval's end on that side: the chord's own end (written as it is where its
        // outcode is 0, asserted above; an end only its image's rounding put outside is cut,
        // and (i) bounds that cut), or a crossing of an edge (axis, side), which the written
        // point lies on to kBound units, whether or not it is an original end.
        const auto ref = crossing(m, a, b, half);
        if (ref && n == 4)
          for (int e = 0; e < 2; ++e) {
            const std::array<double, 2> pt = {out->points[std::size_t(2 * e)], out->points[std::size_t(2 * e + 1)]};
            const int k = ref->axis[e];
            if (k < 0) {
              if ((e == 0 ? c0 : c1) == 0 && pt != (e == 0 ? a : b)) ends.note(1, where());
              continue;
            }
            const double d =
                std::abs(value_of(sub(image(m, k, pt[0], pt[1]), DD{ref->side[e] * half[std::size_t(k)], 0})));
            need(d - kBound * unit(m, k, pt[0], pt[1]), term(m, k, a, b));
            const double units = d / unit_on(m, k, pt[0], pt[1], a, b);
            worst_displacement = std::max(worst_displacement, units);
            if (units > kBound) displaced.note(d, where());  // in world units
          }
        // Order: the written piece runs in the segment's own direction (a trim starts where
        // the curve does).
        if (n == 4) {
          const DD t0 = parameter(a, b, {out->points[0], out->points[1]}),
                   t1 = parameter(a, b, {out->points[2], out->points[3]});
          if (less(t1, t0)) {
            // Reversed: allowed only within the bound, where both cuts round onto about one
            // point (a piece shorter than a unit; curve_clip.h).
            const auto w0 = to_world(m, out->points[0], out->points[1]), w1 = to_world(m, out->points[2], out->points[3]);
            const double length = std::hypot(w1[0] - w0[0], w1[1] - w0[1]);
            const double u = unit_on(m, 0, out->points[2], out->points[3], a, b) +
                             unit_on(m, 1, out->points[2], out->points[3], a, b);
            if (length > kBound * u) backwards.note(length, where());  // in world units
          }
        }
        // (v) the exact chord's part in the shrunk box lies within what is written, where
        // the local doubles can say so: the unit at the box under its margin over the frame
        // (curve_clip.h's domain; beyond it, LocalDoublesCoarserThanTheMarginCannotCoverTheFrame).
        // And where a cut on the edge to the bound lies in the grown box, so the comparison
        // keeps it (curve_clip.h's coverage clause).
        bool coverable = true;
        for (int k = 0; k < 2; ++k) {
          const double u = unit_on(m, k, reach, reach, a, b), h = half[std::size_t(k)];
          coverable = coverable && u < h - frame[std::size_t(k)] && 2 * u < (kGrown - 1) * h;
        }
        if (!coverable) continue;
        const auto shrunk = shrunk_box(m, half, a, b, reach);
        const auto in = visible(m, a, b, shrunk);
        if (!in) continue;
        if (out->verbs.size() != 2u) {
          dropped.note(1, where());
          continue;
        }
        const DD t0 = parameter(a, b, {out->points[0], out->points[1]}),
                 t1 = parameter(a, b, {out->points[2], out->points[3]});
        const double world_length = std::hypot(world_b[0] - world_a[0], world_b[1] - world_a[1]);
        if (less((*in)[0], t0)) short_.note(value_of(sub(t0, (*in)[0])) * world_length, where() + " starts late");
        if (less(t1, (*in)[1])) short_.note(value_of(sub((*in)[1], t1)) * world_length, where() + " ends early");
      }
    if (grown_drops > drops_before)
      drops_by_matrix += c.name + " " + std::to_string(grown_drops - drops_before) + ", ";
  }
}

TEST(CurveClip, TheSweepHoldsEveryProperty) {
  const std::pair<const char*, std::array<double, 2>> sizes[] = {
      {"half 1e-16", {1e-16 * 16 / 9, 1e-16}},
      {"half 0.1", {0.1 * 16 / 9, 0.1}},
      {"half 8", {8.0 * 16 / 9, 8}},
      {"default", curve_clip_half_extents({8.0 * 16 / 9, 8})},
      {"half 3e18", {3e18 * 16 / 9, 3e18}},
  };
  std::string record;
  std::size_t ordinary = 0;
  for (const auto& [name, half] : sizes) {
    Sweep w;
    w.run(half, name);
    if (HasFatalFailure()) return;
    char row[1600];
    std::snprintf(row, sizeof row,
                  "%s: %zu segments (%zu both far, %zu dropped by the grown box: %s%zu ordinary; %zu drawn with "
                  "their closing piece, %zu written open as their closed run would close), worst outside %.3g, "
                  "from the edge %.3g, off the chord %.3g units; largest image %.9g half extents (%.17g in the "
                  "ordinary range); term factor %.3g at %s; worst outside %.3g world at %s. ",
                  name, w.segments, w.both_far, w.grown_drops, w.drops_by_matrix.c_str(), w.ordinary, w.closed,
                  w.reopened, w.worst_outside,
                  w.worst_displacement,
                  w.worst_off_chord, w.largest_image, w.largest_ordinary_image, w.worst_factor, w.worst_factor_at.c_str(),
                  w.worst_outside_world,
                  w.worst_outside_world_at.c_str());
    record += row;
    ordinary += w.ordinary;
    EXPECT_GT(w.segments, 4200000u);
    EXPECT_GT(w.both_far, 0u);
    EXPECT_EQ(w.bounds_checked, w.segments);
    EXPECT_EQ(w.bounds_differ, 0u) << name << ": the clip's bounds differ from a pass over its cut";
    EXPECT_EQ(w.nonfinite_written, 0u) << name << ": the clip wrote coordinates that are not finite";
    EXPECT_EQ(w.ordinary_drops, 0u) << name << ": the grown box dropped " << w.ordinary_drops
                                    << " segments in the ordinary range, as at " << w.ordinary_drop_at;
    EXPECT_GT(w.closed, 0u) << name << ": no chord the stroker closes drew its closing piece";
    for (const Tally* t : {&w.outside, &w.off, &w.displaced, &w.ends, &w.backwards, &w.dropped, &w.short_, &w.grown,
                           &w.failed, &w.closure})
      EXPECT_EQ(t->n, 0u) << name << ": " << t->what << ": " << t->n << " inputs, the worst " << t->worst << " at "
                          << t->at;
  }
  EXPECT_GT(ordinary, 1000000u);
  RecordProperty("by_frame_size", record);
}

// ------------------------------------------------------------------ through the evaluator

/// Node `node`'s path as the snapshot draws it, before narrowing (drawn_path), for a draw that
/// carries no scene map (its transform's: draw_scene_map): the scene itself holds the whole curve.
std::shared_ptr<const EvaluatedPath> drawn(const SceneEvaluator& e, const EvaluatedScene& sc, std::uint32_t node) {
  return drawn_path(impl_of(e), sc.nodes[node], node, draw_scene_map(sc.nodes[node].world, nullptr));
}

/// The evaluator with `node`'s curve drawn as it is, never cut to the box.
void draw_whole(SceneEvaluator& e, std::uint32_t node) {
  const_cast<SceneEvaluator::Impl&>(impl_of(e)).nodes[node].clipped_curve = false;
}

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
  // polyline reaches 1e8 units. Drawn, nothing lies beyond 2^7 frame heights; the plot
  // is complete and draws, and the scene's bounds are the whole curve's.
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * (12.0 / 14.0), (1.0 / t) * 0.75, -7, 7);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const auto held = drawn(*e, sc, plot);  // a cut is its only owner
  const auto& path = *held;
  EXPECT_TRUE(path.complete);
  const auto reach = world_reach(path, sc.nodes[plot].world);
  EXPECT_EQ(reach[1], 128 * 8.0);
  EXPECT_LE(reach[0], 128 * 8.0 * 16 / 9);
  EXPECT_EQ(std::count(path.verbs.begin(), path.verbs.end(), std::uint8_t(V::MoveTo)), 2);
  const auto whole = world_reach(*sc.nodes[plot].geometry.path, sc.nodes[plot].world);
  EXPECT_GT(whole[1], 1e7);
  EXPECT_EQ(sc.nodes[plot].bounds.max[1], whole[1]);
  ir::Diagnostics d;
  EXPECT_TRUE(e->snapshot(0, {1}, d)) << messages(d);
}

TEST(CurveClip, APlotInsideTheBoxKeepsItsHeldSampling) {
  Package s;
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, sin(t), -7, 7);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const auto first = sc.nodes[plot].geometry.path;
  EXPECT_EQ(e->evaluate(e->grid().frame_start(3)).nodes[plot].geometry.path.get(), first.get());
  EXPECT_EQ(drawn(*e, sc, plot).get(), first.get());  // the fast return: the sampling itself
}

TEST(CurveClip, AnUnresolvedPlotStaysUnresolved) {
  // An oscillation the budget cannot resolve, a million units tall: drawn with what is to be said of
  // it, the clip notwithstanding; and one of which nothing is finite.
  for (const bool drawn : {true, false}) {
    Package s;
    const E t = s.b.param(0);
    const auto plot = s.curve(0, t, drawn ? sin(t * std::ldexp(std::numbers::pi, 20)) * 1e6 : no_finite_point(t), 0, 1);
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    EXPECT_FALSE(e->evaluate(0).nodes[plot].geometry.path->complete);
    ir::Diagnostics d;
    EXPECT_TRUE(e->snapshot(0, {1}, d));
    EXPECT_NE(messages(d).find(drawn ? "PLOT_APPROXIMATE" : "PLOT_EMPTY"), std::string::npos) << messages(d);
  }
}

/// K5.d's three clipped-plot fixtures (k5d_clip_fixtures.h), frame by frame: the bounds drawn_path
/// returns with the cut, bit-equal to a pass over the cut (the plot's local bounds where it is drawn
/// whole), so a writer deciding the switch from them decides as one taking the pass; and the form
/// each frame takes, for the record.
struct FixtureForms {
  std::vector<bool> plain;  // overlay_keeps_plain at each frame, on drawn_path's bounds
  std::vector<bool> switched;  // whether the writer's own snapshot of the frame passed the switch
  std::vector<bool> cut;    // whether the frame's plot is cut (not its sampling itself)
  std::vector<double> magnitude;
};
FixtureForms fixture_forms(K5dClipFixture (*make)(Package&)) {
  FixtureForms out;
  Package s;
  const K5dClipFixture f = make(s);
  auto b = build(s);
  EXPECT_TRUE(b);
  if (!b) return out;
  auto e = evaluator(*b);
  EXPECT_TRUE(e);
  if (!e) return out;
  for (std::uint32_t k = 0; k < f.frames; ++k) {
    const std::int64_t t = e->grid().frame_start(k);
    const EvaluatedScene sc = e->evaluate(t);
    const EvaluatedNode& n = sc.nodes[f.plot];
    Bounds got;
    const auto cut = drawn_path(impl_of(*e), n, f.plot, draw_scene_map(n.world, nullptr), &got);
    EXPECT_TRUE(cut) << k;
    if (!cut) return out;
    const Bounds want = cut == n.geometry.path ? n.local_bounds : bounds_of(*cut);
    EXPECT_EQ(std::memcmp(&want, &got, sizeof want), 0) << "frame " << k;
    out.plain.push_back(overlay_keeps_plain(affine2(n.world), got));
    out.cut.push_back(cut != n.geometry.path);
    out.magnitude.push_back(overlay_magnitude(affine2(n.world), got));
    ir::Diagnostics d;
    const std::uint64_t before = switched_draws(*e);
    EXPECT_TRUE(e->snapshot(k, {1}, d)) << "frame " << k << ": " << messages(d);
    out.switched.push_back(switched_draws(*e) > before);
    // The writer decides as the bounds drawn_path returns say it should.
    EXPECT_EQ(out.switched.back(), !out.plain.back()) << "frame " << k;
  }
  return out;
}

TEST(CurveClip, K5dFixtureTheYEdgeTieTakesOneFormAtEveryFrame) {
  const FixtureForms r = fixture_forms(k5d_y_edge_tie);
  ASSERT_EQ(r.plain.size(), 4u);
  for (std::size_t k = 0; k < r.plain.size(); ++k) {
    EXPECT_TRUE(r.cut[k]) << k;
    EXPECT_EQ(r.magnitude[k], kRebaseM0) << k;  // exactly at the switch: plain
    EXPECT_TRUE(r.plain[k]) << k;
    EXPECT_FALSE(r.switched[k]) << k;
  }
  char m[64];
  std::snprintf(m, sizeof m, "%a", r.magnitude[0]);
  RecordProperty("form", r.plain[0] ? "plain" : "re-based");
  RecordProperty("magnitude", m);
}

TEST(CurveClip, K5dFixtureThePannedCrossingIsPlainThenReBased) {
  const FixtureForms r = fixture_forms(k5d_panned_crossing);
  ASSERT_EQ(r.plain.size(), 21u);
  EXPECT_TRUE(r.plain.front());
  EXPECT_FALSE(r.cut.front());
  EXPECT_FALSE(r.plain.back());
  EXPECT_TRUE(r.cut.back());
  for (std::size_t k = 0; k < r.plain.size(); ++k) {  // plain through frame 10, re-based from 11
    EXPECT_EQ(r.plain[k], k < 11) << k;
    EXPECT_EQ(r.switched[k], k >= 11) << k;
  }
}

TEST(CurveClip, K5dFixtureTheTurnedWorldIsCutAndDecidedFromTheCutsBounds) {
  const FixtureForms r = fixture_forms(k5d_turned_world);
  ASSERT_EQ(r.plain.size(), 4u);
  for (std::size_t k = 0; k < r.plain.size(); ++k) {
    EXPECT_TRUE(r.cut[k]) << k;
    EXPECT_FALSE(r.plain[k]) << k;
    EXPECT_TRUE(r.switched[k]) << k;
  }
}

TEST(CurveClip, TheCutFollowsAParentTheTimelineMoves) {
  // A static traced curve and a SampledCurve under a group whose translation is tweened
  // by 500 units: each is drawn cut differently at two times, while the scene holds the
  // same whole curve at both (the traced one sampled once, at rest: its held sampling).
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
    EXPECT_EQ(at0.nodes[node].geometry.path.get(), at10.nodes[node].geometry.path.get()) << node;
    const auto c0 = drawn(*e, at0, node), c1 = drawn(*e, at10, node);  // a cut is its only owner
    const auto& p0 = *c0;
    const auto& p1 = *c1;
    EXPECT_NE(p0.points, p1.points) << node;
    EXPECT_EQ(world_reach(p0, at0.nodes[node].world)[1], 1024) << node;
    EXPECT_EQ(world_reach(p1, at10.nodes[node].world)[1], 1024) << node;
  }
}

TEST(CurveClip, ADashedPoleKeepsItsDashesAsTheViewMoves) {
  // A dash is laid along the whole curve (curve_clip.h): a dashed 1/x is not clipped, so
  // its dashes, in local coordinates, are the same bytes wherever the view is. Under a
  // parent tweened by 3000 units (several boxes' worth of frames), at two times.
  Package s;
  const auto iv = s.frames(10, "move");
  s.t().root = s.seq({iv});
  const auto group = s.group();
  s.tween(group, P::Translation, iv, constant({0, 0, 0}), constant({0, 3000, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(group, t, 1.0 / t, -3, 3);
  S::DashT dash;
  dash.count = 40;
  dash.ratio = 0.5;
  s.pkg->composition->nodes[plot]->kind.AsPath2D()->dash = std::make_unique<S::DashT>(std::move(dash));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene at0 = e->evaluate(0), at10 = e->evaluate(e->grid().frame_start(10));
  const auto c0 = drawn(*e, at0, plot), c1 = drawn(*e, at10, plot);
  const auto& p0 = *c0;
  const auto& p1 = *c1;
  EXPECT_EQ(std::count(p0.verbs.begin(), p0.verbs.end(), std::uint8_t(V::MoveTo)), 40);
  EXPECT_EQ(p0.verbs, p1.verbs);
  EXPECT_EQ(p0.points, p1.points);
  // Not clipped: its points reach far beyond the box (1/x near its pole).
  EXPECT_GT(world_reach(p0, at0.nodes[plot].world)[1], 1e6);
}

// ---- a trimmed curve is cut after its trim, and the closure holds through the evaluator

/// The overlay's stroke draws at step `k` of a snapshot (none where the step's draws are absent: the
/// packer leaves an empty vector out). The snapshot must hold bytes.
std::vector<const S::Draw2D*> stroke_draws(const std::vector<std::uint8_t>& bytes, std::uint32_t k = 0) {
  std::vector<const S::Draw2D*> out;
  EXPECT_FALSE(bytes.empty());
  if (bytes.empty()) return out;
  if (const auto* draws = root(bytes).overlay()->steps()->Get(k)->draws())
    for (const S::Draw2D* d : *draws)
      if (d->stroke()) out.push_back(d);
  return out;
}
/// The draws point into the snapshot, so a temporary one would leave them dangling.
std::vector<const S::Draw2D*> stroke_draws(std::vector<std::uint8_t>&&, std::uint32_t = 0) = delete;

/// The subpaths of a draw's inline geometry.
std::size_t subpaths_of(const S::Draw2D& d) {
  const auto* g = d.geometry_as_InlinePath();
  if (!g) return 0;
  return std::size_t(std::count(g->verbs()->begin(), g->verbs()->end(), std::uint8_t(V::MoveTo)));
}

/// How often `p` holds the point `q` as a vertex inside a run, and as a run's end.
std::pair<int, int> seam_in(const EvaluatedPath& p, std::array<double, 2> q) {
  int inner = 0, ends = 0;
  for (std::size_t b = 0; b < p.verbs.size();) {
    std::size_t e = b + 1;
    while (e < p.verbs.size() && p.verbs[e] == std::uint8_t(V::LineTo)) ++e;
    for (std::size_t k = b; k < e; ++k)
      if (p.points[2 * k] == q[0] && p.points[2 * k + 1] == q[1]) ++(k == b || k + 1 == e ? ends : inner);
    b = e;
  }
  return {inner, ends};
}

TEST(CurveClip, ATrimmedPoleCurveIsCutAfterItsTrimAndADashedOneIsNot) {
  // The plot-reveal note's trap (6.3): a reveal tracks a plot's trim, and the clip left every
  // trimmed curve whole, so 1/x's far points (about 1e8 units) reached the snapshot, past what the
  // CPU reference draws. A trimmed curve is cut after its trim: nothing drawn passes the box while
  // the trimmed curve itself reaches 1e7. A dashed one, trimmed or not, stays whole
  // (ADashedPoleKeepsItsDashesAsTheViewMoves).
  auto make = [](Package& s, bool dashed) {
    const auto iv = s.frames(10, "reveal");
    s.t().root = s.seq({iv, s.frames(2)});
    const E t = s.b.param(0);
    const auto plot = s.curve(0, t * (12.0 / 14.0), (1.0 / t) * 0.75, -7, 7);
    k5d_clip_detail::stroke(s, plot);
    s.tween(plot, P::TrimEnd, iv, constant({0}), constant({1}));
    if (dashed) {
      S::DashT dash;
      dash.count = 40;
      dash.ratio = 0.5;
      s.pkg->composition->nodes[plot]->kind.AsPath2D()->dash = std::make_unique<S::DashT>(std::move(dash));
    }
    return plot;
  };
  Package s;
  const auto plot = make(s, false);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  EXPECT_TRUE(impl_of(*e).nodes[plot].clipped_curve);
  for (std::uint32_t k : {3u, 6u, 9u, 10u, 11u}) {
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(k));
    const auto held = drawn(*e, sc, plot);
    EXPECT_LE(world_reach(*held, sc.nodes[plot].world)[1], 128 * 8.0) << k;
    if (k >= 6) EXPECT_GT(world_reach(*sc.nodes[plot].geometry.path, sc.nodes[plot].world)[1], 1e7) << k;
    ir::Diagnostics d;
    EXPECT_TRUE(e->snapshot(k, {1}, d)) << k << ": " << messages(d);
  }
  Package dashed;
  const auto dplot = make(dashed, true);
  auto db = build(dashed);
  ASSERT_TRUE(db);
  auto de = evaluator(*db);
  ASSERT_TRUE(de);
  EXPECT_FALSE(impl_of(*de).nodes[dplot].clipped_curve);
}

/// The plot-reveal note's closed loop (6.4): from its seam (-2, -1) up and out to about k units, back
/// from the right, and ending on the seam, which both ends are exactly (u = 1 - t^2 is 0 at t = -1
/// and at 1). At k = 1000 it leaves the box.
std::uint32_t seam_loop(Package& s, std::uint32_t parent, double k) {
  const E t = s.b.param(0);
  const E u = 1.0 - t * t;
  const auto n = s.curve(parent, -2.0 + k * u * (1.0 + t), -1.0 + k * u * (1.0 - t), -1, 1);
  k5d_clip_detail::stroke(s, n);
  return n;
}

TEST(CurveClip, AClosedLoopKeepsItsSeamThroughTheClipInEveryMode) {
  // The closing join (the plot-reveal note's 6.4), stroked, in each mode: untrimmed; under a trim
  // held whole after a reveal; under a partial trim whose visible part ends on its start (a sampled
  // square traced twice, trimmed to its first half); a circle whose ends are one point only to
  // rounding (sin 2 pi); and under a view group panned off the plot's origin, where the draw is
  // re-based (K5.d) and its seam in the frame. The drawn path holds the seam as a vertex inside one
  // run and ends at no seam, and the stroke draw is one subpath, so the stroker joins the corner.
  auto check = [](Package& s, std::uint32_t plot, std::int64_t frame, std::array<double, 2> seam, bool rebased,
                  const char* what, int seam_vertices = 1) {
    SCOPED_TRACE(what);
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    ASSERT_TRUE(impl_of(*e).nodes[plot].clipped_curve);
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(frame));
    const EvaluatedPath& whole = *sc.nodes[plot].geometry.path;
    ASSERT_GE(whole.points.size(), 4u);
    ASSERT_TRUE(curve::manim_points_equal_2d(whole.points[0], whole.points[1], whole.points[whole.points.size() - 2],
                                             whole.points.back()));
    if (seam_vertices == 2) {
      const std::size_t n = whole.points.size();
      ASSERT_EQ(whole.points[n - 4], whole.points[n - 2]);
      ASSERT_EQ(whole.points[n - 3], whole.points[n - 1]);
    }
    const auto held = drawn(*e, sc, plot);
    EXPECT_NE(held, sc.nodes[plot].geometry.path);  // cut
    const auto [inner, ends] = seam_in(*held, seam);
    EXPECT_EQ(inner, seam_vertices);
    EXPECT_EQ(ends, 0);
    const std::uint64_t before = switched_draws(*e);
    const auto bytes = snapshot_of(*e, frame);
    EXPECT_EQ(switched_draws(*e) > before, rebased);
    const auto draws = stroke_draws(bytes);
    ASSERT_EQ(draws.size(), 1u);
    EXPECT_EQ(subpaths_of(*draws[0]), 1u);
  };
  {
    Package s;
    s.t().root = s.frames(2);
    check(s, seam_loop(s, 0, 1000), 0, {-2, -1}, false, "untrimmed");
  }
  {
    Package s;
    const auto iv = s.frames(10, "reveal");
    s.t().root = s.seq({iv, s.frames(5)});
    const auto plot = seam_loop(s, 0, 1000);
    s.tween(plot, P::TrimEnd, iv, constant({0}), constant({1}));
    check(s, plot, 12, {-2, -1}, false, "a trim held whole after a reveal");
  }
  {
    Package s;
    s.t().root = s.frames(2);
    std::vector<double> xy;
    const double square[5][2] = {{0, 0}, {0, 2048}, {2048, 2048}, {2048, 0}, {0, 0}};
    for (int lap = 0; lap < 2; ++lap)
      for (int k = lap; k < 5; ++k) xy.insert(xy.end(), {square[k][0] - 2, square[k][1] - 1});
    const auto plot = s.sampled(0, 0, 1, 2, xy);
    k5d_clip_detail::stroke(s, plot);
    s.base(plot, P::TrimEnd, constant({0.5}));
    // The trim ends on a vertex and writes it twice (its last piece is of zero length, which the
    // stroker skips), so the seam is two coincident vertices inside the run.
    check(s, plot, 0, {-2, -1}, false, "a partial trim ending on its start", 2);
  }
  {
    Package s;
    s.t().root = s.frames(2);
    const E t = s.b.param(0);
    const auto plot = s.curve(0, (1.0 - 2000.0) + 2000.0 * cos(t), 2000.0 * sin(t), 0, 2 * std::numbers::pi);
    k5d_clip_detail::stroke(s, plot);
    check(s, plot, 0, {1, 0}, false, "a circle closed to rounding");
  }
  {
    Package s;
    s.t().root = s.frames(2);
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.base(view, P::Translation, constant({0.5, 1.5, 0}));
    check(s, seam_loop(s, view, 1000), 0, {-2, -1}, true, "under a panned view group");
  }
}

TEST(CurveClip, ATrimmedCurveUnderAMovingViewDrawsAsTheSameVisiblePolylineUntrimmed) {
  // The plot-reveal note's A2e, by its E6b method: 1/x under a view group panned up 1,000 units over
  // 20 frames while its TrimEnd rises from 0.05 to 1, so its cut moves with the trim and crosses
  // K5.d's switch (plain, then re-based). At every frame the snapshot draws what that frame draws
  // of a SampledCurve holding the frame's trimmed polyline, untrimmed (a NaN row between runs).
  const double nan = std::numeric_limits<double>::quiet_NaN();
  auto make = [nan](Package& s, const std::vector<double>* xy) {
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    const auto pan = s.frames(20);
    s.t().root = s.seq({pan, s.frames(1)});
    s.tween(view, P::Translation, pan, constant({0, 0, 0}), constant({0, 1000, 0}));
    std::uint32_t plot;
    if (xy) {
      plot = s.sampled(view, 0, 1, 2, *xy);
    } else {
      // 1/x in 4,000 points, dense at the pole: x = 7 s^3, a point's distance from it 3e-9 and more.
      std::vector<double> graph;
      for (int k = 0; k < 4000; ++k) {
        const double u = (k - 1999.5) / 1999.5, x = 7 * u * u * u;
        if (k == 2000) graph.insert(graph.end(), {nan, nan});
        graph.insert(graph.end(), {x * (12.0 / 14.0), 0.75 / x});
      }
      plot = s.sampled(view, 0, 1, 2, graph);
      s.tween(plot, P::TrimEnd, pan, constant({0.05}), constant({1}));
    }
    k5d_clip_detail::stroke(s, plot);
    return plot;
  };
  Package a;
  const auto plot = make(a, nullptr);
  auto ba = build(a);
  ASSERT_TRUE(ba);
  auto ea = evaluator(*ba);
  ASSERT_TRUE(ea);
  std::size_t rebased = 0, plain = 0;
  for (std::uint32_t k = 0; k <= 20; ++k) {
    SCOPED_TRACE(k);
    const EvaluatedScene at = ea->evaluate(ea->grid().frame_start(k));
    const EvaluatedPath& trimmed = *at.nodes[plot].geometry.path;
    std::vector<double> xy;
    for (std::size_t q = 0; q < trimmed.verbs.size(); ++q) {
      if (q && trimmed.verbs[q] == std::uint8_t(V::MoveTo)) xy.insert(xy.end(), {nan, nan});
      xy.insert(xy.end(), {trimmed.points[2 * q], trimmed.points[2 * q + 1]});
    }
    Package u;
    make(u, &xy);
    auto bu = build(u);
    ASSERT_TRUE(bu);
    auto eu = evaluator(*bu);
    ASSERT_TRUE(eu);
    const EvaluatedScene untrimmed = eu->evaluate(eu->grid().frame_start(k));
    EXPECT_EQ(untrimmed.nodes[plot].geometry.path->points, trimmed.points);
    const std::uint64_t before = switched_draws(*ea);
    const auto got = snapshot_of(*ea, k), want = snapshot_of(*eu, k);
    ++(switched_draws(*ea) > before ? rebased : plain);
    const auto g = stroke_draws(got), w = stroke_draws(want);
    ASSERT_EQ(g.size(), w.size());
    for (std::size_t d = 0; d < g.size(); ++d) {
      const auto *gp = g[d]->geometry_as_InlinePath(), *wp = w[d]->geometry_as_InlinePath();
      ASSERT_TRUE(gp && wp);
      EXPECT_TRUE(std::equal(gp->verbs()->begin(), gp->verbs()->end(), wp->verbs()->begin(), wp->verbs()->end()));
      ASSERT_EQ(gp->points()->size(), wp->points()->size());
      EXPECT_EQ(std::memcmp(gp->points()->data(), wp->points()->data(), gp->points()->size() * sizeof(S::Vec2f)), 0);
      EXPECT_EQ(std::memcmp(g[d]->transform(), w[d]->transform(), sizeof(S::Affine2f)), 0);
      ASSERT_TRUE(g[d]->scene_map() && w[d]->scene_map());
      EXPECT_EQ(std::memcmp(g[d]->scene_map(), w[d]->scene_map(), sizeof(S::Affine2f)), 0);
    }
  }
  EXPECT_GT(rebased, 0u);
  EXPECT_GT(plain, 0u);
}

TEST(CurveClip, AClippedCurveTrimmedToAPointKeepsItsRoundCapDot) {
  // V1's case: a SampledCurve with round caps and equal trim ends, inside the box, draws as the same
  // curve left whole. Its trimmed path is a MoveTo and coincident
  // LineTos, which the stroker draws as a round dot; a path inside the box is returned whole, so the
  // dot survives the clip.
  auto snapshot = [](bool clipped) {
    Package s;
    const auto iv = s.frames(2);
    s.t().root = iv;
    const auto plot = s.sampled(0, 0, 1, 2, {-1, -1, 0, 0.5, 1, -1, 2, 1});
    k5d_clip_detail::stroke(s, plot);
    s.pkg->composition->nodes[plot]->kind.AsPath2D()->cap = S::LineCap::Round;
    s.base(plot, P::TrimStart, constant({0.4}));
    s.base(plot, P::TrimEnd, constant({0.4}));
    auto b = build(s);
    EXPECT_TRUE(b);
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    EXPECT_TRUE(impl_of(*e).nodes[plot].clipped_curve);
    if (!clipped) draw_whole(*e, plot);
    const EvaluatedScene sc = e->evaluate(0);
    const EvaluatedPath& path = *sc.nodes[plot].geometry.path;
    EXPECT_GE(path.verbs.size(), 2u);
    for (std::size_t k = 2; k < path.points.size(); ++k) EXPECT_EQ(path.points[k], path.points[k % 2]);
    return snapshot_of(*e, 0);
  };
  const auto cut = snapshot(true), whole = snapshot(false);
  const auto c = stroke_draws(cut), w = stroke_draws(whole);
  ASSERT_EQ(c.size(), 1u);
  ASSERT_EQ(w.size(), 1u);
  EXPECT_EQ(c[0]->stroke()->cap(), S::LineCap::Round);
  const auto *cp = c[0]->geometry_as_InlinePath(), *wp = w[0]->geometry_as_InlinePath();
  ASSERT_TRUE(cp && wp);
  ASSERT_GE(cp->points()->size(), 2u);
  EXPECT_TRUE(std::equal(cp->verbs()->begin(), cp->verbs()->end(), wp->verbs()->begin(), wp->verbs()->end()));
  ASSERT_EQ(cp->points()->size(), wp->points()->size());
  EXPECT_EQ(std::memcmp(cp->points()->data(), wp->points()->data(), cp->points()->size() * sizeof(S::Vec2f)), 0);
}

TEST(CurveClip, UnderAViewGroupTheWeldReadsTheDrawsSceneMap) {
  // Under a view group the stroker reads the draw's scene map, which leaves the view out, and the
  // snapshot passes the clip that map (draw_scene_map); through the world the weld would differ. A loop
  // under a view zoomed by 4 whose ends are 5e-7 apart in scene units passes the stroker's test
  // there (drawn whole, it is closed), and they are 2e-6 apart through the world, which fails.
  Package s;
  s.t().root = s.frames(2);
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::Scale, constant({4, 4, 1}));
  const double gap = 5e-7;
  ASSERT_TRUE(curve::manim_points_equal_2d(0.01, 0, 0.01, double(float(gap))));
  ASSERT_FALSE(curve::manim_points_equal_2d(double(4 * 0.01f), 0, double(4 * 0.01f), double(4 * float(gap))));
  const auto plot = s.sampled(view, 0, 1, 2, {0.01, 0, 0.01, 1000, 1000, gap, 0.01, gap});
  k5d_clip_detail::stroke(s, plot);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 0);  // held: the draws point into it
  const auto draws = stroke_draws(bytes);
  ASSERT_EQ(draws.size(), 1u);
  EXPECT_EQ(subpaths_of(*draws[0]), 1u);
}

TEST(CurveClip, UnderAViewGroupTheWeldIsDecidedAtEachStep) {
  // drawn_once's reuse within a frame keys on the draw's scene map: a weld served from one shutter
  // step to another while the map changes and the world does not would fail this. The view pans
  // right by 8 units over the frame while the plot's parent moves left by as much, so the plot's
  // world stays the identity, bit for bit, and its scene map (the parent's translation) moves from
  // 0 to -8 at x. Seam ends 1e-5 apart at x = 0 fail the stroker's test at the first of 8 steps
  // (x -0.5) and pass once the scene x is past about 1 (1e-6 + 1e-5 |x|).
  Package s;
  const auto iv = s.frames(1, "pan");
  s.t().root = s.seq({iv, s.frames(1)});
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto parent = s.group(view);
  s.tween(view, P::Translation, iv, constant({0, 0, 0}), constant({8, 0, 0}));
  s.tween(parent, P::Translation, iv, constant({0, 0, 0}), constant({-8, 0, 0}));
  const auto plot = s.sampled(parent, 0, 1, 2, {0, 0, 0, 3000, 1000, 3000, 1e-5, 0});
  k5d_clip_detail::stroke(s, plot);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene a = e->evaluate(0), later = e->evaluate(e->grid().frame_start(1) / 4);
  ASSERT_EQ(std::memcmp(&a.nodes[plot].world, &later.nodes[plot].world, sizeof(Mat4)), 0);
  ASSERT_NE(a.nodes[parent].local[12], later.nodes[parent].local[12]);
  const auto bytes = snapshot_of(*e, 0, 8);
  const auto& steps = *root(bytes).overlay()->steps();
  ASSERT_GT(steps.size(), 1u);
  EXPECT_EQ(subpaths_of(*stroke_draws(bytes, 0)[0]), 2u);
  EXPECT_EQ(subpaths_of(*stroke_draws(bytes, steps.size() - 1)[0]), 1u);
}

TEST(CurveClip, TheWeldReadsTheSplitBetweenTheViewAndTheNode) {
  // The same world bits split two ways between the view group and the node: the view group at
  // (1, 0) over an unmoved parent, against an unmoved view group over the parent at (1, 0). The
  // seam's ends, 5e-6 apart at local x = 0, fail the stroker's test at scene x 0 (1e-6) and pass at
  // scene x 1 (about 1.1e-5), so the first loop is two runs and the second one.
  auto make = [](bool view_moved) {
    Package s;
    s.t().root = s.frames(2);
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    const auto parent = s.group(view);
    s.base(view_moved ? view : parent, P::Translation, constant({1, 0, 0}));
    const auto plot = s.sampled(parent, 0, 1, 2, {0, 0, 0, 3000, 1000, 3000, 5e-6, 0});
    k5d_clip_detail::stroke(s, plot);
    auto b = build(s);
    EXPECT_TRUE(b);
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    return std::pair{e->evaluate(0).nodes[plot].world, snapshot_of(*e, 0)};
  };
  const auto [world_a, a] = make(true);
  const auto [world_b, b] = make(false);
  ASSERT_EQ(std::memcmp(&world_a, &world_b, sizeof(Mat4)), 0);
  ASSERT_FALSE(curve::manim_points_equal_2d(0, 0, double(5e-6f), 0));
  ASSERT_TRUE(curve::manim_points_equal_2d(1, 0, double(5e-6f) + 1, 0));
  ASSERT_EQ(stroke_draws(a).size(), 1u);
  ASSERT_EQ(stroke_draws(b).size(), 1u);
  EXPECT_EQ(subpaths_of(*stroke_draws(a)[0]), 2u);
  EXPECT_EQ(subpaths_of(*stroke_draws(b)[0]), 1u);
}

TEST(CurveClip, AClosedCurveWhoseEdgesMissTheBoxDrawsItsClosingEdge) {
  // The review's case through the snapshot: a 4 x 4 frame (a box of half extents 512); a view group
  // scaled by 1024 and moved by -2^27 in y over a node moved by 2^17, so the node's world is the scale
  // alone and its scene map the node's move; three sides of a square 0.625 across (640 out), its
  // TrimEnd held at 1. Its authored edges all miss the box; its ends, 1.25 apart about y = 2^17, pass
  // the stroker's test, so its closing edge, x = 0 from y = 640 to -640, runs through the frame. Its
  // magnitude is below K5.d's switch: the plain form. The draw holds that edge from 512 to -512. With
  // the square moved to x = 0.55 (563 out) the closing edge misses the box too, and nothing is drawn.
  auto frame = [](double x) {
    Package s;
    s.pkg->composition->frame_size = std::make_unique<S::Vec2>(4, 4);
    s.t().root = s.frames(2);
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.base(view, P::Scale, constant({1024, 1024, 1}));
    s.base(view, P::Translation, constant({0, -0x1p27, 0}));
    const auto node = s.group(view);
    s.base(node, P::Translation, constant({0, 0x1p17, 0}));
    const auto plot = s.sampled(node, 0, 1, 2, {x, -0.625, x + 0.625, -0.625, x + 0.625, 0.625, x, 0.625});
    k5d_clip_detail::stroke(s, plot);
    s.base(plot, P::TrimEnd, constant({1}));
    auto b = build(s);
    EXPECT_TRUE(b);
    std::vector<std::uint8_t> bytes;
    if (!b) return bytes;
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    if (!e) return bytes;
    EXPECT_TRUE(impl_of(*e).nodes[plot].clipped_curve);
    const std::uint64_t before = switched_draws(*e);
    bytes = snapshot_of(*e, 0);
    EXPECT_EQ(switched_draws(*e), before);  // plain
    return bytes;
  };
  ASSERT_TRUE(curve::manim_points_equal_2d(0, 0x1p17 - 0.625, 0, 0x1p17 + 0.625));
  const auto bytes = frame(0);
  const auto draws = stroke_draws(bytes);
  ASSERT_EQ(draws.size(), 1u);
  const auto* g = draws[0]->geometry_as_InlinePath();
  ASSERT_TRUE(g);
  ASSERT_EQ(g->verbs()->size(), 2u);
  EXPECT_EQ(g->verbs()->Get(0), std::uint8_t(V::MoveTo));
  EXPECT_EQ(g->verbs()->Get(1), std::uint8_t(V::LineTo));
  EXPECT_EQ(g->points()->Get(0)->x(), 0.0f);
  EXPECT_NEAR(g->points()->Get(0)->y(), 0.5f, 1e-6);
  EXPECT_EQ(g->points()->Get(1)->x(), 0.0f);
  EXPECT_NEAR(g->points()->Get(1)->y(), -0.5f, 1e-6);
  const auto none = frame(0.55);
  ASSERT_FALSE(none.empty());
  EXPECT_TRUE(stroke_draws(none).empty());
}

/// The review's rectangle: sides at local x = 2^19 and 2^19 + 0.025, from y = 0 up to 3000 and back
/// (the second from 1000 further out, so the box's top cuts the two 341 apart and the welded run's
/// ends do not close), under a node moved by -2^19 at x (its world x 0 and 0.025), stroked.
/// Narrowed to float32 (a step of 1/16 there) its two ends are one point; in double they are 0.025
/// apart. The box cuts both sides at its top edge and drops the far chord. `parent`: the node's
/// parent.
std::uint32_t precision_rectangle(Package& s, std::uint32_t parent) {
  const auto node = s.group(parent);
  s.base(node, P::Translation, constant({-0x1p19, 0, 0}));
  const double x0 = 0x1p19, x1 = 0x1p19 + 0.025;
  const auto plot = s.sampled(node, 0, 1, 2, {x0, 0, x0, 3000, x1 + 1000, 3000, x1, 0});
  k5d_clip_detail::stroke(s, plot);
  return plot;
}

TEST(CurveClip, PastTheSwitchTheSeamIsDecidedOnTheRebasedPoints) {
  // The review's Important 1 (its route (a)). Under an identity
  // view group the rectangle's magnitude (2^19 + 2^19) is past K5.d's switch, so its draw is
  // re-based about q0 near the frame's centre: its ends are written 0.025 apart, which the stroker's
  // test fails there, and the stroker leaves it open. The plain form's narrowed points would weld it
  // (TheSameRectangleBelowTheSwitchIsWelded): a 0.025-unit edge, about 3.4 px, the stroker would not
  // draw. Past the switch the seam is decided on the re-based points: two subpaths, no edge.
  ASSERT_EQ(float(0x1p19 + 0.025), float(0x1p19));
  ASSERT_FALSE(curve::manim_points_equal_2d(0, 0, 0.025, 0));
  Package s;
  s.t().root = s.frames(2);
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto plot = precision_rectangle(s, view);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  ASSERT_TRUE(impl_of(*e).nodes[plot].clipped_curve);
  const std::uint64_t before = switched_draws(*e);
  const auto bytes = snapshot_of(*e, 0);
  EXPECT_GT(switched_draws(*e), before);  // re-based
  const auto draws = stroke_draws(bytes);
  ASSERT_EQ(draws.size(), 1u);
  EXPECT_EQ(subpaths_of(*draws[0]), 2u);
}

TEST(CurveClip, TheSameRectangleBelowTheSwitchIsWelded) {
  // The rectangle with no view group: never re-based, so its draw is the plain form, whose stroker
  // tests the narrowed points, one point here, and closes it; the clip's weld agrees: one subpath.
  Package s;
  s.t().root = s.frames(2);
  const auto plot = precision_rectangle(s, 0);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  ASSERT_TRUE(impl_of(*e).nodes[plot].clipped_curve);
  const std::uint64_t before = switched_draws(*e);
  const auto bytes = snapshot_of(*e, 0);
  EXPECT_EQ(switched_draws(*e), before);  // plain
  const auto draws = stroke_draws(bytes);
  ASSERT_EQ(draws.size(), 1u);
  EXPECT_EQ(subpaths_of(*draws[0]), 1u);
}

/// Whether two paths hold the same verbs and the same points, bit for bit (a NaN equal to itself).
bool same_path(const EvaluatedPath& a, const EvaluatedPath& b) {
  return a.verbs == b.verbs && a.points.size() == b.points.size() &&
         (a.points.empty() || std::memcmp(a.points.data(), b.points.data(), a.points.size() * sizeof(double)) == 0);
}

/// An open polyline through `pts`, the first a MoveTo.
std::shared_ptr<const EvaluatedPath> open_polyline(const std::vector<std::array<double, 2>>& pts) {
  auto p = std::make_shared<EvaluatedPath>();
  for (std::size_t k = 0; k < pts.size(); ++k) {
    p->verbs.push_back(std::uint8_t(k ? V::LineTo : V::MoveTo));
    p->points.insert(p->points.end(), {pts[k][0], pts[k][1]});
  }
  return p;
}

TEST(CurveClip, AnEndFloat32CannotHoldClosesNothing) {
  // The review's finding: manim's test passes where the last end's coordinate is infinite (its bound,
  // 1e-6 + 1e-5 |inf|, is infinite too), and passes x where x is not a number. An end float32
  // cannot hold is left out of the uncut draw with its segment (narrowed_path), so the stroker never
  // tests it: the clip closes nothing there and draws the cut as it would draw it open. From
  // (0, 0) in a box of half extents 10 along x to 500, then to an end past float32's largest, to
  // one at infinity, and to one not a number (each beyond the box, so the clip cuts the subpath).
  const std::array<double, 2> half{10, 10};
  ASSERT_TRUE(curve::manim_points_equal_2d(0, 0, double(float(1e39)), double(float(1e39))));
  const double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
  for (const std::array<double, 2> end : {std::array<double, 2>{1e39, 1e39}, {inf, inf}, {nan, 0}, {1e39, 0}}) {
    for (const bool last : {true, false}) {  // the end that float32 cannot hold: the last, or the first
      using Pts = std::vector<std::array<double, 2>>;
      const Pts pts = last ? Pts{{0, 0}, {500, 0}, end} : Pts{end, {500, 0}, {0, 0}};
      const auto p = open_polyline(pts);
      std::vector<CutSeam> seams;
      const auto drawn = clip_curve(p, bounds_of(*p), kIdentity, narrowed_transform(kIdentity), half, nullptr,
                                    nullptr, &seams);
      const auto open = clip_curve(p, bounds_of(*p), kIdentity, kNoClosure, half);
      EXPECT_TRUE(same_path(*drawn, *open)) << end[0] << " " << last;
      EXPECT_TRUE(seams.empty()) << end[0] << " " << last;
      // What the uncut draw strokes: no subpath of it reaches the end, and none is closed.
      const S::InlinePathT g = narrowed_path(*p);
      EXPECT_EQ(g.points.size(), 2u) << end[0] << " " << last;
    }
  }
}

TEST(CurveClip, APointBetweenTheEndsFloat32CannotHoldClosesNothing) {
  // The review's finding: a point between a subpath's ends that float32 cannot hold breaks the
  // uncut draw into two subpaths there (narrowed_path), neither from the first end to the last, so
  // the stroker closes neither, whatever the ends. The review's three sides of a square, 640 out of
  // a box of half extents 512 under a scale of 1024, its ends passing the stroker's test under a
  // scene map that places them about y = 131072 (TheStrokersClosingEdgeIsCutAsAnAuthoredSegmentIs,
  // where the closing edge is drawn): with a point past float32's largest, at infinity or not a
  // number on its far side, nothing is drawn, as the uncut draw draws nothing in the box.
  const Mat4 big = {1024, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const curve::Affine lifted{1, 0, 0, 1, 0, 131072};
  const std::array<double, 2> half{512, 512};
  const double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
  for (const std::array<double, 2> far_point : {std::array<double, 2>{0.625, 1e39}, {inf, 0}, {nan, 0}}) {
    const auto p = open_polyline({{0, -0.625}, {0.625, -0.625}, far_point, {0.625, 0.625}, {0, 0.625}});
    std::vector<CutSeam> seams;
    const auto drawn = clip_curve(p, bounds_of(*p), big, lifted, half, nullptr, nullptr, &seams);
    EXPECT_TRUE(drawn->verbs.empty()) << far_point[0];
    EXPECT_TRUE(seams.empty()) << far_point[0];
    const S::InlinePathT g = narrowed_path(*p);
    EXPECT_EQ(std::count(g.verbs.begin(), g.verbs.end(), std::uint8_t(V::MoveTo)), 2) << far_point[0];
  }
  // The same subpath whole: its closing edge drawn from 512 to -512 (the case the finding modifies).
  const auto whole = open_polyline({{0, -0.625}, {0.625, -0.625}, {0.625, 0.625}, {0, 0.625}});
  EXPECT_EQ(clip_curve(whole, bounds_of(*whole), big, lifted, half)->verbs, verbs({V::MoveTo, V::LineTo}));
}

TEST(CurveClip, TheClosureGatePassesEverySubpathTheStrokerCanClose) {
  // The closure's gate (curve_clip.cpp may_close) decides nothing; it spares the stroker's own
  // decision only where that cannot close. Swept: a subpath from F in a box of half extents 10 out
  // past its top and back to L near F (coming back 5 to the right of where it left, so the welded
  // run's ends, cut by the box's top half a unit apart in x, do not close: the closure, curve_clip.h),
  // through worlds that scale by s and move F's image near the
  // box's centre, with scene maps that are the world or the world lifted by T in y (where manim's
  // relative term carries the test), at local magnitudes from 0 to 1e9; L apart from F by a
  // fraction of the test's tolerance about its edge, by one double (below float32's step), and by
  // nothing. For each: (1) where the stroker closes the uncut draw's narrowed subpath, the clip
  // writes it closed and returns its seam; (2) where the stroker closes it re-based about any of
  // the anchors sampled in the input's bounds (K5.d), the clip returns its seam; (3) with an end or
  // the far point float32 cannot hold, it returns none and writes the cut open.
  const std::array<double, 2> half{10, 10};
  std::size_t cases = 0, closed = 0, reopened = 0, rebased_only = 0, refused = 0, failures = 0;
  std::string first_failure;
  auto fail = [&](const std::string& what) {
    if (!failures++) first_failure = what;
  };
  const double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
  // 2^19 + 1/32: a tie of float32's rounding there (its step 1/16), so an L just past it narrows a
  // step away from F while re-based about F it stays within the tolerance.
  for (const double x0 : {0.0, 1e-7, 1e-3, 1.0, 37.25, 1e3, 1e6, 0x1p19 + 0.3, 0x1p19 + 0.03125, 1e9})
    for (const double s : {1.0, 1e3, 1e-3, 0.7})
      for (const double lift : {0.0, 1e3, 131072.0, 1e7})
        for (const double frac : {0.0, 0.25, 0.5, 0.9, 1 - 0x1p-20, 1 - 0x1p-40, 1.0, 1 + 0x1p-40, 1 + 0x1p-20, 1.1,
                                  1.5, 2.0, 4.0, 64.0, -1.0, -0.5}) {
          for (const int axis : {0, 1}) {
            Mat4 m = kIdentity;
            m[0] = m[5] = s;
            m[12] = -s * x0 + 1.5;  // F's image near the centre, x0 itself a local coordinate
            m[13] = -s * x0;
            const std::array<double, 2> f{x0, x0};
            // The test's tolerance at L, in local units along `axis`, from the scene's magnitude there.
            const double scene = std::abs(axis ? s * x0 + m[13] + lift : s * x0 + m[12]);
            const double tol = (1e-6 + 1e-5 * scene) / s;
            std::array<double, 2> l = f;
            const double fa = f[std::size_t(axis)];
            l[std::size_t(axis)] = frac == 0 ? std::nextafter(fa, inf) : fa + frac * tol;
            const std::array<double, 2> far{f[0], f[1] + 100 / s};  // 100 out in world y
            const std::array<double, 2> back{f[0] + 5 / s, f[1] + 100 / s};  // and 5 right
            Mat4 lifted = m;
            lifted[13] += lift;
            const curve::Affine to_scene = narrowed_transform(lifted);
            const auto p = open_polyline({f, far, back, l});
            std::vector<CutSeam> seams;
            const auto drawn = clip_curve(p, bounds_of(*p), m, to_scene, half, nullptr, nullptr, &seams);
            ++cases;
            char where[200];
            std::snprintf(where, sizeof where, "x0 %.17g s %g lift %g frac %.17g axis %d", x0, s, lift, frac, axis);
            // (1) the plain draw's stroker on the narrowed subpath, whole.
            const curve::Verb vv[4] = {curve::Verb::Move, curve::Verb::Line, curve::Verb::Line, curve::Verb::Line};
            const curve::Point pp[4] = {{float(f[0]), float(f[1])}, {float(far[0]), float(far[1])},
                                        {float(back[0]), float(back[1])}, {float(l[0]), float(l[1])}};
            const bool closes = curve::stroker_closures(curve::Path::from(vv, pp), to_scene)[0].closes;
            closed += closes;
            if (closes && seams.size() != 1) fail(std::string(where) + ": closed, no seam");
            if (!closes && !seams.empty() && seams[0].joined) fail(std::string(where) + ": joined, not closed");
            if (closes && seams.size() == 1) {
              // Written closed unless the run its closed form ends with (from the f side, three
              // points or more: the closed form's run from closed_run0 to closed_run1) closes too and
              // its chord can reach the frame (the guard, curve_clip.h; guard_tests_run).
              const CutSeam& r = seams[0];
              const EvaluatedPath whole = recut_seams(*drawn, seams, {true});
              bool found = false;
              for (std::size_t k = 0, run = 0; k <= whole.verbs.size(); ++k)
                if (k == whole.verbs.size() || (k && whole.verbs[k] == std::uint8_t(V::MoveTo))) {
                  if (k - run >= 3 && std::memcmp(&whole.points[2 * run], r.closed_run0.data(), 16) == 0 &&
                      std::memcmp(&whole.points[2 * k - 2], r.closed_run1.data(), 16) == 0)
                    found = true;
                  run = k;
                }
              const curve::Verb v2[2] = {curve::Verb::Move, curve::Verb::Line};
              const curve::Point p2[2] = {{float(r.closed_run0[0]), float(r.closed_run0[1])},
                                          {float(r.closed_run1[0]), float(r.closed_run1[1])}};
              const bool run_closes = found && guard_tests_run(m, r.closed_run0, r.closed_run1, half) &&
                                      curve::stroker_closures(curve::Path::from(v2, p2), to_scene)[0].closes;
              reopened += run_closes;
              if (r.joined == run_closes)
                fail(std::string(where) +
                     (run_closes ? ": its closed run closes, written closed" : ": closed, not written so"));
            }
            // (2) re-based about anchors in the input's bounds.
            const Bounds b = bounds_of(*p);
            CutSeam probe;
            probe.first = f;
            probe.last = l;
            bool any = false;
            using Pt = std::array<double, 2>;
            const Pt centre{(b.min[0] + b.max[0]) / 2, (b.min[1] + b.max[1]) / 2};
            for (const Pt q0 : {f, l, far, Pt{b.min[0], b.min[1]}, Pt{b.max[0], b.max[1]}, Pt{b.min[0], b.max[1]},
                                Pt{b.max[0], b.min[1]}, centre}) {
              const std::array<double, 6> r = rebased_affine(affine2(lifted), q0);
              const curve::Affine rm{float(r[0]), float(r[1]), float(r[2]), float(r[3]), float(r[4]), float(r[5])};
              any = any || rebased_seam_closes(probe, rm, q0);
            }
            rebased_only += any && !closes;
            if (any && seams.empty()) fail(std::string(where) + ": closes re-based, no seam");
          }
        }
  // (3) ends and a far point float32 cannot hold: no seam, the cut written open.
  for (const std::array<double, 2> bad : {std::array<double, 2>{1e39, 1e39}, {inf, 0}, {nan, 0}, {0, -inf}})
    for (int where = 0; where < 3; ++where) {
      std::vector<std::array<double, 2>> pts{{0, 0}, {0, 100}, {1e-9, 0}};
      pts[std::size_t(where)] = bad;
      const auto p = open_polyline(pts);
      std::vector<CutSeam> seams;
      const auto drawn = clip_curve(p, bounds_of(*p), kIdentity, curve::Affine{}, half, nullptr, nullptr, &seams);
      const auto open = clip_curve(p, bounds_of(*p), kIdentity, kNoClosure, half);
      ++refused;
      if (!seams.empty() || !same_path(*drawn, *open))
        fail("an unrepresentable point at " + std::to_string(where) + " closed or recorded");
    }
  RecordProperty("cases", int(cases));
  RecordProperty("closed_plain", int(closed));
  RecordProperty("closed_plain_written_open", int(reopened));
  RecordProperty("closed_rebased_only", int(rebased_only));
  EXPECT_EQ(failures, 0u) << failures << " of " << cases << ", the first: " << first_failure;
  EXPECT_GT(closed, 100u);
  EXPECT_LT(closed, cases);
  EXPECT_GT(rebased_only, 0u) << "no case the re-based draw closes that the plain draw does not";
  EXPECT_EQ(refused, 12u);
}

/// Whether the segment from `a` to `b` meets the box of half extents `h` about 0 (Liang-Barsky).
bool segment_meets_box(const std::array<double, 2>& a, const std::array<double, 2>& b, double h) {
  double t0 = 0, t1 = 1;
  for (std::size_t k = 0; k < 2; ++k) {
    const double p = a[k], d = b[k] - a[k];
    if (d == 0) {
      if (p < -h || p > h) return false;
      continue;
    }
    const double ta = (-h - p) / d, tb = (h - p) / d;
    t0 = std::max(t0, std::min(ta, tb));
    t1 = std::min(t1, std::max(ta, tb));
  }
  return t0 <= t1;
}

/// The first chord the stroker closes in re-based stroke draw `d` (decide_rebase's) that meets the
/// box of half extents `h` about the frame's centre, described; empty where none does (or nothing
/// is written). Each subpath is closed or not through the draw's scene map (`to_scene` composed with
/// T(q0), narrowed, as the writer composes it), and its chord placed through the transform the
/// writer writes (`world` composed with T(q0), narrowed), on the points as written (placed).
std::string rebased_chord_meeting(const RebaseDecision::Draw& d, const std::array<double, 6>& world,
                                  const std::array<double, 6>& to_scene, double h) {
  if (d.part != RebaseDecision::Part::Written) return {};
  const std::array<double, 6> s = rebased_affine(to_scene, d.q0), w = rebased_affine(world, d.q0);
  const curve::Affine map{float(s[0]), float(s[1]), float(s[2]), float(s[3]), float(s[4]), float(s[5])};
  const curve::Affine transform{float(w[0]), float(w[1]), float(w[2]), float(w[3]), float(w[4]), float(w[5])};
  std::vector<curve::Verb> v(d.points.verbs.size());
  std::vector<curve::Point> q(d.points.points.size());
  for (std::size_t k = 0; k < v.size(); ++k) v[k] = curve::Verb(d.points.verbs[k]);
  for (std::size_t k = 0; k < q.size(); ++k) q[k] = {d.points.points[k].x(), d.points.points[k].y()};
  const auto image = [&](std::size_t k) { return placed(transform, q[k]); };
  for (const curve::SubpathClosure& r : curve::stroker_closures(curve::Path::from(v, q), map)) {
    if (!r.closes) continue;
    const std::array<double, 2> a = image(r.last), b = image(r.first);
    if (!segment_meets_box(a, b, h)) continue;
    char out[160];
    std::snprintf(out, sizeof out, "a chord through the frame, from (%.9g, %.9g) to (%.9g, %.9g)", a[0], a[1], b[0],
                  b[1]);
    return out;
  }
  return {};
}

TEST(CurveClip, AJoinedRunTheStrokerWouldCloseIsNotWritten) {
  // The final review's case: a frame 4 across at a world scale of 1024, its scene 32768 and 131072
  // out, where the stroker's relative term passes ends a quarter unit apart in x and a whole one in
  // y. The subpath (.375, 0) -> (-.25, -.625) -> (.625, -.625) -> (.625, .625) -> (.0625, .625):
  // the stroker closes it uncut, its closing edge off the frame. Its closing piece (.125, .5) ->
  // (.375, 0) joined to its first run (.375, 0) -> (-.125, -.5) would make a run whose ends pass the
  // test too, which the stroker would close with a chord through the frame's centre. So the clip
  // writes it open, and no subpath it writes is closed by the stroker with a chord that meets the
  // frame; past the switch it stays open.
  Mat4 m = kIdentity;  // the view's zoom about the scene's point
  m[0] = m[5] = 1024;
  Mat4 lifted = kIdentity;  // the scene map, in double
  lifted[12] = 32768, lifted[13] = 131072;
  const curve::Affine to_scene = narrowed_transform(lifted);
  const std::vector<std::array<double, 2>> pts = {{.375, 0}, {-.25, -.625}, {.625, -.625}, {.625, .625}, {.0625, .625}};
  const auto p = open_polyline(pts);
  auto closures = [&](const EvaluatedPath& e) {
    std::vector<curve::Verb> v(e.verbs.size());
    std::vector<curve::Point> q(e.verbs.size());
    for (std::size_t k = 0; k < v.size(); ++k) {
      v[k] = curve::Verb(e.verbs[k]);
      q[k] = {float(e.points[2 * k]), float(e.points[2 * k + 1])};
    }
    return curve::stroker_closures(curve::Path::from(v, q), to_scene);
  };
  const auto uncut = closures(*p);
  ASSERT_EQ(uncut.size(), 1u);
  ASSERT_TRUE(uncut[0].closes);  // the premise: the stroker closes it whole
  ASSERT_FALSE(
      segment_meets_box({1024 * pts.back()[0], 1024 * pts.back()[1]}, {1024 * pts[0][0], 1024 * pts[0][1]}, 2));
  std::vector<CutSeam> seams;
  const auto cut = clip_curve(p, bounds_of(*p), m, to_scene, curve_clip_half_extents({4, 4}), nullptr, nullptr, &seams);
  ASSERT_NE(cut, p);
  const curve::Affine transform = narrowed_transform(m);  // as the snapshot writes it
  const auto at = [&](std::size_t k) { return curve::Point{float(cut->points[2 * k]), float(cut->points[2 * k + 1])}; };
  for (const curve::SubpathClosure& r : closures(*cut)) {
    if (!r.closes) continue;
    const std::array<double, 2> last = placed(transform, at(r.last)), first = placed(transform, at(r.first));
    EXPECT_FALSE(segment_meets_box(last, first, 2)) << "a chord through the frame, from (" << last[0] << ", "
                                                    << last[1] << ") to (" << first[0] << ", " << first[1] << ")";
  }
  ASSERT_EQ(seams.size(), 1u);
  EXPECT_FALSE(seams[0].joined);
  // The transform (the view's zoom about the scene's point) and the scene map (the node's place in
  // the scene) differ, as under a view group: the guard judges the chord in the transform's frame
  // units, where it crosses the frame. In the scene map's, both ends lie beyond any bound the box
  // gives, and a guard judged there would never test this run.
  EXPECT_TRUE(seams[0].closed_run_tested);
  for (const auto& e : {seams[0].closed_run0, seams[0].closed_run1})
    EXPECT_GT(placed(to_scene, {float(e[0]), float(e[1])})[1], curve_clip_half_extents({4, 4})[1]);
  // Past the switch, re-based about the frame's centre: no chord the stroker closes meets the frame.
  RebaseInput in;
  in.world = affine2(m);
  in.to_scene = affine2(lifted);
  in.path = cut.get();
  in.bounds = bounds_of(*cut);
  in.seams = seams;
  in.stroke = true;
  in.frame_size = {4, 4};
  in.form = RebaseForm::Rebased;
  const RebaseDecision d = decide_rebase(in);
  EXPECT_EQ(rebased_chord_meeting(d.stroke, in.world, in.to_scene, 2), "");
}

TEST(CurveClip, AJoinedRunWhoseChordStaysOffTheFrameIsWritten) {
  // The confirm read's case, in the frame of AJoinedRunTheStrokerWouldCloseIsNotWritten: the loop
  // (0, -16) -> (128, 0) -> (8, 640) -> (-8, 640) -> (-128, 0) -> (0, -16), over 1024, leaves the
  // box (512) through its top edge and comes back. Joined, its run ends at (-32, 512) and (32, 512),
  // which pass the stroker's test, so the stroker closes it with a chord along the box's edge, off
  // the frame. Written open, each of its two runs ends at the seam and at one cut, which pass the
  // test too: two chords across the frame, at x = +-32/33 on y = 0. The clip keeps it joined. The
  // same where a stroke's reach grows the box (to the frame plus twice the reach, curve_clip.h):
  // the run's ends lie on the grown edge, and the chord's stroke stays half a frame off the frame.
  Mat4 m = kIdentity;  // the view's zoom about the scene's point
  m[0] = m[5] = 1024;
  Mat4 lifted = kIdentity;  // the scene map, in double
  lifted[12] = 32768, lifted[13] = 131072;
  const curve::Affine to_scene = narrowed_transform(lifted);
  std::vector<std::array<double, 2>> pts;
  for (const auto& [x, y] : std::vector<std::array<double, 2>>{{0, -16}, {128, 0}, {8, 640}, {-8, 640}, {-128, 0}, {0, -16}})
    pts.push_back({x / 1024, y / 1024});
  const auto p = open_polyline(pts);
  auto closures = [&](const EvaluatedPath& e) {
    std::vector<curve::Verb> v(e.verbs.size());
    std::vector<curve::Point> q(e.verbs.size());
    for (std::size_t k = 0; k < v.size(); ++k) {
      v[k] = curve::Verb(e.verbs[k]);
      q[k] = {float(e.points[2 * k]), float(e.points[2 * k + 1])};
    }
    return curve::stroker_closures(curve::Path::from(v, q), to_scene);
  };
  const auto uncut = closures(*p);
  ASSERT_EQ(uncut.size(), 1u);
  ASSERT_TRUE(uncut[0].closes);  // the premise: the stroker closes it whole (its ends are one point)
  const std::array<double, 2> frame{4, 4};
  for (const double reach : {0.0, 300.0}) {
    SCOPED_TRACE(reach);
    const std::array<double, 2> half = curve_clip_half_extents(frame, reach);
    ASSERT_GE(half[1], frame[1] + 2 * reach);
    std::vector<CutSeam> seams;
    const auto cut = clip_curve(p, bounds_of(*p), m, to_scene, half, nullptr, nullptr, &seams);
    ASSERT_NE(cut, p);
    ASSERT_EQ(seams.size(), 1u);
    EXPECT_TRUE(seams[0].joined);
    EXPECT_TRUE(rebased_seam_closes(seams[0], to_scene, {0, 0}));
    const auto closed = closures(*cut);
    EXPECT_EQ(closed.size(), 1u);  // one run, through the seam
    const curve::Affine transform = narrowed_transform(m);  // as the snapshot writes it
    const auto at = [&](std::size_t k) {
      return curve::Point{float(cut->points[2 * k]), float(cut->points[2 * k + 1])};
    };
    for (const curve::SubpathClosure& r : closed) {
      if (!r.closes) continue;
      const std::array<double, 2> last = placed(transform, at(r.last)), first = placed(transform, at(r.first));
      EXPECT_FALSE(segment_meets_box(last, first, frame[1] / 2 + reach))
          << "a chord whose stroke reaches the frame, from (" << last[0] << ", " << last[1] << ") to (" << first[0]
          << ", " << first[1] << ")";
      // Half a frame and more beyond what the stroke can reach (the chord lies along the top edge).
      EXPECT_GE(std::min(last[1], first[1]) - reach - frame[1] / 2, frame[1] / 2);
    }
    // Past the switch: what the view cut leaves of the run, where anything, keeps its chord off the
    // frame too (with a reach of 300, a run whose ends lie on the stroke's box's top edge).
    RebaseInput in;
    in.world = affine2(m);
    in.to_scene = affine2(lifted);
    in.path = cut.get();
    in.bounds = bounds_of(*cut);
    in.seams = seams;
    in.stroke = true;
    in.reach = reach;
    in.frame_size = frame;
    in.form = RebaseForm::Rebased;
    const RebaseDecision d = decide_rebase(in);
    EXPECT_EQ(rebased_chord_meeting(d.stroke, in.world, in.to_scene, frame[1] / 2 + reach), "");
    if (reach > 0) {
      ASSERT_EQ(d.stroke.part, RebaseDecision::Part::Written);
      EXPECT_EQ(std::count(d.stroke.points.verbs.begin(), d.stroke.points.verbs.end(), std::uint8_t(V::MoveTo)), 1);
    }
  }
}

TEST(CurveClip, ANarrowedRunEndOnTheFrameIsTested) {
  // The medium read's second case: a frame F = 2^-23 across, the plot at local y 256 placed 256
  // down (its world, and so its scene map, translate y by -256, no zoom). The loop (-2, -128) ->
  // (2, -128) -> (2, 256) -> (-2, 256) -> (-2, -128), times F, 256 added to y, leaves the box
  // (2^7 F = 2^-16) through its top edge and comes back. Joined, its run ends at local y
  // 256 + 2^-16, on that edge in double; but that is a tie in float32, which rounds it to 256, so
  // the stroker would receive both ends at world y 0, on the frame, and close them (4F apart,
  // inside the absolute tolerance) with a chord across it. The clip tests the narrowed ends: it
  // writes the loop open, and no subpath it writes is closed with a chord that meets the frame.
  const double F = 0x1p-23;
  Mat4 m = kIdentity;
  m[13] = -256;
  const curve::Affine to_scene = narrowed_transform(m);
  std::vector<std::array<double, 2>> pts;
  for (const auto& [x, y] : std::vector<std::array<double, 2>>{{-2, -128}, {2, -128}, {2, 256}, {-2, 256}, {-2, -128}})
    pts.push_back({x * F, y * F + 256});
  const auto p = open_polyline(pts);
  const double reach = F / 512;  // a stroke F/256 wide
  const std::array<double, 2> half = curve_clip_half_extents({F, F}, reach);
  ASSERT_EQ(half[1], 0x1p-16);
  std::vector<CutSeam> seams;
  const auto cut = clip_curve(p, bounds_of(*p), m, to_scene, half, nullptr, nullptr, &seams);
  ASSERT_NE(cut, p);
  ASSERT_EQ(seams.size(), 1u);
  const CutSeam& s = seams[0];
  // The premise: the run's ends lie on the box's top edge in double, at world y 0 narrowed, and
  // the stroker closes them.
  for (const auto& e : {s.closed_run0, s.closed_run1}) {
    EXPECT_GE(e[1] - 256, half[1] * (1 - 0x1p-20));
    EXPECT_EQ(float(e[1]), 256.0f);
  }
  EXPECT_TRUE(stroker_closes_chord(m, s.closed_run0, s.closed_run1));
  EXPECT_TRUE(s.closed_run_tested);
  EXPECT_FALSE(s.joined);
  std::vector<curve::Verb> v(cut->verbs.size());
  std::vector<curve::Point> q(cut->verbs.size());
  for (std::size_t k = 0; k < v.size(); ++k) {
    v[k] = curve::Verb(cut->verbs[k]);
    q[k] = {float(cut->points[2 * k]), float(cut->points[2 * k + 1])};
  }
  for (const curve::SubpathClosure& r : curve::stroker_closures(curve::Path::from(v, q), to_scene)) {
    if (!r.closes) continue;
    const std::array<double, 2> last = placed(to_scene, q[r.last]), first = placed(to_scene, q[r.first]);
    EXPECT_FALSE(segment_meets_box(last, first, F / 2 + reach))
        << "a chord through the frame, from (" << last[0] << ", " << last[1] << ") to (" << first[0] << ", "
        << first[1] << ")";
  }
}

TEST(CurveClip, TheGuardPlacesTheEndsThroughTheTransformAsWritten) {
  // The read of 6469ee8f7's case: a frame F = 2^-36 across, a world (and scene map, no view group)
  // of (x, 1.25u y - 400F) with u = 2^-149, float32's least subnormal. The loop (-2, 240) ->
  // (2, 240) -> (2, 400) -> (256, 400) -> (256, 512) -> (-256, 512) -> (-256, 400) -> (-2, 400) ->
  // (-2, 240), scaled by (F, F/u), leaves the box (2^7 F) through its two x edges at world y 100F,
  // beyond three quarters of the box in double. The snapshot writes 1.25u as u, which places both
  // cuts at y 0, on the frame; 256F apart, inside the absolute tolerance, the stroker closes them
  // with a chord across it. The guard places them through the transform as written and tests them.
  const double F = 0x1p-36, u = 0x1p-149;
  Mat4 m = kIdentity;
  m[5] = 1.25 * u, m[13] = -400 * F;
  const curve::Affine transform = narrowed_transform(m);  // also the scene map: no view group
  ASSERT_EQ(transform.d, float(u));
  std::vector<std::array<double, 2>> pts;
  for (const auto& [x, y] : std::vector<std::array<double, 2>>{
           {-2, 240}, {2, 240}, {2, 400}, {256, 400}, {256, 512}, {-256, 512}, {-256, 400}, {-2, 400}, {-2, 240}})
    pts.push_back({x * F, y * F / u});
  const auto p = open_polyline(pts);
  const double reach = F / 512;
  const std::array<double, 2> half = curve_clip_half_extents({F, F}, reach);
  ASSERT_EQ(half[0], 128 * F);
  std::vector<CutSeam> seams;
  const auto cut = clip_curve(p, bounds_of(*p), m, transform, half, nullptr, nullptr, &seams);
  ASSERT_NE(cut, p);
  ASSERT_EQ(seams.size(), 1u);
  const CutSeam& s = seams[0];
  // The premise: the run's ends, on the box's two x edges, at y 100F through the world in double and
  // at y 0 through the transform as written; and the stroker closes them.
  for (const auto& e : {s.closed_run0, s.closed_run1}) {
    EXPECT_GE(std::abs(e[0]), half[0] * (1 - 0x1p-20));
    EXPECT_NEAR(m[5] * e[1] + m[13], 100 * F, 0x1p-30 * F);
    EXPECT_EQ(placed(transform, {float(e[0]), float(e[1])})[1], 0.0);
  }
  EXPECT_TRUE(stroker_closes_chord(m, s.closed_run0, s.closed_run1));
  EXPECT_TRUE(s.closed_run_tested);
  EXPECT_FALSE(s.joined);
  std::vector<curve::Verb> v(cut->verbs.size());
  std::vector<curve::Point> q(cut->verbs.size());
  for (std::size_t k = 0; k < v.size(); ++k) {
    v[k] = curve::Verb(cut->verbs[k]);
    q[k] = {float(cut->points[2 * k]), float(cut->points[2 * k + 1])};
  }
  for (const curve::SubpathClosure& r : curve::stroker_closures(curve::Path::from(v, q), transform)) {
    if (!r.closes) continue;
    const std::array<double, 2> last = placed(transform, q[r.last]), first = placed(transform, q[r.first]);
    EXPECT_FALSE(segment_meets_box(last, first, F / 2 + reach))
        << "a chord through the frame, from (" << last[0] << ", " << last[1] << ") to (" << first[0] << ", "
        << first[1] << ")";
  }
}

TEST(CurveClip, TheMarginIsTheImagesMagnitudesAlone) {
  // The read of 6a4a9b8fb's case: a frame 4 across at a world scale of 1024, its scene 131072 out
  // on both axes, a round stroke 1/64 wide, below the switch. The polyline (0, -1) -> (128, -1) ->
  // (128, Y) -> (640, Y) -> (640, 640) -> (-640, 640) -> (-640, Y) -> (-128, Y) -> (-128, -1) ->
  // (0, -1), over 1024, with Y = 384 + 2^-11, leaves the box (512) through its two x edges at y Y,
  // 2^-11 beyond three quarters of it. Joined, its run's chord lies along y Y, off the frame. A
  // margin of 2^-20 of the bound as well as of the image's magnitudes (384.0007 against Y's
  // 384.0005) would write it open, and each open run's cut lies within the stroker's tolerance of
  // the seam, so the stroker would close both with chords through the frame. The clip keeps it.
  Mat4 m = kIdentity;
  m[0] = m[5] = 1024;
  Mat4 lifted = kIdentity;
  lifted[12] = lifted[13] = 131072;
  const curve::Affine to_scene = narrowed_transform(lifted);
  const double Y = 384 + 0x1p-11;
  std::vector<std::array<double, 2>> pts;
  for (const auto& [x, y] : std::vector<std::array<double, 2>>{
           {0, -1}, {128, -1}, {128, Y}, {640, Y}, {640, 640}, {-640, 640}, {-640, Y}, {-128, Y}, {-128, -1}, {0, -1}})
    pts.push_back({x / 1024, y / 1024});
  const auto p = open_polyline(pts);
  const double reach = 1.0 / 128;
  const std::array<double, 2> frame{4, 4};
  const std::array<double, 2> half = curve_clip_half_extents(frame, reach);
  ASSERT_EQ(half[1], 512);
  std::vector<CutSeam> seams;
  const auto cut = clip_curve(p, bounds_of(*p), m, to_scene, half, nullptr, nullptr, &seams);
  ASSERT_NE(cut, p);
  ASSERT_EQ(seams.size(), 1u);
  const CutSeam& s = seams[0];
  const curve::Affine transform = narrowed_transform(m);
  for (const auto& e : {s.closed_run0, s.closed_run1}) {  // the premise: on the x edges, at y Y as written
    EXPECT_GE(std::abs(e[0]) * 1024, half[0] * (1 - 0x1p-20));
    EXPECT_EQ(placed(transform, {float(e[0]), float(e[1])})[1], Y);
  }
  EXPECT_FALSE(s.closed_run_tested);
  EXPECT_TRUE(s.joined);
  std::vector<curve::Verb> v(cut->verbs.size());
  std::vector<curve::Point> q(cut->verbs.size());
  for (std::size_t k = 0; k < v.size(); ++k) {
    v[k] = curve::Verb(cut->verbs[k]);
    q[k] = {float(cut->points[2 * k]), float(cut->points[2 * k + 1])};
  }
  for (const curve::SubpathClosure& r : curve::stroker_closures(curve::Path::from(v, q), to_scene)) {
    if (!r.closes) continue;
    const std::array<double, 2> last = placed(transform, q[r.last]), first = placed(transform, q[r.first]);
    EXPECT_FALSE(segment_meets_box(last, first, frame[1] / 2 + reach))
        << "a chord through the frame, from (" << last[0] << ", " << last[1] << ") to (" << first[0] << ", "
        << first[1] << ")";
  }
}

TEST(CurveClip, PastTheSwitchAViewCutRunsChordIsTested) {
  // The medium read's first case: a frame 16 across at a zoom of 1024 about (32768, 131072), the
  // plot there, a stroke reaching 0.125. The loop (-15, 15) -> (32, 15) -> (32, 2304) ->
  // (-32, 2304) -> (-32, -15) -> (-15, -15) -> (-15, 15), over 1024, leaves the box (2048) through
  // its top edge and comes back: the clip joins it, its run's ends (+-32, 2048) on that edge, a
  // chord the stroker closes off the frame. Past the switch the view cut, to the stroke's box
  // (16.125), leaves of that run (-16.125, -15) -> (-15, -15) -> (-15, 15) -> (16.125, 15), whose
  // ends the stroker closes too, with a diagonal through the frame's centre. decide_rebase tests
  // the run the view cut leaves, and writes the seam open: no chord the stroker closes meets the
  // frame (the open form's runs close off it, or along themselves).
  Mat4 m = kIdentity;  // the view's zoom about the scene's point
  m[0] = m[5] = 1024;
  Mat4 lifted = kIdentity;  // the scene map, in double
  lifted[12] = 32768, lifted[13] = 131072;
  const curve::Affine to_scene = narrowed_transform(lifted);
  std::vector<std::array<double, 2>> pts;
  for (const auto& [x, y] : std::vector<std::array<double, 2>>{
           {-15, 15}, {32, 15}, {32, 2304}, {-32, 2304}, {-32, -15}, {-15, -15}, {-15, 15}})
    pts.push_back({x / 1024, y / 1024});
  const auto p = open_polyline(pts);
  const double reach = 0.125;
  const std::array<double, 2> frame{16, 16};
  std::vector<CutSeam> seams;
  const auto cut = clip_curve(p, bounds_of(*p), m, to_scene, curve_clip_half_extents(frame, reach), nullptr, nullptr,
                              &seams);
  ASSERT_NE(cut, p);
  ASSERT_EQ(seams.size(), 1u);
  EXPECT_TRUE(seams[0].joined);  // the plain draw: its run's chord lies along the box's top edge
  RebaseInput in;
  in.world = affine2(m);
  in.to_scene = affine2(lifted);
  in.path = cut.get();
  in.bounds = bounds_of(*cut);
  in.stroke = true;
  in.reach = reach;
  in.frame_size = frame;
  in.form = RebaseForm::Rebased;
  // The premise: the cut as written (joined), re-based with no seam to decide, gives that chord.
  const RebaseDecision joined = decide_rebase(in);
  ASSERT_EQ(joined.stroke.part, RebaseDecision::Part::Written);
  EXPECT_NE(rebased_chord_meeting(joined.stroke, in.world, in.to_scene, frame[1] / 2 + reach), "");
  in.seams = seams;
  const RebaseDecision d = decide_rebase(in);
  ASSERT_EQ(d.stroke.part, RebaseDecision::Part::Written);
  EXPECT_EQ(rebased_chord_meeting(d.stroke, in.world, in.to_scene, frame[1] / 2 + reach), "");
  EXPECT_EQ(std::count(d.stroke.points.verbs.begin(), d.stroke.points.verbs.end(), std::uint8_t(V::MoveTo)), 2);
}

TEST(CurveClip, TheGateAllowsForACoefficientFloat32HoldsOnlyBelowItsNormalRange) {
  // A scene map whose x coefficient float32 holds only as a subnormal (4.49 * 2^-149, narrowed by
  // up to 2^-150, far past the relative 2^-24 the gate's other terms allow). A draw re-based about
  // q0 near 2.5e38 composes the coefficient in double with q0 before narrowing, so its images move
  // from the plain map's by up to 2^-150 |q0|. The rectangle (F, 0) -> (F, 1) -> (L, 1) -> (L, 0),
  // its closing edge 4.7 units long under a zoom of 2^22 about F's image: the stroker closes it
  // re-based about F, so the gate passes it and the clip returns its seam (the final review's case).
  const double c = 4.49 * 0x1p-149, F = 2.5e38, L = 7.159314638194704e37;
  Mat4 lifted = kIdentity;  // the scene map, in double
  lifted[0] = c;
  Mat4 m = kIdentity;  // the view's zoom about F's image
  m[0] = 0x1p22 * c, m[5] = 0x1p22, m[12] = -0x1p22 * c * F;
  const auto p = open_polyline({{F, 0}, {F, 1}, {L, 1}, {L, 0}});
  std::vector<CutSeam> seams;
  const auto cut = clip_curve(p, bounds_of(*p), m, narrowed_transform(lifted), curve_clip_half_extents({16, 16}),
                              nullptr, nullptr, &seams);
  ASSERT_NE(cut, p);  // cut: its sides leave the box
  CutSeam probe;
  probe.first = {F, 0};
  probe.last = {L, 0};
  const std::array<double, 2> q0{F, 0};
  const std::array<double, 6> r = rebased_affine(affine2(lifted), q0);
  const curve::Affine rm{float(r[0]), float(r[1]), float(r[2]), float(r[3]), float(r[4]), float(r[5])};
  ASSERT_TRUE(rebased_seam_closes(probe, rm, q0));
  EXPECT_EQ(seams.size(), 1u);
}

TEST(CurveClip, PastTheSwitchASeamThePlainFormLeftOpenIsJoined) {
  // The other direction of the re-based decision: the rectangle with its sides at local x
  // 2^19 + 1/32 - 4e-7 and 2^19 + 1/32 + 4e-7, which float32 (a step of 1/16 there) narrows to
  // 2^19 and 2^19 + 1/16: the plain draw's stroker tests ends 1/16 apart and leaves it open. Re-based
  // about q0 at the nearer side, its ends are written 8e-7 apart, which the test passes: one subpath.
  // The second side comes back from 1000 further out, so the welded run's ends, cut by the box's top
  // 341 apart, do not close (the closure, curve_clip.h).
  const double x0 = 0x1p19 + 0.03125 - 4e-7, x1 = 0x1p19 + 0.03125 + 4e-7;
  ASSERT_EQ(float(x0), float(0x1p19));
  ASSERT_EQ(float(x1), float(0x1p19 + 0.0625));
  auto frame = [&](bool past) {
    Package s;
    s.t().root = s.frames(2);
    std::uint32_t parent = 0;
    if (past) {
      parent = s.group();
      s.pkg->composition->view_group = parent;
    }
    const auto node = s.group(parent);
    s.base(node, P::Translation, constant({-0x1p19, 0, 0}));
    const auto plot = s.sampled(node, 0, 1, 2, {x0, 0, x0, 3000, x1 + 1000, 3000, x1, 0});
    k5d_clip_detail::stroke(s, plot);
    auto b = build(s);
    EXPECT_TRUE(b);
    std::vector<std::uint8_t> bytes;
    if (!b) return bytes;
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    if (!e) return bytes;
    EXPECT_TRUE(impl_of(*e).nodes[plot].clipped_curve);
    const std::uint64_t before = switched_draws(*e);
    bytes = snapshot_of(*e, 0);
    EXPECT_EQ(switched_draws(*e) > before, past);
    return bytes;
  };
  const auto plain_bytes = frame(false), rebased_bytes = frame(true);  // held: the draws point into them
  const auto plain = stroke_draws(plain_bytes), rebased = stroke_draws(rebased_bytes);
  ASSERT_EQ(plain.size(), 1u);
  ASSERT_EQ(rebased.size(), 1u);
  EXPECT_EQ(subpaths_of(*plain[0]), 2u);
  EXPECT_EQ(subpaths_of(*rebased[0]), 1u);
}

TEST(CurveClip, ASeamsClosingPieceCountsInTheAnchorAndTheCullWhateverItsDecision) {
  // decide_rebase reads each seam's closing piece, as the stroke's cut keeps it, into the bounds its
  // anchor is clamped into (rebase_anchor) and into the stroke's cull, whether or not the re-based
  // test then closes the seam: so the anchor never depends on a seam's decision. An identity world,
  // its frame's centre at local (0, 0); a cut from (3, -1) to (5, 1), so the anchor alone would be
  // clamped to x = 3; a seam whose closing piece, from (20, 0.45) to (-20, 0.05), crosses the stroke's
  // box (half extents 14.2 + r on x), with ends far apart (the re-based test leaves it open).
  const auto cut = open_polyline({{3, -1}, {5, 1}});
  CutSeam seam;
  seam.begin = 0, seam.end = 2;
  seam.first = {-50, 0};
  seam.last = {60, 0.5};
  seam.open_verbs = 2, seam.open_last_run = 0, seam.open_runs = 1;
  seam.closing_tried = seam.has_closing = seam.closing_move = seam.closing_cut1 = true;
  seam.closing0 = {20, 0.45};
  seam.closing1 = {-20, 0.05};
  RebaseInput in;
  in.world = {1, 0, 0, 1, 0, 0};
  in.to_scene = in.world;
  in.path = cut.get();
  in.bounds = bounds_of(*cut);
  in.stroke = true;
  in.reach = 0.1;
  in.frame_size = {8.0 * 16 / 9, 8};
  in.form = RebaseForm::Rebased;
  const RebaseDecision alone = decide_rebase(in);
  ASSERT_EQ(alone.stroke.part, RebaseDecision::Part::Written);
  EXPECT_EQ(alone.stroke.q0, (std::array<double, 2>{3, 0}));
  const std::vector<CutSeam> seams{seam};
  in.seams = seams;
  const RebaseDecision with = decide_rebase(in);
  ASSERT_EQ(with.stroke.part, RebaseDecision::Part::Written);
  EXPECT_EQ(with.stroke.q0, (std::array<double, 2>{0, 0}));  // clamped into the piece's span: the centre
  EXPECT_EQ(with.stroke.points.verbs, alone.stroke.points.verbs);  // the seam left open: the cut alone
  // The cull: a cut beyond the stroke's box is culled alone; with the seam's piece reaching the box it
  // is not, and draws nothing while the seam stays open, and the piece once the re-based test closes it.
  const auto beyond = open_polyline({{100, 0}, {101, 0}});
  in.path = beyond.get();
  in.bounds = bounds_of(*beyond);
  in.seams = {};
  EXPECT_EQ(decide_rebase(in).stroke.part, RebaseDecision::Part::Culled);
  in.seams = seams;
  EXPECT_EQ(decide_rebase(in).stroke.part, RebaseDecision::Part::Empty);
  std::vector<CutSeam> closing = seams;
  closing[0].last = {-50, 1e-7};  // ends one under the tolerance apart: the re-based stroker closes it
  in.seams = closing;
  const RebaseDecision joined = decide_rebase(in);
  ASSERT_EQ(joined.stroke.part, RebaseDecision::Part::Written);
  // The closing piece alone, cut to the stroke's box: from its edge at x = 2H + r to the other.
  const auto& written = joined.stroke.points;
  ASSERT_GE(written.points.size(), 2u);
  EXPECT_EQ(std::count(written.verbs.begin(), written.verbs.end(), std::uint8_t(V::MoveTo)), 1);
  const double edge = 8.0 * 16 / 9 + 0.1;
  EXPECT_NEAR(written.points.front().x() + joined.stroke.q0[0], edge, 0x1p-10 * edge + 1e-6);
  EXPECT_NEAR(written.points.back().x() + joined.stroke.q0[0], -edge, 0x1p-10 * edge + 1e-6);
}

TEST(CurveClip, ACutsSeamsRecutToTheOtherFormAndBack) {
  // recut_seams writes each seam's other form from the record alone. Against the clip's own: the
  // closed form is the cut under a scene map that closes the loop's ends and not its closed run's
  // (the identity, the ends within its tolerance and the run's ends cuts apart; or a lift of 1e7,
  // a tolerance of 100, for ends far apart), the open one under kNoClosure; each recut to the other
  // must be that one, verb for verb and bit for bit, and a second clip's seams the same, field by
  // field. Loops that leave a box of half extents 10 and come back, in every arrangement of their
  // ends in and out of it, with several runs and one or none, their ends apart and the same
  // doubles. Under a map that closes everything (all to one point), a loop whose closing makes a
  // run of three points or more is written open (the closure, curve_clip.h), as kNoClosure writes it,
  // unless that run's ends both lie beyond three quarters of the box on one side (the first two: on
  // its top edge; the fifth: its left edge and x -8 on the top one).
  const std::array<double, 2> half{10, 10};
  const curve::Affine identity{1, 0, 0, 1, 0, 0}, lifted{1, 0, 0, 1, 1e7, 1e7}, all_one{0, 0, 0, 0, 0, 0};
  struct Loop {
    std::vector<std::array<double, 2>> pts;
    curve::Affine map;
    bool reopened;  // its closed form ends with a run the closing made of three points or more, which
                    // the guard tests: its ends are not both beyond three quarters of the box on a side
  };
  const std::vector<Loop> loops = {
      {{{0, 0}, {0, 50}, {5, 50}, {1e-7, 0}}, identity, false},                              // both ends in, two runs
      {{{0, 0}, {0, 50}, {5, 50}, {0, 0}}, identity, false},                                 // the same doubles
      {{{0, 0}, {50, 0}, {50, 50}, {-50, 50}, {-50, 0}, {-5e-7, 0}}, identity, true},        // the closing edge inside
      {{{-10.0000002, 0}, {0, 50}, {20, 0}, {-9.9999998, 0}}, identity, true},               // first out, last in
      {{{-9.9999998, 0}, {0, 50}, {20, 0}, {-10.0000002, 0}}, identity, false},              // first in, last out
      {{{-20, 0}, {0, 5}, {20, 1}}, lifted, false},                      // both out, the closing edge across the box
      {{{-20, 0}, {0, 5}, {20, 0}, {0, -5}, {-20, 0.5}}, lifted, false},  // both out, through the box twice
      {{{0, 0}, {0, 50}, {50, 50}, {50, 0}, {0, 2.5e-7}}, identity, true},  // the closing edge one segment of a run
      {{{-20, -20}, {-30, -30}, {-20, -21}}, lifted, false},              // nothing in the box
  };
  std::size_t recut = 0, reopened = 0;
  for (std::size_t k = 0; k < loops.size(); ++k) {
    const auto p = open_polyline(loops[k].pts);
    std::vector<CutSeam> closed_seams, open_seams, again;
    const auto closed = clip_curve(p, bounds_of(*p), kIdentity, loops[k].map, half, nullptr, nullptr, &closed_seams);
    const auto open = clip_curve(p, bounds_of(*p), kIdentity, kNoClosure, half, nullptr, nullptr, &open_seams);
    clip_curve(p, bounds_of(*p), kIdentity, loops[k].map, half, nullptr, nullptr, &again);
    ASSERT_NE(closed, p) << k;
    EXPECT_TRUE(same_seams(closed_seams, again)) << k;
    ASSERT_EQ(closed_seams.size(), 1u) << k;
    ASSERT_EQ(open_seams.size(), 1u) << k;
    EXPECT_TRUE(closed_seams[0].joined) << k;
    EXPECT_FALSE(open_seams[0].joined) << k;
    const EvaluatedPath to_closed = recut_seams(*open, open_seams, {true});
    const EvaluatedPath to_open = recut_seams(*closed, closed_seams, {false});
    EXPECT_TRUE(same_path(to_closed, *closed)) << k;
    EXPECT_TRUE(same_path(to_open, *open)) << k;
    EXPECT_TRUE(same_path(recut_seams(*closed, closed_seams, {true}), *closed)) << k;  // nothing to change
    ++recut;
    std::vector<CutSeam> one_seams;
    const auto one = clip_curve(p, bounds_of(*p), kIdentity, all_one, half, nullptr, nullptr, &one_seams);
    ASSERT_EQ(one_seams.size(), 1u) << k;
    EXPECT_EQ(one_seams[0].joined, !loops[k].reopened) << k;
    if (loops[k].reopened) EXPECT_TRUE(same_path(*one, *open)) << k;
    reopened += !one_seams[0].joined;
  }
  EXPECT_EQ(recut, loops.size());
  EXPECT_EQ(reopened, 3u);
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
    return *drawn(*e, e->evaluate(0), plot);
  };
  const EvaluatedPath a = cut(), b = cut();
  EXPECT_EQ(a.verbs, b.verbs);
  EXPECT_EQ(a.points, b.points);
  ASSERT_FALSE(a.points.empty());
}

TEST(CurveClip, ASteepLineIsAStrokeThroughTheFrame) {
  // y = 1e17 x sampled at its ends: one chord, whose part in view is a vertical stroke.
  // (At 1e20 both ends are far, and the chord is not drawn: curve_clip.h's domain,
  // AFarChordIsDrawnOnlyWhereFloat32HoldsIt.)
  Package s;
  const auto line = s.sampled(0, 0, 1, 2, {-1, -1e17, 1, 1e17});
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const auto held = drawn(*e, sc, line);  // a cut is its only owner
  const auto& path = *held;
  ASSERT_EQ(path.verbs, verbs({V::MoveTo, V::LineTo}));
  EXPECT_NEAR(path.points[1], -1024, 1e-9);
  EXPECT_NEAR(path.points[3], 1024, 1e-9);
  // x where the line meets y = -1024 and y = 1024: 1024 / 1e17.
  EXPECT_NEAR(path.points[0], -1.024e-14, 1e-27);
  EXPECT_NEAR(path.points[2], 1.024e-14, 1e-27);
}

/// A square of half side 1e5 about the view, as a SampledCurve (4 sides, closed by its
/// last point), and what the snapshot draws of it at `frame`.
struct FarSquare {
  Package s;
  std::uint32_t node = 0;
  FarSquare() {
    node = s.sampled(0, 0, 1, 2, {-1e5, -1e5, 1e5, -1e5, 1e5, 1e5, -1e5, 1e5, -1e5, -1e5});
  }
  std::size_t verbs_at(std::int64_t frame) {
    auto b = build(s);
    EXPECT_TRUE(b);
    if (!b) return 0;
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    if (!e) return 0;
    return drawn(*e, e->evaluate(e->grid().frame_start(frame)), node)->verbs.size();
  }
};

TEST(CurveClip, ACurveKeepsItsWholePolylineWhileItShowsAFill) {
  {  // No fill: every side lies outside the box, so nothing is left to draw.
    FarSquare f;
    EXPECT_EQ(f.verbs_at(0), 0u);
  }
  {  // A constant fill: the outline is closed to fill it, so it is drawn whole.
    FarSquare f;
    f.s.base(f.node, P::FillOpacity, constant({0.5}));
    EXPECT_EQ(f.verbs_at(0), 5u);
  }
  for (const double opacity : {0.0, 0.5}) {  // a base that is an expression, by its value
    FarSquare f;
    f.s.base(f.node, P::FillOpacity, expr({(f.s.b.time() * 0.0 + opacity).id}));
    EXPECT_EQ(f.verbs_at(0), opacity > 0 ? 5u : 0u);
  }
  // A writer of any kind on FillOpacity, later in the scene, the base 0: cut until the fill begins to show, whole while it
  // does, and cut again once it is gone.
  for (int kind = 0; kind < 6; ++kind) {
    FarSquare f;
    const auto first = f.s.frames(10), second = f.s.frames(10), step = f.s.frames(0), last = f.s.frames(4);
    f.s.t().root = f.s.seq({first, second, step, last});
    switch (kind) {
      case 0:  // a tween to a fill
        f.s.tween(f.node, P::FillOpacity, second, constant({0}), constant({0.5}));
        break;
      case 1:  // a tween that ends at 0, from a fill
        f.s.tween(f.node, P::FillOpacity, second, constant({0.5}), constant({0}));
        break;
      case 2:  // a step: a tween over no time
        f.s.tween(f.node, P::FillOpacity, step, constant({0}), constant({0.5}));
        break;
      case 3:  // an expression clip
        f.s.expr_clip(f.node, P::FillOpacity, second, {(f.s.b.param(0) * 0.1).id});
        break;
      case 4:  // an additive tween
        f.s.tween(f.node, P::FillOpacity, second, constant({0}), constant({0.5}), S::ClipMode::Additive);
        break;
      case 5:  // a spring
        f.s.spring(f.node, P::FillOpacity, second, constant({0.5}), 120, 22);
        break;
    }
    EXPECT_EQ(f.verbs_at(0), 0u) << kind;
    EXPECT_EQ(f.verbs_at(kind == 2 ? 21 : 15), 5u) << kind;
    if (kind == 1 || kind == 2) EXPECT_EQ(f.verbs_at(kind == 1 ? 21 : 15), 0u) << kind;
  }
}

TEST(CurveClip, ACurveTheRuleClipsNeverDrawsAFill) {
  // The rule (scene.cpp clips_curve) and the snapshot's fill test (frame_snapshot.cpp)
  // agree: over a sweep where the curve moves and its stroke changes, no draw of it
  // fills.
  Package s;
  const auto iv = s.frames(12);
  s.t().root = iv;
  const auto group = s.group();
  s.tween(group, P::Translation, iv, constant({0, 0, 0}), constant({0, 3, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(group, t, 1.0 / t, -3, 3);
  s.base(plot, P::FillOpacity, constant({0}));
  s.tween(plot, P::StrokeOpacity, iv, constant({1}), constant({0.5}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (std::int64_t frame = 0; frame < 12; ++frame) {
    const auto bytes = snapshot_of(*e, frame);
    const auto& draws = *root(bytes).overlay()->steps()->Get(0)->draws();
    ASSERT_EQ(draws.size(), 1u) << frame;
    EXPECT_NE(draws.Get(0)->stroke(), nullptr) << frame;
  }
}

// ------------------------------------------------------------------ what reads a clipped plot

/// A Read of `node` (C3 AD6), taken live or, `captured`, once at its clip's start; `property`
/// for the Property channel.
E read(Package& s, std::uint32_t node, S::ReadChannel channel, std::uint32_t component, bool captured = false,
       P property = P::Translation) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->captured = captured;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

std::uint32_t tracker(Package& s) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), 0, "Tracker");
}

TEST(CurveClip, APlotIsCutWhereverItsOwnDrawingIsDrawnBesideAChangeOfShape) {
  // Over frames 3 to 7 one `1/x` becomes a line in place, and a line another `1/x`. Wherever a plot's own drawing is the
  // chosen one, before the one change and after the other, it is drawn cut to the box, and the scene keeps the curve whole.
  // While a change runs, what is drawn was made of the whole curve and is drawn as it is. The same at any instant whatever
  // was asked before.
  Package s;
  const auto now = s.frames(0), during = s.frames(4), then = s.frames(0);
  s.t().root = s.seq({s.frames(3), now, during, then, s.frames(4)});
  const E t = s.b.param(0), zero = s.b.constant(0);
  const auto line = s.path(0, path_data({V::MoveTo, V::LineTo}, {-1, 0, 1, 1}));
  const auto changing = [&](bool into) {
    const auto n = std::uint32_t(s.pkg->composition->nodes.size());
    const E a = read(s, n, S::ReadChannel::Property, 0, false, P::Value);
    S::ParametricCurveT c;
    c.x = (t * (12.0 / 14.0)).id, c.y = ((1.0 / t) * 0.75).id, c.t_min = -7, c.t_max = 7;
    std::vector<S::PathSourceUnion> k(1);
    k[0].Set(std::move(c));
    const Package::End plot{n, 1}, other{line};
    k.push_back(s.captured(into ? other : plot, into ? plot : other, during, {1.0 - a, zero, zero, 1.0 - a, a, zero, zero, a}));
    s.path_switch(0, std::move(k));
    s.base(n, P::Choice, constant({into ? 0.0 : 1.0}));
    s.tween(n, P::Choice, now, constant({2}), constant({2}));
    if (into) s.tween(n, P::Choice, then, constant({1}), constant({1}));
    s.tween(n, P::Value, during, constant({0, 0}), constant({1, 0}));
    k5d_clip_detail::stroke(s, n);
    return n;
  };
  const auto from = changing(false), into = changing(true);
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  std::map<std::pair<std::uint32_t, std::int64_t>, std::vector<double>> seen;
  for (const std::int64_t frame : {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 8, 7, 6, 4, 3, 2, 0}) {
    const EvaluatedScene sc = e->evaluate(e->grid().frame_start(frame));
    for (const auto n : {from, into}) {
      SCOPED_TRACE(testing::Message() << (n == into ? "into" : "from") << " at " << frame);
      const auto& whole = sc.nodes[n].geometry.path;
      if (n == into && frame < 3) {
        EXPECT_FALSE(whole && whole->drawable());
        continue;
      }
      ASSERT_TRUE(whole);
      const auto held = drawn(*e, sc, n);
      ASSERT_TRUE(held);
      const auto [first, fresh] = seen.try_emplace({n, frame}, held->points);
      EXPECT_EQ(first->second, held->points) << fresh;
      if (n == into ? frame >= 7 : frame < 3) {
        EXPECT_GT(world_reach(*whole, sc.nodes[n].world)[1], 1e6);
        EXPECT_EQ(world_reach(*held, sc.nodes[n].world)[1], 128 * 8.0);
      } else {
        EXPECT_EQ(held, whole);
        if (frame > 3 && frame < 7) EXPECT_GT(world_reach(*held, sc.nodes[n].world)[1], 1e4);
      }
    }
  }
}

TEST(CurveClip, AnOutlineBetweenTwoFarPlotsIsBakedFromTheirWholeCurves) {
  // Nothing that reads a clipped plot's geometry sees the cut (curve_clip.h). Two unfilled
  // stroked segments, y from -1 to 1 at x = -10000 and x = 10000, beyond the box of 2^7
  // frames: drawn, each is cut to nothing; an outline from one to the other is baked
  // from their whole curves, so halfway it draws the segment through the origin.
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv});
  const auto from = s.sampled(0, 0, 1, 2, {-1e4, -1, -1e4, 1});
  const auto to = s.sampled(0, 0, 1, 2, {1e4, -1, 1e4, 1});
  for (std::uint32_t n : {from, to}) {
    s.base(n, P::StrokeWidth, constant({0.04}));
    s.base(n, P::StrokeOpacity, constant({1}));
  }
  const auto between = s.mixture(0, from, to, iv);
  s.tween(between, P::Value, iv, constant({0, 0}), constant({1, 0}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const std::int64_t frame = 5;  // progress 0.5
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(frame));
  ASSERT_EQ(sc.nodes[between][P::Value][0], 0.5);
  for (std::uint32_t n : {from, to}) EXPECT_TRUE(drawn(*e, sc, n)->verbs.empty()) << n;
  const auto held = drawn(*e, sc, between);
  const auto& middle = *held;
  ASSERT_FALSE(middle.points.empty());
  double lo = INFINITY, hi = -INFINITY;
  for (std::size_t i = 0; i < middle.points.size(); i += 2) {
    EXPECT_EQ(middle.points[i], 0.0) << i;
    lo = std::min(lo, middle.points[i + 1]);
    hi = std::max(hi, middle.points[i + 1]);
  }
  EXPECT_EQ(lo, -1.0);
  EXPECT_EQ(hi, 1.0);
  const auto bytes = snapshot_of(*e, frame);
  EXPECT_EQ(root(bytes).overlay()->steps()->Get(0)->draws()->size(), 1u);  // the outline's stroke alone
}

TEST(CurveClip, AReadOfAClippedPlotSeesTheWholeCurve) {
  // A plot reaching 50000 units above and below the view, unfilled, so drawn cut to the box:
  // its box read live (PointsBox, AnchorBox) and captured at a clip's start, a node placed
  // against it, and its bounds are the whole curve's, as they would be with no clip.
  Package s;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv});
  const auto plot = s.sampled(0, 0, 1, 2, {-1, -5e4, 0, 0, 1, 5e4});
  s.base(plot, P::StrokeWidth, constant({0.04}));
  s.base(plot, P::StrokeOpacity, constant({1}));
  const auto live = tracker(s);
  s.base(live, P::Value,
         expr({read(s, plot, S::ReadChannel::PointsBox, 4).id, read(s, plot, S::ReadChannel::AnchorBox, 1).id}));
  const auto once = tracker(s);
  {  // a ProgressClip, where a captured read is valid (taken at its start)
    S::ProgressClipT pc;
    pc.value = std::make_unique<S::ExprRefT>();
    pc.value->outputs = {read(s, plot, S::ReadChannel::PointsBox, 4, true).id,
                         read(s, plot, S::ReadChannel::PointsBox, 1, true).id};
    S::ClipContentUnion u;
    u.Set(std::move(pc));
    s.clip(once, P::Value, iv, std::move(u));
  }
  const auto follower = s.group();  // next_to the plot's top
  s.base(follower, P::Translation, expr({s.b.constant(0).id, (read(s, plot, S::ReadChannel::PointsBox, 4) + 1.0).id,
                                         s.b.constant(0).id}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(5));
  EXPECT_LE(world_reach(*drawn(*e, sc, plot), sc.nodes[plot].world)[1], 1024);  // drawn cut
  EXPECT_EQ(sc.nodes[live][P::Value][0], 5e4);
  EXPECT_EQ(sc.nodes[live][P::Value][1], -5e4);
  EXPECT_EQ(sc.nodes[once][P::Value][0], 5e4);
  EXPECT_EQ(sc.nodes[once][P::Value][1], -5e4);
  EXPECT_EQ(sc.nodes[follower].world[13], 5e4 + 1);
  EXPECT_EQ(sc.nodes[plot].bounds.min[1], -5e4);
  EXPECT_EQ(sc.nodes[plot].bounds.max[1], 5e4);
}

TEST(CurveClip, AReusedSamplingIsCutAfreshUnderEachView) {
  // Curve reuse's slot (scene_impl.h LastSampling) holds the raw sampling; the cut is the
  // snapshot's alone. 1/x scaled by a still tracker's value (so the curve takes the slot)
  // under a parent that moves by 3000 units, snapshotted at frames 1 and 8 on one
  // evaluator: the drawn points differ and both lie in the box, and afterwards the slot
  // still holds the one sampling it took first (sampled once), whole.
  Package s;
  const auto iv = s.frames(10, "move");
  s.t().root = s.seq({iv});
  const auto r = tracker(s);
  s.base(r, P::Value, constant({1, 0}));
  const auto group = s.group();
  s.tween(group, P::Translation, iv, constant({0, 0, 0}), constant({0, 3000, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(group, t, (1.0 / t) * read(s, r, S::ReadChannel::Property, 0, false, P::Value), -3, 3);
  s.base(plot, P::StrokeWidth, constant({0.04}));
  s.base(plot, P::StrokeOpacity, constant({1}));
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const NodePrep& prep = impl_of(*e).nodes[plot];
  ASSERT_TRUE(prep.last) << "the curve takes curve reuse's slot";
  // The drawn points of a frame's one stroke, through the draw's transform into the frame.
  auto drawn_at = [&](std::int64_t frame) {
    const auto bytes = snapshot_of(*e, frame);
    const auto& draws = *root(bytes).overlay()->steps()->Get(0)->draws();
    EXPECT_EQ(draws.size(), 1u) << frame;
    std::vector<std::array<double, 2>> out;
    if (draws.size() != 1) return out;
    const auto* g = draws.Get(0)->geometry_as_InlinePath();
    EXPECT_TRUE(g) << frame;
    if (!g) return out;
    const auto& m = *draws.Get(0)->transform()->m();
    for (const auto* q : *g->points())
      out.push_back({double(m[0]) * q->x() + double(m[2]) * q->y() + m[4],
                     double(m[1]) * q->x() + double(m[3]) * q->y() + m[5]});
    return out;
  };
  const auto at1 = drawn_at(1);
  const EvaluatedPath* first = prep.last->latest().sampling.path.get();
  ASSERT_NE(first, nullptr);
  const auto at8 = drawn_at(8);
  ASSERT_FALSE(at1.empty());
  ASSERT_FALSE(at8.empty());
  EXPECT_NE(at1, at8);
  for (const auto& pts : {at1, at8})
    for (const auto& q : pts) {
      EXPECT_LE(std::abs(q[0]), 128 * (8.0 * 16 / 9) * (1 + 0x1p-10));
      EXPECT_LE(std::abs(q[1]), 1024 * (1 + 0x1p-10));
    }
  EXPECT_EQ(prep.last->latest().sampling.path.get(), first);  // sampled once, kept
  const EvaluatedScene sc = e->evaluate(e->grid().frame_start(8));
  EXPECT_EQ(sc.nodes[plot].geometry.path.get(), first);
  EXPECT_GT(world_reach(*first, sc.nodes[plot].world)[1], 1e6);  // whole, never cut
}

TEST(CurveClip, AStaticPlotIsCutOnceAFrame) {
  // Within a frame, a clipped plot whose path and world are unchanged between shutter steps
  // is cut once (curve_clip.h): counted by the clip's entries from the snapshot's writer, at
  // 8 steps, the self-check's second realization of a frame (ir/self_check.h) off. Beside a
  // node that moves, so the steps do not collapse to one scene: once, as when nothing else
  // moves; under a parent that moves, 8 times. The bytes are the same with the reuse off.
  const bool checked = ir::self_check();
  ir::set_self_check(false);
  struct Case {
    const char* name;
    bool mover, moving_parent;
    std::uint64_t entries;
  };
  for (const Case& c : {Case{"alone", false, false, 1}, Case{"beside a mover", true, false, 1},
                        Case{"its parent moving", false, true, 8}}) {
    Package s;
    const auto iv = s.frames(10, "move");
    s.t().root = s.seq({iv});
    const auto group = s.group();
    if (c.moving_parent) s.tween(group, P::Translation, iv, constant({0, 0, 0}), constant({0, 3, 0}));
    const E t = s.b.param(0);
    const auto plot = s.curve(group, t, 1.0 / t, -3, 3);
    s.base(plot, P::StrokeWidth, constant({0.04}));
    s.base(plot, P::StrokeOpacity, constant({1}));
    if (c.mover) {
      const auto square = s.path(0, unit_square());
      s.base(square, P::StrokeWidth, constant({0.04}));
      s.tween(square, P::Translation, iv, constant({0, 0, 0}), constant({3, 0, 0}));
    }
    auto b = build(s);
    ASSERT_TRUE(b) << c.name;
    auto e = evaluator(*b);
    ASSERT_TRUE(e) << c.name;
    const std::int64_t frame = 5;
    const std::uint64_t before = clip_entries();
    const auto bytes = snapshot_of(*e, frame, 8);
    EXPECT_EQ(clip_entries() - before, c.entries) << c.name;
    EXPECT_EQ(root(bytes).overlay()->steps()->size(), c.mover || c.moving_parent ? 8u : 1u) << c.name;
    set_clip_reuse(false);
    const std::uint64_t off = clip_entries();
    EXPECT_EQ(snapshot_of(*e, frame, 8), bytes) << c.name;
    EXPECT_EQ(clip_entries() - off, c.mover || c.moving_parent ? 8u : 1u) << c.name;
    set_clip_reuse(true);
  }
  ir::set_self_check(checked);
}

TEST(CurveClip, AStrokeThatReachesTheFrameFromBeyondTheBoxIsDrawn) {
  // The box grows to the frame plus twice the stroke's reach (curve_clip.h). At the default frame
  // (8 high), an unfilled horizontal segment at local y = 3/256, x = +-1/1024, under a
  // parent of XY scale 2^17 and StrokeScale 2^17, StrokeWidth 1/32: its centerline lies at
  // world y 1536, beyond the 2^7-frame box (1024), and its stroke, 4096 frame units wide
  // (a width is written in frame units), covers the frame. It draws what the same segment
  // draws unclipped. So does it with
  // a miter limit of 1e306, whose reach the writer caps where it caps the limit (float32's
  // largest), so the box grows rather than overflowing back to 2^7 frames.
  const std::array<double, 2> frame{8.0 * 16 / 9, 8};
  constexpr double kFloatMax = std::numeric_limits<float>::max();
  EXPECT_EQ(curve_clip_half_extents(frame, 0.02), curve_clip_half_extents(frame));  // an ordinary stroke
  EXPECT_EQ(curve_clip_half_extents(frame, 8192), (std::array<double, 2>{frame[0] + 2 * 8192, 8 + 2 * 8192}));
  const auto largest = curve_clip_half_extents(frame, kFloatMax / 2 * kFloatMax);
  EXPECT_EQ(curve_clip_half_extents(frame, std::numeric_limits<double>::infinity()), largest);
  EXPECT_EQ(curve_clip_half_extents(frame, 1e300), largest);
  EXPECT_LE(largest[0], 0x1p256);
  EXPECT_EQ(curve_clip_half_extents(frame, std::numeric_limits<double>::quiet_NaN()), curve_clip_half_extents(frame));
  EXPECT_EQ(curve_clip_half_extents({1e300, 1e300}), curve_clip_half_extents(frame));  // float32 holds no such frame
  auto stroke_of = [](bool clipped, bool scale_moves, double miter_limit = 4) {
    Package s;
    const auto iv = s.frames(10, "move");
    s.t().root = s.seq({iv});
    const auto group = s.group();
    s.base(group, P::Scale, constant({0x1p17, 0x1p17, 1}));
    if (scale_moves)
      s.tween(group, P::StrokeScale, iv, constant({0x1p17}), constant({0x1p18}));
    else
      s.base(group, P::StrokeScale, constant({0x1p17}));
    const auto line = s.sampled(group, 0, 1, 2, {-1.0 / 1024, 3.0 / 256, 1.0 / 1024, 3.0 / 256});
    s.pkg->composition->nodes[line]->kind.AsPath2D()->miter_limit = miter_limit;
    s.base(line, P::StrokeWidth, constant({1.0 / 32}));
    s.base(line, P::StrokeOpacity, constant({1}));
    auto b = build(s);
    EXPECT_TRUE(b);
    auto e = evaluator(*b);
    EXPECT_TRUE(e);
    EXPECT_TRUE(impl_of(*e).nodes[line].clipped_curve);
    if (!clipped) draw_whole(*e, line);
    const std::uint64_t before = clip_entries();
    auto bytes = snapshot_of(*e, 5, 8);
    return std::pair{std::move(bytes), clip_entries() - before};
  };
  const bool checked = ir::self_check();  // its second realization of a frame would count
  ir::set_self_check(false);
  for (const auto& [scale_moves, miter_limit] :
       {std::pair{false, 4.0}, std::pair{true, 4.0}, std::pair{false, 1e306}}) {
    SCOPED_TRACE(miter_limit);
    const auto [cut, entries] = stroke_of(true, scale_moves, miter_limit);
    const auto [whole, none] = stroke_of(false, scale_moves, miter_limit);
    EXPECT_EQ(none, 0u) << scale_moves;
    const auto& steps = *root(cut).overlay()->steps();
    ASSERT_EQ(steps.size(), root(whole).overlay()->steps()->size()) << scale_moves;
    for (std::uint32_t k = 0; k < steps.size(); ++k) {
      const auto& a = *steps.Get(k)->draws();
      const auto& b = *root(whole).overlay()->steps()->Get(k)->draws();
      ASSERT_EQ(a.size(), 1u) << scale_moves << " step " << k;
      ASSERT_EQ(b.size(), 1u) << scale_moves << " step " << k;
      const auto *g = a.Get(0)->geometry_as_InlinePath(), *h = b.Get(0)->geometry_as_InlinePath();
      ASSERT_TRUE(g && h) << scale_moves << " step " << k;
      EXPECT_EQ(std::vector<std::uint8_t>(g->verbs()->begin(), g->verbs()->end()),
                std::vector<std::uint8_t>(h->verbs()->begin(), h->verbs()->end()));
      ASSERT_EQ(g->points()->size(), 2u);
      ASSERT_EQ(h->points()->size(), 2u);
      for (std::uint32_t q = 0; q < 2; ++q) {
        EXPECT_EQ(g->points()->Get(q)->x(), h->points()->Get(q)->x());
        EXPECT_EQ(g->points()->Get(q)->y(), h->points()->Get(q)->y());
      }
      EXPECT_EQ(a.Get(0)->stroke()->width(), b.Get(0)->stroke()->width());
    }
    // The box is in the cut's key: a stroke scale that moves within the frame, the path and
    // the world held, grows the box at each step, so each is cut anew.
    EXPECT_EQ(entries, scale_moves ? 8u : 1u);
  }
  ir::set_self_check(checked);
}

TEST(CurveClip, AtTheLargestBoxAStrokeCanGrowTheBoundHolds) {
  // The largest box the writer can ask for: the default frame grown by a stroke of
  // float32's largest width and miter limit (half extents about 2^255). Under matrices near
  // the double limit (the reviewer's X scale of 2^1023 (1 + 2^-11), a rotation and a shear
  // at 2^1018..2^1022, a scale of 2^1000 translated by 2^1022), every chord between local
  // points whose images are the sweep's multiples of the half extents and (1 + 2^-11) of
  // them, out to the largest double: what is written is finite in float32, its binary64 image in the grown box, its
  // exact image outside the box by at most kOutside units and off the exact chord by at
  // most kOffChord (curve_clip.h's bounds, which a box near 2^1023 breaks).
  constexpr double kFloatMax = std::numeric_limits<float>::max();
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8}, kFloatMax / 2 * kFloatMax);
  ASSERT_LE(std::max(half[0], half[1]), 0x1p256);
  struct Case {
    const char* name;
    double k, q[4], e[2];  // x' = k (q0 x + q2 y) + e0, y' = k (q1 x + q3 y) + e1
  };
  const double r = std::sqrt(0.5);
  const Case cases[] = {
      {"X and Y scale 2^1023 (1 + 2^-11)", 0x1p1023 * (1 + 0x1p-11), {1, 0, 0, 1}, {0, 0}},
      {"rotation 45 at 2^1022", 0x1p1022, {r, r, -r, r}, {0, 0}},
      {"shear at 2^1018", 0x1p1018, {1, 1, -1, -5}, {0, 0}},
      {"scale 2^1000, translation 2^1022", 0x1p1000, {1, 0, 0, 1}, {0x1p1022, -0x1p1022}},
  };
  std::size_t written = 0, cut = 0;
  for (const Case& c : cases) {
    Mat4 m = kIdentity;
    m[0] = c.k * c.q[0], m[1] = c.k * c.q[1], m[4] = c.k * c.q[2], m[5] = c.k * c.q[3];
    m[12] = c.e[0], m[13] = c.e[1];
    const double det = c.q[0] * c.q[3] - c.q[2] * c.q[1];
    auto local = [&](double x, double y) -> std::array<double, 2> {
      const double u = (x - c.e[0]) / c.k, v = (y - c.e[1]) / c.k;
      return {(c.q[3] * u - c.q[2] * v) / det, (-c.q[1] * u + c.q[0] * v) / det};
    };
    std::vector<double> xs, ys;
    for (int k = 0; k < 2; ++k) {
      const double h = half[std::size_t(k)];
      auto& v = k == 0 ? xs : ys;
      v = {0, 1, h, std::nextafter(h, 0.0), std::nextafter(h, 1e300), (1 + 0x1p-11) * h, 2 * h, 3 * h, 5e5 * h,
           kFarRatio * (1 - 0x1p-20) * h, 2 * kFarRatio * h, 0x1p1020, 0x1.fffp1023};
      const std::size_t n = v.size();
      for (std::size_t i = 1; i < n; ++i) v.push_back(-v[i]);
    }
    std::vector<std::array<double, 2>> pts;
    for (double x : xs)
      for (double y : ys)
        if (const auto p = local(x, y); std::isfinite(p[0]) && std::isfinite(p[1])) pts.push_back(p);
    for (const auto& a : pts)
      for (const auto& b : pts) {
        const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
        const auto out = clip_curve(p, bounds_of(*p), m, half);
        if (out == p) continue;  // returned whole: its points as given, in the box
        for (std::size_t i = 0; i < out->points.size(); i += 2) {
          const double x = out->points[i], y = out->points[i + 1];
          ++written;
          if (!(x == a[0] && y == a[1]) && !(x == b[0] && y == b[1])) ++cut;
          ASSERT_TRUE(std::isfinite(float(x)) && std::isfinite(float(y))) << c.name;
          EXPECT_TRUE(in_grown(m, x, y, half)) << c.name << " (" << a[0] << ", " << a[1] << ") -> (" << b[0] << ", "
                                               << b[1] << ")";
          for (int k = 0; k < 2; ++k) {
            const double w = std::abs(value_of(image(m, k, x, y))) - half[std::size_t(k)];
            EXPECT_LE(std::max(0.0, w) / unit_on(m, k, x, y, a, b), kOutside) << c.name;
          }
          if (a != b) {
            const double oc = off_chord(m, a, b, {x, y}), u = unit_on(m, 0, x, y, a, b) + unit_on(m, 1, x, y, a, b);
            EXPECT_LE(oc / u, kOffChord) << c.name << ": off " << oc << ", units " << u << " at (" << x << ", " << y
                                         << "), (" << a[0] << ", " << a[1] << ") -> (" << b[0] << ", " << b[1] << ")";
          }
        }
      }
  }
  EXPECT_GT(cut, 1000u);  // the chords reach the cut, not only the fast return
  EXPECT_GT(written, cut);
}

TEST(CurveClip, DISABLED_TheClipsTimePerCall) {
  // Not a test, and on a shared machine not a timing: the clip's own time per call on the
  // displayed polyline of each plot bench_plot.py times per frame (its "beside a mover"
  // rows), best of 50 calls, with the segments in and out. Run with
  // --gtest_also_run_disabled_tests --gtest_filter=CurveClip.DISABLED_TheClipsTimePerCall.
  // The writer enters the clip once a frame for these plots (AStaticPlotIsCutOnceAFrame),
  // so this is their clip time per frame. clip_curve is the same function under the move,
  // on the same input (the sampling, its local bounds, the world matrix), entered there
  // once a frame by run_geometry (the static path copies the first step's cut).
  struct Row {
    const char* name;
    E (*x)(E);
    E (*y)(E);
    double t0, t1, zoom;
  };
  const Row rows[] = {
      {"1/x [-3, 3]", [](E t) { return t; }, [](E t) { return 1.0 / t; }, -3, 3, 1},
      {"tan [-50, 50]", [](E t) { return t; }, [](E t) { return tan(t); }, -50, 50, 1},
      {"1/x [-3, 3] zoom 1000", [](E t) { return t; }, [](E t) { return 1.0 / t; }, -3, 3, 1000},
  };
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  auto line_tos = [](const EvaluatedPath& p) {
    return std::size_t(std::count(p.verbs.begin(), p.verbs.end(), std::uint8_t(V::LineTo)));
  };
  for (const Row& r : rows) {
    Package s;
    const auto group = s.group();
    s.base(group, P::Scale, constant({r.zoom, r.zoom, 1}));
    const E t = s.b.param(0);
    const auto plot = s.curve(group, r.x(t), r.y(t), r.t0, r.t1);
    s.base(plot, P::StrokeWidth, constant({0.04}));
    auto b = build(s);
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const EvaluatedScene sc = e->evaluate(0);
    const EvaluatedNode& n = sc.nodes[plot];
    ASSERT_TRUE(n.geometry.path && n.geometry.path->complete) << r.name;
    std::shared_ptr<const EvaluatedPath> cut;
    double best = INFINITY;
    for (int k = 0; k < 50; ++k) {
      const auto start = std::chrono::steady_clock::now();
      cut = clip_curve(n.geometry.path, n.local_bounds, n.world, half);
      const std::chrono::duration<double, std::micro> took = std::chrono::steady_clock::now() - start;
      best = std::min(best, took.count());
    }
    std::printf("CLIP %-26s %7zu segments in, %6zu out, best %9.1f us a call (of 50); not a timing\n", r.name,
                line_tos(*n.geometry.path), line_tos(*cut), best);
  }
}


// -- K5.d's view cut (curve_clip.h view_cut): a re-based draw's fill and stroke, cut apart ----

EvaluatedPath vc_path(std::initializer_list<V> vs, std::initializer_list<double> pts) {
  EvaluatedPath p;
  for (V v : vs) p.verbs.push_back(std::uint8_t(v));
  p.points.assign(pts.begin(), pts.end());
  return p;
}

std::size_t vc_count(std::uint8_t v) {
  return v == std::uint8_t(V::Close) ? 0 : v == std::uint8_t(V::QuadTo) ? 2 : v == std::uint8_t(V::CubicTo) ? 3 : 1;
}

std::array<double, 2> vc_image(const Mat4& w, double x, double y) {
  return {w[0] * x + w[4] * y + w[12], w[1] * x + w[5] * y + w[13]};
}

/// Each subpath's images, a curve taken by its end only (the cases that use it hold lines,
/// or curves whose ends alone decide the winding asked).
std::vector<std::vector<std::array<double, 2>>> vc_polygons(const EvaluatedPath& p, const Mat4& w) {
  std::vector<std::vector<std::array<double, 2>>> out;
  std::size_t at = 0;
  for (std::uint8_t v : p.verbs) {
    const std::size_t n = vc_count(v);
    if (v == std::uint8_t(V::MoveTo)) out.emplace_back();
    if (n) {
      if (out.empty()) out.emplace_back();
      const std::size_t e = at + n - 1;
      out.back().push_back(vc_image(w, p.points[2 * e], p.points[2 * e + 1]));
    }
    at += n;
  }
  return out;
}

/// Each subpath's images, its curves flattened into `n` chords each (de Casteljau's points, in
/// double); for winding and distance tests on paths with curves.
std::vector<std::vector<std::array<double, 2>>> vc_flat(const EvaluatedPath& p, const Mat4& w, int n = 256) {
  std::vector<std::vector<std::array<double, 2>>> out;
  std::size_t at = 0;
  std::array<double, 2> pen{0, 0};
  for (std::uint8_t v : p.verbs) {
    const std::size_t c = vc_count(v);
    auto pt = [&](std::size_t k) { return std::array<double, 2>{p.points[2 * (at + k)], p.points[2 * (at + k) + 1]}; };
    if (v == std::uint8_t(V::MoveTo)) {
      out.emplace_back();
      pen = pt(0);
      out.back().push_back(vc_image(w, pen[0], pen[1]));
    } else if (c) {
      if (out.empty()) out.emplace_back();
      std::array<std::array<double, 2>, 4> q{pen, pt(0), c > 1 ? pt(1) : pt(0), c > 2 ? pt(2) : pt(c - 1)};
      for (int k = 1; k <= (c == 1 ? 1 : n); ++k) {
        const double t = double(k) / (c == 1 ? 1 : n), u1 = 1 - t;
        std::array<double, 2> r;
        for (std::size_t a = 0; a < 2; ++a)
          r[a] = c == 1 ? q[1][a]
                 : c == 2 ? u1 * u1 * q[0][a] + 2 * u1 * t * q[1][a] + t * t * q[2][a]
                          : u1 * u1 * u1 * q[0][a] + 3 * u1 * u1 * t * q[1][a] + 3 * u1 * t * t * q[2][a] + t * t * t * q[3][a];
        out.back().push_back(vc_image(w, r[0], r[1]));
      }
      pen = pt(c - 1);
    }
    at += c;
  }
  return out;
}

/// The winding number of (x, y) about the polygons (each closed), as a fill reads it.
int vc_winding(const std::vector<std::vector<std::array<double, 2>>>& polys, double x, double y) {
  int w = 0;
  for (const auto& poly : polys)
    for (std::size_t k = 0; k < poly.size(); ++k) {
      const auto& a = poly[k];
      const auto& b = poly[(k + 1) % poly.size()];
      const double side = (b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1]);
      if (a[1] <= y && b[1] > y && side > 0) ++w;
      if (a[1] > y && b[1] <= y && side < 0) --w;
    }
  return w;
}

/// The distance from q to the segment a -> b.
double vc_distance(const std::array<double, 2>& q, const std::array<double, 2>& a, const std::array<double, 2>& b) {
  const double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
  const double t = l2 > 0 ? std::clamp(((q[0] - a[0]) * dx + (q[1] - a[1]) * dy) / l2, 0.0, 1.0) : 0.0;
  return std::hypot(q[0] - (a[0] + t * dx), q[1] - (a[1] + t * dy));
}

/// The output's line segments, as images (a curve taken by its chord).
std::vector<std::array<std::array<double, 2>, 2>> vc_segments(const EvaluatedPath& p, const Mat4& w) {
  std::vector<std::array<std::array<double, 2>, 2>> out;
  std::optional<std::array<double, 2>> pen, start;
  std::size_t at = 0;
  for (std::uint8_t v : p.verbs) {
    const std::size_t n = vc_count(v);
    if (v == std::uint8_t(V::Close)) {
      if (pen && start) out.push_back({*pen, *start});
      pen = start;
      continue;
    }
    const std::size_t e = at + n - 1;
    const auto q = vc_image(w, p.points[2 * e], p.points[2 * e + 1]);
    if (v == std::uint8_t(V::MoveTo)) {
      start = q;
    } else if (pen) {
      out.push_back({*pen, q});
    }
    pen = q;
    at += n;
  }
  return out;
}

TEST(ViewCut, AClosedSubpathWhollyInsideKeepsItsVerbsAndItsClose) {
  const EvaluatedPath sq = vc_path({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {-1, -1, 1, -1, 1, 1, -1, 1});
  for (ViewCut what : {ViewCut::Fill, ViewCut::Stroke}) {
    const EvaluatedPath out = view_cut(sq, kIdentity, {10, 10}, what);
    EXPECT_EQ(out.verbs, sq.verbs);
    EXPECT_EQ(out.points, sq.points);
  }
}

TEST(ViewCut, AClosedStrokeCutAcrossTheBoxIsWeldedAtItsStart) {
  // The first point (0, 0) is in the box; the square runs out past it. The run that ends at the
  // close (in along x = 0) and the one that starts at the first point (out along y = 0) are one:
  // the first point keeps its join.
  const EvaluatedPath sq = vc_path({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 100, 0, 100, 100, 0, 100});
  const EvaluatedPath out = view_cut(sq, kIdentity, {10, 10}, ViewCut::Stroke);
  EXPECT_EQ(out.verbs, verbs({V::MoveTo, V::LineTo, V::LineTo}));
  EXPECT_EQ(out.points, (std::vector<double>{0, 10, 0, 0, 10, 0}));
}

TEST(ViewCut, AFillIsClosedAlongTheBoxAndKeepsItsWindingInside) {
  const EvaluatedPath sq = vc_path({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 100, 0, 100, 100, 0, 100});
  const EvaluatedPath out = view_cut(sq, kIdentity, {10, 10}, ViewCut::Fill);
  ASSERT_FALSE(out.verbs.empty());
  EXPECT_EQ(out.verbs.back(), std::uint8_t(V::Close));
  for (std::size_t k = 0; k < out.points.size(); ++k) EXPECT_LE(std::abs(out.points[k]), 10 * (1 + 0x1p-10)) << k;
  const auto in = vc_polygons(sq, kIdentity), cut = vc_polygons(out, kIdentity);
  for (const auto& q : std::vector<std::array<double, 2>>{{5, 5}, {9.9, 0.1}, {0.1, 9.9}, {-5, 5}, {5, -5}, {-9, -9}})
    EXPECT_EQ(vc_winding(cut, q[0], q[1]), vc_winding(in, q[0], q[1])) << q[0] << ", " << q[1];
}

/// Three quarters of a circle of radius 30 about (0, 30 / sqrt 2), open at the bottom, as three
/// cubics: its chord, from (-30 / sqrt 2, 0) to (30 / sqrt 2, 0), crosses the box; the arc does not.
EvaluatedPath vc_arc(double r, std::array<double, 2> c) {
  EvaluatedPath p;
  const double k = 4.0 / 3 * std::tan(std::numbers::pi / 8);
  auto pt = [&](double a, double s) { return std::array<double, 2>{c[0] + s * r * std::cos(a), c[1] + s * r * std::sin(a)}; };
  double a = -std::numbers::pi / 4;
  const auto p0 = pt(a, 1);
  p.verbs.push_back(std::uint8_t(V::MoveTo));
  p.points.insert(p.points.end(), {p0[0], p0[1]});
  for (int q = 0; q < 3; ++q, a += std::numbers::pi / 2) {
    const double b = a + std::numbers::pi / 2;
    const auto e0 = pt(a, 1), e1 = pt(b, 1);
    const std::array<double, 2> c1{e0[0] - k * r * std::sin(a), e0[1] + k * r * std::cos(a)};
    const std::array<double, 2> c2{e1[0] + k * r * std::sin(b), e1[1] - k * r * std::cos(b)};
    p.verbs.push_back(std::uint8_t(V::CubicTo));
    p.points.insert(p.points.end(), {c1[0], c1[1], c2[0], c2[1], e1[0], e1[1]});
  }
  return p;
}

TEST(ViewCut, AnOpenArcsFillClosesAlongItsChordAndItsStrokeDoesNot) {
  const double r = 30, h = r / std::sqrt(2.0);
  const EvaluatedPath arc = vc_arc(r, {0, h});
  const std::array<double, 2> half{16, 9};
  const EvaluatedPath stroke = view_cut(arc, kIdentity, half, ViewCut::Stroke);
  for (const auto& sg : vc_segments(stroke, kIdentity))  // nothing of the stroke near the chord in the box
    for (double t = 0; t <= 1; t += 1.0 / 64) {
      const double x = sg[0][0] + t * (sg[1][0] - sg[0][0]), y = sg[0][1] + t * (sg[1][1] - sg[0][1]);
      EXPECT_FALSE(std::abs(x) < half[0] && std::abs(y) < 1) << x << ", " << y;
    }
  const EvaluatedPath fill = view_cut(arc, kIdentity, half, ViewCut::Fill);
  ASSERT_FALSE(fill.verbs.empty());
  EXPECT_EQ(fill.verbs.back(), std::uint8_t(V::Close));
  const auto cut = vc_polygons(fill, kIdentity);
  EXPECT_NE(vc_winding(cut, 0, 0.5), 0);  // above the chord: the region the arc bounds
  EXPECT_EQ(vc_winding(cut, 0, -0.5), 0);
  for (double v : fill.points) EXPECT_LE(std::abs(v), 16 * 1.25);
}

TEST(ViewCut, ACurveCrossingTheBoxIsSplitThereAndKeptAsCurves) {
  EvaluatedPath circle = vc_arc(12, {0, 0});  // three quarters, then the fourth: it crosses y = +-9
  {
    const double k = 4.0 / 3 * std::tan(std::numbers::pi / 8), r = 12, a = 5 * std::numbers::pi / 4, b = 7 * std::numbers::pi / 4;
    circle.verbs.push_back(std::uint8_t(V::CubicTo));
    circle.points.insert(circle.points.end(), {r * std::cos(a) - k * r * std::sin(a), r * std::sin(a) + k * r * std::cos(a),
                                               r * std::cos(b) + k * r * std::sin(b), r * std::sin(b) - k * r * std::cos(b),
                                               r * std::cos(b), r * std::sin(b)});
    circle.verbs.push_back(std::uint8_t(V::Close));
  }
  const std::array<double, 2> half{16, 9};
  for (ViewCut what : {ViewCut::Fill, ViewCut::Stroke}) {
    ViewCutStats st;
    const EvaluatedPath out = view_cut(circle, kIdentity, half, what, &st);
    EXPECT_NE(std::find(out.verbs.begin(), out.verbs.end(), std::uint8_t(V::CubicTo)), out.verbs.end());
    EXPECT_GT(st.pieces, 0u);
    for (std::size_t k = 0; k + 1 < out.points.size(); k += 2) {
      EXPECT_LE(std::abs(out.points[k]), 1.25 * half[0] * (1 + 0x1p-10));
      EXPECT_LE(std::abs(out.points[k + 1]), 1.25 * half[1] * (1 + 0x1p-10));
    }
  }
}

TEST(ViewCut, APointThatIsNotFiniteEndsTheStrokeAndLeavesTheFillsSubpathOut) {
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  for (double bad : {nan, inf, -inf}) {
    const EvaluatedPath p = vc_path({V::MoveTo, V::CubicTo, V::LineTo, V::Close}, {0, 0, 1, bad, 2, 1, 3, 0, 3, 3});
    ViewCutStats st;
    const EvaluatedPath stroke = view_cut(p, kIdentity, {10, 10}, ViewCut::Stroke, &st);
    for (double v : stroke.points) EXPECT_TRUE(std::isfinite(v));
    EXPECT_EQ(view_cut(p, kIdentity, {10, 10}, ViewCut::Fill).verbs.size(), 0u);
    EXPECT_LE(st.widest, kViewCutWidest);
  }
}

/// The property sweep: for any doubles, the cut terminates within its stated work, writes only
/// finite points whose images lie within the box grown by a quarter (and 2^-10), closes every
/// fill subpath, keeps the winding number of every point inside the box for a fill, and keeps
/// every point of a stroke's line that lies inside the box.
TEST(ViewCut, TheSweepHoldsEveryProperty) {
  std::mt19937_64 rng(20261211);
  std::uniform_real_distribution<double> u(-1, 1);
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  std::size_t winding_checked = 0, curve_winding_checked = 0, kept_checked = 0, welds_checked = 0, failures = 0, widest = 0;
  std::size_t unheld = 0, cuts = 0;  // cuts whose written p - q0 float32 does not hold, of all cuts
  std::size_t unheld_held_input = 0;  // of those, cuts whose input coordinates float32 holds
  std::size_t at_cap = 0;             // cuts whose split reached the depth or the piece cap
  std::array<std::size_t, 6> unheld_by_kind{};
  // The drop, segment by segment (a fill: subpath by subpath): what the re-based form's narrowing
  // drops for float32 against what the plain form's drops. Re-based only must stay 0; plain only
  // is an input past float32 whose piece in the box, if any, the re-based form still writes.
  std::size_t drop_both = 0, drop_rebased_only = 0, drop_plain_only = 0;
  // Re-based only where an input coordinate exceeds half of float32's largest value: the anchor lies
  // in the cut's bounds, so p - q0 can overflow only there (curve_clip.h). Counted apart, not failed.
  std::size_t drop_rebased_only_past_half = 0;
  // The caps reached, by world kind, and over the ordinary range.
  std::array<std::size_t, 6> at_cap_by_kind{};
  std::size_t at_cap_ordinary = 0;
  std::vector<std::string> drop_cases;
  // The work, over the ordinary range: the most pieces one segment took, and widest x (deepest + 1).
  std::size_t ordinary_most = 0, ordinary_product = 0;
  int ordinary_deepest = 0;
  std::vector<std::string> unheld_cases;
  for (int c = 0; c < 20000 && failures < 20; ++c) {
    // The world: identity, a zoom, turned and sheared, singular, or with an extreme coefficient.
    Mat4 w = kIdentity;
    const int kind = int(rng() % 6);
    const double zoom = std::pow(2.0, double(int(rng() % 81) - 40));
    if (kind >= 1) w[0] = w[5] = zoom;
    if (kind >= 2) w[1] = zoom * u(rng), w[4] = zoom * u(rng);
    if (kind == 3) w[4] = w[0] * 2, w[5] = w[1] * 2;  // rows dependent: singular
    if (kind == 4) w[1] = 0, w[5] = 0;                 // a scale of 0 on y
    if (kind == 5) w[0] = 0x1p100 * u(rng), w[5] = 0x1p-100 * u(rng);
    // The ordinary range (curve_clip.h's): half extents 1 to 1e4, the origin's image within 1e3 of
    // them, a zoom of 2^-20..2^20; anything else is any doubles.
    const bool ordinary = kind <= 2 && rng() % 2 == 0;
    const double hs = ordinary ? std::pow(2.0, double(rng() % 14)) : std::pow(2.0, double(int(rng() % 120) - 20));
    const std::array<double, 2> half{hs * (1 + std::abs(u(rng))), hs * (1 + std::abs(u(rng)))};
    w[12] = (ordinary ? 1e3 * hs : std::pow(10.0, double(rng() % 13))) * u(rng);
    w[13] = (ordinary ? 1e3 * hs : std::pow(10.0, double(rng() % 13))) * u(rng);
    // The path, in local units near the box's preimage or far off, with a point that is not
    // finite now and then.
    const double reach = ordinary ? hs / zoom * 4 : std::pow(10.0, double(int(rng() % 600) - 300));
    std::array<double, 2> centre{0, 0};
    if (!ordinary) centre = {reach * u(rng), reach * u(rng)};
    else if (w[0] * w[5] - w[1] * w[4] != 0) {  // about the preimage of the box's centre
      const double det = w[0] * w[5] - w[1] * w[4];
      centre = {(-w[5] * w[12] + w[4] * w[13]) / det, (w[1] * w[12] - w[0] * w[13]) / det};
    }
    EvaluatedPath p;
    bool lines_only = true, finite_in = true;
    auto coord = [&](int axis) {
      const std::uint64_t roll = rng() % 200;
      if (!ordinary && roll == 0) return finite_in = false, nan;
      if (!ordinary && roll == 1) return finite_in = false, (rng() % 2 ? inf : -inf);
      return centre[std::size_t(axis)] + reach * u(rng);
    };
    // A quarter of the ordinary cases: one closed subpath starting at the box's centre (the weld).
    const bool weld_case = ordinary && c % 4 == 0;
    const int subpaths = weld_case ? 1 : 1 + int(rng() % 3);
    for (int sp = 0; sp < subpaths; ++sp) {
      p.verbs.push_back(std::uint8_t(V::MoveTo));
      if (weld_case)
        p.points.insert(p.points.end(), {centre[0], centre[1]});
      else
        p.points.insert(p.points.end(), {coord(0), coord(1)});
      const int segs = 1 + int(rng() % 6);
      for (int k = 0; k < segs; ++k) {
        const std::uint64_t r = rng() % 4;
        const V v = r == 0 || (ordinary && rng() % 2) ? V::LineTo : r == 1 ? V::QuadTo : V::CubicTo;
        if (v != V::LineTo) lines_only = false;
        p.verbs.push_back(std::uint8_t(v));
        for (std::size_t q = 0; q < vc_count(std::uint8_t(v)); ++q) p.points.insert(p.points.end(), {coord(0), coord(1)});
      }
      if (weld_case || rng() % 2) p.verbs.push_back(std::uint8_t(V::Close));
    }
    for (ViewCut what : {ViewCut::Fill, ViewCut::Stroke}) {
      ViewCutStats st;
      const EvaluatedPath out = view_cut(p, w, half, what, &st);
      ++cuts;
      // The work bound (curve_clip.h): at most kViewCutWidest pieces of one segment at any depth;
      // and in the ordinary range, the depth log2(curve size / box) and a few thousand pieces.
      bool ok = st.widest <= kViewCutWidest && st.most <= kViewCutWidest * std::size_t(st.deepest + 1);
      if (ordinary && !(st.deepest <= 64 && st.most <= 4096)) ok = false;
      if (st.most > kViewCutPieces) ok = false;  // holds by construction (pieces() stops there): guards a broken cap
      if (ordinary) {
        ordinary_most = std::max(ordinary_most, st.most);
        ordinary_product = std::max(ordinary_product, st.widest * std::size_t(st.deepest + 1));
        ordinary_deepest = std::max(ordinary_deepest, st.deepest);
      }
      std::string why = ok ? "" : "work: " + std::to_string(st.widest) + " pieces at one depth, " + std::to_string(st.most) +
                                      " in all to depth " + std::to_string(st.deepest);
      widest = std::max(widest, st.widest);
      if (st.deepest >= kViewCutDepth || st.most + 2 >= kViewCutPieces) {
        ++at_cap;
        ++at_cap_by_kind[std::size_t(kind)];
        at_cap_ordinary += ordinary;
      }
      // What is written: p - q0, q0 the writer's anchor clamped into the cut's bounds, in float32.
      Bounds ob;
      for (std::size_t k = 0; k + 1 < out.points.size(); k += 2)
        if (std::isfinite(out.points[k]) && std::isfinite(out.points[k + 1])) {
          ob.min = {std::min(ob.min[0], out.points[k]), std::min(ob.min[1], out.points[k + 1]), 0};
          ob.max = {std::max(ob.max[0], out.points[k]), std::max(ob.max[1], out.points[k + 1]), 0};
        }
      const std::array<double, 2> q0 = ob.empty() ? std::array<double, 2>{0, 0} : rebase_anchor(w, ob);
      auto f32 = [](double v) { return std::isfinite(float(v)); };
      bool held_input = true;  // every input coordinate finite in float32: what the plain form writes whole
      for (double v : p.points) held_input = held_input && f32(v);
      bool under_half = true;  // every input coordinate within half of float32's largest value
      for (double v : p.points) under_half = under_half && std::abs(v) <= 0.5 * double(std::numeric_limits<float>::max());
      bool unheld_here = false;
      std::size_t need = 0;
      for (std::uint8_t v : out.verbs) need += vc_count(v);
      if (ok && need * 2 != out.points.size()) ok = false, why = "malformed";
      for (std::size_t k = 0; ok && k + 1 < out.points.size(); k += 2) {
        const double x = out.points[k], y = out.points[k + 1];
        if (!unheld_here && (!std::isfinite(float(x - q0[0])) || !std::isfinite(float(y - q0[1])))) {
          // Counted apart (and failed at the end), so the sweep's other properties are still checked.
          unheld_here = true;
          ++unheld;
          ++unheld_by_kind[std::size_t(kind)];
          if (held_input) ++unheld_held_input;
          if (unheld_cases.size() < 6)
            unheld_cases.push_back("case " + std::to_string(c) + (what == ViewCut::Fill ? " fill" : " stroke") + ", kind " +
                                   std::to_string(kind) + ", input reach " + std::to_string(reach) + ": p - q0 = (" +
                                   std::to_string(x - q0[0]) + ", " + std::to_string(y - q0[1]) + ")");
        }
        const auto q = vc_image(w, x, y);
        const double ex = 0x1p-40 * (std::abs(w[0] * x) + std::abs(w[4] * y) + std::abs(w[12]));
        const double ey = 0x1p-40 * (std::abs(w[1] * x) + std::abs(w[5] * y) + std::abs(w[13]));
        if (ok && !(std::abs(q[0]) <= 1.25 * half[0] * (1 + 0x1p-10) + ex && std::abs(q[1]) <= 1.25 * half[1] * (1 + 0x1p-10) + ey))
          ok = false, why = "outside: (" + std::to_string(q[0] / half[0]) + ", " + std::to_string(q[1] / half[1]) + ") half extents";
      }
      if (ok && (unheld_here || !held_input)) {
        // Cut each segment alone (a stroke) or each subpath alone (a fill): its pieces are the ones
        // the whole cut writes for it, about the whole cut's q0.
        auto rebased_drops = [&](const EvaluatedPath& part) {
          const EvaluatedPath o = view_cut(part, w, half, what);
          for (std::size_t k = 0; k + 1 < o.points.size(); k += 2)
            if (!f32(o.points[k] - q0[0]) || !f32(o.points[k + 1] - q0[1])) return true;
          return false;
        };
        auto tally = [&](const EvaluatedPath& part) {
          bool plain = false;
          for (double v : part.points) plain = plain || !f32(v);
          const bool rebased = rebased_drops(part);
          drop_both += plain && rebased;
          drop_plain_only += plain && !rebased;
          if (rebased && !plain && !under_half) ++drop_rebased_only_past_half;
          if (rebased && !plain && under_half) {
            ++drop_rebased_only;
            if (drop_cases.size() < 6) drop_cases.push_back("case " + std::to_string(c) + (what == ViewCut::Fill ? " fill" : " stroke") +
                                                            ", kind " + std::to_string(kind));
          }
        };
        std::size_t at = 0;
        std::array<double, 2> pen{0, 0}, start{0, 0};
        EvaluatedPath sub;  // the fill's current subpath
        auto flush = [&] {
          if (!sub.verbs.empty()) tally(sub);
          sub = EvaluatedPath{};
        };
        for (std::uint8_t v : p.verbs) {
          const std::size_t n = vc_count(v);
          if (v == std::uint8_t(V::MoveTo)) {
            if (what == ViewCut::Fill) flush();
            pen = start = {p.points[2 * at], p.points[2 * at + 1]};
          }
          if (what == ViewCut::Fill) {
            sub.verbs.push_back(v);
            for (std::size_t k = 0; k < n; ++k) sub.points.insert(sub.points.end(), {p.points[2 * (at + k)], p.points[2 * (at + k) + 1]});
          } else if (v != std::uint8_t(V::MoveTo)) {  // one segment, from the pen; a Close is its line home
            EvaluatedPath seg;
            seg.verbs = {std::uint8_t(V::MoveTo), v == std::uint8_t(V::Close) ? std::uint8_t(V::LineTo) : v};
            seg.points = {pen[0], pen[1]};
            if (v == std::uint8_t(V::Close)) seg.points.insert(seg.points.end(), {start[0], start[1]});
            for (std::size_t k = 0; k < n; ++k) seg.points.insert(seg.points.end(), {p.points[2 * (at + k)], p.points[2 * (at + k) + 1]});
            tally(seg);
          }
          if (n) pen = {p.points[2 * (at + n - 1)], p.points[2 * (at + n - 1) + 1]};
          if (v == std::uint8_t(V::Close)) pen = start;
          at += n;
        }
        if (what == ViewCut::Fill) flush();
      }
      if (what == ViewCut::Fill && ok) {  // every subpath closed
        for (std::size_t k = 0; k < out.verbs.size(); ++k)
          if (out.verbs[k] == std::uint8_t(V::MoveTo) && k > 0 && out.verbs[k - 1] != std::uint8_t(V::Close)) ok = false, why = "open";
        if (!out.verbs.empty() && out.verbs.back() != std::uint8_t(V::Close)) ok = false, why = "open";
      }
      if (ok && ordinary && finite_in && what == ViewCut::Fill) {
        // Lines: anywhere in the box. Curves: within 0.7 of its half extents, since a piece small and
        // across an edge is replaced by its chord within a quarter of the edge (curve_clip.h), and
        // away from the curve by more than the flattening's error.
        const auto in = vc_flat(p, w), cut = vc_flat(out, w);
        const double reach_in = lines_only ? 0.99 : 0.7, near = lines_only ? 1e-6 * hs : 1e-3 * hs;
        for (int k = 0; k < 16; ++k) {
          const double x = reach_in * half[0] * u(rng), y = reach_in * half[1] * u(rng);
          bool near_edge = false;  // the winding of a point on an edge, to its rounding, is either side's
          for (const auto& poly : in)
            for (std::size_t e = 0; e < poly.size(); ++e)
              near_edge = near_edge || vc_distance({x, y}, poly[e], poly[(e + 1) % poly.size()]) < near;
          if (near_edge) continue;
          ++(lines_only ? winding_checked : curve_winding_checked);
          if (vc_winding(in, x, y) != vc_winding(cut, x, y)) ok = false, why = "winding";
        }
      }
      if (ok && ordinary && finite_in && what == ViewCut::Stroke) {
        // Every point of the input's lines and curves in the box is on what is written.
        const double tol = lines_only ? 1e-6 * hs : 1e-3 * hs;
        // Points on the input: along its lines, and its curves' flattened vertices (on the curve).
        const auto in = vc_flat(p, w, 64), got = vc_flat(out, w);
        for (const auto& poly : in)
          for (std::size_t e = 0; e + 1 < poly.size(); ++e)
            for (double t = lines_only ? 0.05 : 0.0; t < 1; t += lines_only ? 0.1 : 1.0) {
              const std::array<double, 2> q{poly[e][0] + t * (poly[e + 1][0] - poly[e][0]), poly[e][1] + t * (poly[e + 1][1] - poly[e][1])};
              if (!(std::abs(q[0]) < 0.99 * half[0] && std::abs(q[1]) < 0.99 * half[1])) continue;
              ++kept_checked;
              double best = 1e300;
              for (const auto& g : got)
                for (std::size_t f = 0; f + 1 < g.size(); ++f) best = std::min(best, vc_distance(q, g[f], g[f + 1]));
              if (!(best <= tol)) ok = false, why = "dropped in the box by " + std::to_string(best / hs);
            }
        // The weld: a closed subpath alone, its first point in the box: written whole with its
        // Close, or with its first point inside a run (a segment into it and one out of it).
        if (ok && subpaths == 1 && p.verbs.back() == std::uint8_t(V::Close) &&
            std::abs(vc_image(w, p.points[0], p.points[1])[0]) < 0.9 * half[0] &&
            std::abs(vc_image(w, p.points[0], p.points[1])[1]) < 0.9 * half[1] && !out.verbs.empty() &&
            out.verbs.back() != std::uint8_t(V::Close)) {
          ++welds_checked;
          bool inside_run = false;
          std::size_t at = 0;
          for (std::size_t k = 0; k < out.verbs.size(); ++k) {
            const std::size_t c = vc_count(out.verbs[k]);
            at += c;
            if (!c || out.verbs[k] == std::uint8_t(V::MoveTo)) continue;
            const bool here = out.points[2 * (at - 1)] == p.points[0] && out.points[2 * (at - 1) + 1] == p.points[1];
            const bool more = k + 1 < out.verbs.size() && out.verbs[k + 1] != std::uint8_t(V::MoveTo);
            inside_run = inside_run || (here && more);
          }
          if (!inside_run) ok = false, why = "not welded at its first point";
        }
      }
      if (const char* dbg = std::getenv("VC_CASE"); dbg && std::atoi(dbg) == c) {
        std::printf("world %.17g %.17g %.17g %.17g %.17g %.17g half %.17g %.17g\n", w[0], w[1], w[4], w[5], w[12], w[13],
                    half[0], half[1]);
        auto dump = [&](const char* tag, const EvaluatedPath& q) {
          std::printf("%s:", tag);
          std::size_t at = 0;
          for (std::uint8_t v : q.verbs) {
            std::printf(" %d", int(v));
            for (std::size_t k = 0; k < vc_count(v); ++k, ++at) {
              const auto im = vc_image(w, q.points[2 * at], q.points[2 * at + 1]);
              std::printf(" (%.6g %.6g)", im[0] / half[0], im[1] / half[1]);
            }
          }
          std::printf("\n");
        };
        dump("in", p);
        dump(what == ViewCut::Fill ? "fill" : "stroke", out);
      }
      if (!ok) {
        ++failures;
        ADD_FAILURE() << "case " << c << " (" << (what == ViewCut::Fill ? "fill" : "stroke") << "), kind " << kind
                      << ", half " << half[0] << " x " << half[1] << ", pieces " << st.most << ": " << why;
      }
    }
  }
  std::printf("ViewCut sweep: %zu windings (lines), %zu windings (curves), %zu kept points and %zu welds checked; at most "
              "%zu pieces of one segment at one depth\n",
              winding_checked, curve_winding_checked, kept_checked, welds_checked, widest);
  EXPECT_GT(winding_checked, 1000u);
  EXPECT_GT(curve_winding_checked, 1000u);
  EXPECT_GT(kept_checked, 1000u);
  EXPECT_GT(welds_checked, 100u);
  std::printf("ViewCut sweep: %zu of %zu cuts write a point p - q0 float32 does not hold (%zu with input coordinates "
              "float32 holds); %zu cuts reached the split's depth or piece cap\n",
              unheld, cuts, unheld_held_input, at_cap);
  std::printf("  unheld by world kind (identity, zoom, turned, singular, a zero scale, extreme): %zu %zu %zu %zu %zu %zu\n",
              unheld_by_kind[0], unheld_by_kind[1], unheld_by_kind[2], unheld_by_kind[3], unheld_by_kind[4], unheld_by_kind[5]);
  for (const std::string& u : unheld_cases) std::printf("  %s\n", u.c_str());
  // Finite in float32 whenever the input is (curve_clip.h); a segment whose input float32 cannot
  // hold is dropped by narrowed_path, as the plain form drops it, and only such a segment.
  EXPECT_EQ(unheld_held_input, 0u) << "every point written, p - q0, is finite in float32 when the input is";
  std::printf("ViewCut sweep, float32 drops by segment (a fill: by subpath): %zu in both forms, %zu in the plain form "
              "only (the re-based form writes its piece in the box, if any), %zu in the re-based form only\n",
              drop_both, drop_plain_only, drop_rebased_only);
  for (const std::string& d : drop_cases) std::printf("  re-based only: %s\n", d.c_str());
  EXPECT_GT(drop_both, 100u);
  std::printf("  re-based only, with an input coordinate past half of float32's largest: %zu (the named limit)\n",
              drop_rebased_only_past_half);
  EXPECT_EQ(drop_rebased_only, 0u)
      << "below half of float32's largest input coordinate, the re-based form drops for float32 only what the plain form drops";
  // The work bound: over the ordinary range, a segment takes at most widest x (deepest + 1) pieces,
  // and that product stays under the cap by a margin of 16 (measured: 176 against 4,096); nowhere does a segment exceed the cap,
  // which is the design's figure (a curve costs at most a few thousand pieces).
  std::printf("ViewCut sweep, ordinary range: at most %zu pieces of one segment, widest x (deepest + 1) at most %zu, "
              "deepest %d; cap %zu\n",
              ordinary_most, ordinary_product, ordinary_deepest, kViewCutPieces);
  EXPECT_LE(ordinary_most, ordinary_product);  // holds by construction (a sum over depths of at most widest each)
  EXPECT_LE(16 * ordinary_product, kViewCutPieces);
  EXPECT_LE(kViewCutPieces, std::size_t(4096)) << "the design's figure: a curve costs at most a few thousand pieces";
  // The caps bind only past the ordinary range and in the worlds whose image rounding exceeds the box.
  std::printf("ViewCut sweep, caps reached by world kind (identity, zoom, turned, singular, a zero scale, extreme): "
              "%zu %zu %zu %zu %zu %zu; ordinary %zu\n",
              at_cap_by_kind[0], at_cap_by_kind[1], at_cap_by_kind[2], at_cap_by_kind[3], at_cap_by_kind[4], at_cap_by_kind[5],
              at_cap_ordinary);
  EXPECT_EQ(at_cap_ordinary, 0u);
  EXPECT_EQ(at_cap_by_kind[0] + at_cap_by_kind[1] + at_cap_by_kind[2], 0u) << "no cap in the non-degenerate, non-extreme kinds";
}

TEST(ViewCut, AFillCrossingItCannotPlaceIsRefusedAndOneOutsideIsNot) {
  // A square of half side 1e16 turned by 0.29 about the box: its edges cross the box's edge lines
  // with both ends far, which the cut does not place (C3's ruling on the bounded read, finding 1).
  // A square simply outside the box is no refusal.
  const std::array<double, 2> half{16, 9};
  const double R = 1e16, a = 0.29, c = std::cos(a), sn = std::sin(a);
  std::vector<double> pts;
  for (const auto& q : std::vector<std::array<double, 2>>{{-R, -R}, {R, -R}, {R, R}, {-R, R}})
    pts.insert(pts.end(), {c * q[0] - sn * q[1], sn * q[0] + c * q[1]});
  EvaluatedPath far = vc_path({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {});
  far.points = pts;
  std::size_t refused = 0;
  const EvaluatedPath out = view_cut(far, kIdentity, half, ViewCut::Fill, nullptr, &refused);
  EXPECT_EQ(refused, 1u);
  EXPECT_TRUE(out.verbs.empty());
  const EvaluatedPath outside = vc_path({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {100, 100, 200, 100, 150, 200});
  refused = 0;
  EXPECT_TRUE(view_cut(outside, kIdentity, half, ViewCut::Fill, nullptr, &refused).verbs.empty());
  EXPECT_EQ(refused, 0u);
  refused = 0;  // a square around the box, its corners near: cut, no refusal
  const EvaluatedPath near = vc_path({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close}, {-100, -100, 100, -100, 100, 100, -100, 100});
  EXPECT_FALSE(view_cut(near, kIdentity, half, ViewCut::Fill, nullptr, &refused).verbs.empty());
  EXPECT_EQ(refused, 0u);
}

TEST(ViewCut, ReBasedPointsOverflowOnlyPastHalfOfFloat32sLargestCoordinate) {
  // The bounded read's counterexample (finding 5): world diag(4e-38, 1), translation (-2, -2000); a
  // line from (-3e38, 2000) to (3e38, 2000), wholly in the box. The anchor, the preimage of the
  // view's centre, is (5e37, 2000), inside the line's bounds; p - q0 = -3.5e38 at the left end
  // overflows float32 though every input coordinate holds. With the ends at half of float32's largest
  // value (1.7e38), every p - q0 holds: the limit curve_clip.h names.
  Mat4 w = kIdentity;
  w[0] = 4e-38, w[12] = -2, w[13] = -2000;
  const std::array<double, 2> half{16, 9};
  const double fmax = double(std::numeric_limits<float>::max());
  for (const double x : {3e38, 0.5 * fmax}) {
    const EvaluatedPath p = vc_path({V::MoveTo, V::LineTo}, {-x, 2000, x, 2000});
    const EvaluatedPath out = view_cut(p, w, half, ViewCut::Stroke);
    ASSERT_EQ(out.points.size(), 4u) << x;
    Bounds b;
    b.min = {std::min(out.points[0], out.points[2]), 2000, 0};
    b.max = {std::max(out.points[0], out.points[2]), 2000, 0};
    const std::array<double, 2> q0 = rebase_anchor(w, b);
    bool held = true;
    for (std::size_t k = 0; k + 1 < out.points.size(); k += 2)
      held = held && std::isfinite(float(out.points[k] - q0[0])) && std::isfinite(float(out.points[k + 1] - q0[1]));
    EXPECT_TRUE(std::isfinite(float(x))) << x << ": the plain form holds the input";
    EXPECT_EQ(held, x <= 0.5 * fmax) << x << ": q0 = (" << q0[0] << ", " << q0[1] << ")";
  }
}

TEST(ViewCut, AHugeCurveIsSplitWithinItsBudget) {
  // Control points at 1e300 and a box of half extent 1: the split runs about a thousand levels
  // deep along the box and stops within its stated work.
  const EvaluatedPath p = vc_path({V::MoveTo, V::CubicTo}, {-1e300, -0.5, 1e300, 1e300, -1e300, -1e300, 1e300, 0.5});
  for (ViewCut what : {ViewCut::Fill, ViewCut::Stroke}) {
    ViewCutStats st;
    const auto t0 = std::chrono::steady_clock::now();
    const EvaluatedPath out = view_cut(p, kIdentity, {1, 1}, what, &st);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    EXPECT_LE(st.widest, kViewCutWidest);
    EXPECT_LE(st.most, kViewCutWidest * std::size_t(st.deepest + 1));
    std::printf("ViewCut huge curve (%s): %zu pieces to depth %d, at most %zu at one depth, %.3f ms\n",
                what == ViewCut::Fill ? "fill" : "stroke", st.most, st.deepest, st.widest, secs * 1e3);
    EXPECT_LT(secs, 1.0);
    for (double v : out.points) EXPECT_LE(std::abs(v), 1.25 * (1 + 0x1p-10));
  }
}

}  // namespace
}  // namespace palladion::eval::test
