// The clip of a plotted curve to a box about the view (C3 V7, M2; curve_clip.h): the
// function alone, and through the evaluator on built packages.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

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

TEST(CurveClip, AChordAcrossTheWholeBoxIsCutAtBothEdges) {
  // Both crossings of a chord 2e20 long lie within 1e-17 of its middle's parameter,
  // finer than a double resolves there: each is solved from its nearer end, exactly.
  for (double dir : {1.0, -1.0}) {
    const auto p = polyline({{V::MoveTo, {-1e20 * dir, 0}}, {V::LineTo, {1e20 * dir, 0}}});
    const auto out = clip_curve(p, bounds_of(*p), kIdentity, {2048, 1024});
    ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo})) << dir;
    const std::array<double, 4> want = {-2048 * dir, 0, 2048 * dir, 0};
    for (std::size_t k = 0; k < 4; ++k) EXPECT_NEAR(out->points[k], want[k], 1e-9) << dir << " " << k;
  }
  // A diagonal: its crossings of x = -2048 and y = -1024 round to one parameter, and it
  // enters and leaves through y = -1024 and y = 1024, not at x = -2048.
  const auto d = polyline({{V::MoveTo, {-1e20, -1e20}}, {V::LineTo, {1e20, 1e20}}});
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

TEST(CurveClip, OnlyAnOpenPolylineIsCut) {
  const auto p = polyline({{V::MoveTo, {0, 0}}, {V::LineTo, {1e9, 0}}});
  auto curved = std::make_shared<EvaluatedPath>(*p);
  curved->verbs.push_back(std::uint8_t(V::CubicTo));
  curved->points.insert(curved->points.end(), {1, 1, 2, 2, 3, 3});
  EXPECT_EQ(clip_curve(curved, bounds_of(*curved), kIdentity, {10, 10}).get(), curved.get());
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

/// The world x, y of local (x, y) through a matrix's 2D affine.
std::array<double, 2> to_world(const Mat4& m, double x, double y) {
  return {m[0] * x + m[4] * y + m[12], m[1] * x + m[5] * y + m[13]};
}

/// Every point of `p` is finite and lies in the closed box, measured in world coordinates
/// through `m`'s 2D affine, with a slack of 1e-9 of the box's half extent (the rounding
/// of the matrix product on a point near the box).
void expect_in_box(const EvaluatedPath& p, const Mat4& m, const std::array<double, 2>& half, const char* what) {
  for (std::size_t i = 0; i < p.points.size(); i += 2) {
    ASSERT_TRUE(std::isfinite(p.points[i]) && std::isfinite(p.points[i + 1])) << what << " point " << i / 2;
    const auto w = to_world(m, p.points[i], p.points[i + 1]);
    EXPECT_LE(std::abs(w[0]), half[0] * (1 + 1e-9)) << what << " point " << i / 2;
    EXPECT_LE(std::abs(w[1]), half[1] * (1 + 1e-9)) << what << " point " << i / 2;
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
  // Outside the domain where the cut is exact (curve_clip.h): where it falls is not
  // asserted here, only that every point written is finite and in the box, and that
  // the clip returns.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  {  // (a) the exact chord misses the box by 8192; its ends' doubles put it through.
    const auto p = polyline({{V::MoveTo, {-1e20, -1e20}}, {V::LineTo, {1e20, std::nextafter(1e20, 2e20)}}});
    expect_in_box(*clip_curve(p, bounds_of(*p), kIdentity, half), kIdentity, half, "(a)");
  }
  {  // (b) a vertical chord under a translation the ends' doubles lose.
    Mat4 m = kIdentity;
    m[13] = 2000;
    const auto p = polyline({{V::MoveTo, {0, -1e20}}, {V::LineTo, {0, 1e20}}});
    expect_in_box(*clip_curve(p, bounds_of(*p), m, half), m, half, "(b)");
  }
  // Any finite input: chords between points of every magnitude to 1e300, under zooms
  // and shifts (a fixed sequence).
  std::uint64_t state = 0x9E3779B97F4A7C15ull;
  auto next = [&] {
    state ^= state << 13, state ^= state >> 7, state ^= state << 17;
    return state;
  };
  auto coordinate = [&] {
    const double mantissa = double(next() >> 11) * 0x1p-53 * 2 - 1;
    return std::ldexp(mantissa, int(next() % 1000) - 30);
  };
  for (int k = 0; k < 2000; ++k) {
    Mat4 m = kIdentity;
    m[0] = m[5] = std::ldexp(1.0, int(next() % 40) - 20);
    m[4] = (k % 3 == 0) ? 0.25 * m[0] : 0.0;  // a shear now and then
    m[12] = coordinate() * 1e-290, m[13] = double(int(next() % 4001) - 2000);
    const auto p = polyline({{V::MoveTo, {coordinate(), coordinate()}},
                             {V::LineTo, {coordinate(), coordinate()}},
                             {V::LineTo, {coordinate() * 1e-300, coordinate() * 1e-300}}});
    expect_in_box(*clip_curve(p, bounds_of(*p), m, half), m, half, "sweep");
  }
}

TEST(CurveClip, ADecisionIsAComparisonOfWorldCoordinates) {
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  {  // Wholly below the box: its entry parameter rounds to 1. Nothing is drawn.
    const auto p = polyline({{V::MoveTo, {0, -10000}}, {V::LineTo, {0, std::nextafter(-half[1], -2e3)}}});
    EXPECT_TRUE(clip_curve(p, bounds_of(*p), kIdentity, half)->verbs.empty());
  }
  {  // World ends exactly 0 and 4000 through a local offset of 1e12: local doubles there are
     // coarser than the edge; the part in the box is drawn, not dropped.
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
  return std::nextafter(a, std::numeric_limits<double>::infinity()) - a;
}

/// The clip's displacement unit on world axis k at local point (x, y): the spacing of the
/// local doubles there through the matrix's row, plus the spacing of the world doubles
/// the image is rounded to. The bound the clip states is kBound of these (curve_clip.h).
double unit(const Mat4& m, int k, double x, double y) {
  const double a = m[std::size_t(k)], c = m[std::size_t(4 + k)], e = m[std::size_t(12 + k)];
  return spacing_at(std::max(std::abs(x), std::abs(y))) * (std::abs(a) + std::abs(c)) +
         spacing_at(std::abs(a * x) + std::abs(c * y) + std::abs(e));
}
constexpr double kBound = 4;

/// The parameter of the chord a -> b's exact crossing interval with the box of half
/// extents `h` (Liang–Barsky in double-double on the exact images), or nothing.
std::optional<std::array<DD, 2>> visible(const Mat4& m, const std::array<double, 2>& a, const std::array<double, 2>& b,
                                         const std::array<double, 2>& h) {
  if (!(h[0] > 0 && h[1] > 0)) return std::nullopt;  // a margin wider than the box: nothing to cover
  DD t_in{0, 0}, t_out{1, 0};
  for (int k = 0; k < 2; ++k) {
    const DD ia = image(m, k, a[0], a[1]), ib = image(m, k, b[0], b[1]);
    const DD d = sub(ib, ia);
    const DD lo{-h[std::size_t(k)], 0}, hi{h[std::size_t(k)], 0};
    if (value_of(d) == 0) {
      if (less(ia, lo) || less(hi, ia)) return std::nullopt;
      continue;
    }
    DD t1 = div(sub(lo, ia), d), t2 = div(sub(hi, ia), d);
    if (less(t2, t1)) std::swap(t1, t2);
    if (less(t_in, t1)) t_in = t1;
    if (less(t2, t_out)) t_out = t2;
  }
  if (!less(t_in, t_out)) return std::nullopt;
  return std::array<DD, 2>{t_in, t_out};
}

/// The parameter of local point p along a -> b, by the coordinate the chord moves most in.
DD parameter(const std::array<double, 2>& a, const std::array<double, 2>& b, const std::array<double, 2>& p) {
  const int j = std::abs(b[1] - a[1]) > std::abs(b[0] - a[0]) ? 1 : 0;
  return div(two_sum(p[std::size_t(j)], -a[std::size_t(j)]), two_sum(b[std::size_t(j)], -a[std::size_t(j)]));
}

TEST(CurveClip, AStepThatLeavesTheImageUnmovedStillReachesTheEdge) {
  // W1: a shear (world x = x - y, y = x - 5y + 40000) under which the chord from local
  // (10000, 10000) to (15000, 11000) images exactly (0, 0) -> (4000, 0). A step of both
  // local coordinates by one double leaves x - y where it was; the repair moves along
  // the chord, so the piece in the box runs to the edge at x = half.
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  Mat4 m = kIdentity;
  m[0] = 1, m[4] = -1, m[1] = 1, m[5] = -5, m[13] = 40000;
  const auto p = polyline({{V::MoveTo, {10000, 10000}}, {V::LineTo, {15000, 11000}}});
  CurveClipStats stats;
  const auto out = clip_curve(p, bounds_of(*p), m, half, &stats);
  ASSERT_EQ(out->verbs, verbs({V::MoveTo, V::LineTo}));
  EXPECT_EQ(out->points[0], 10000);
  EXPECT_EQ(out->points[1], 10000);
  const double x = value_of(image(m, 0, out->points[2], out->points[3]));
  EXPECT_LE(x, half[0]);
  EXPECT_LE(half[0] - x, kBound * unit(m, 0, out->points[2], out->points[3]));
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

/// The adversarial sweep: every chord, equal ends included, between local points whose
/// images are (near) a set of world coordinates, through twenty matrices: diagonal ones,
/// rotations (45 degrees, and 0.3 rad), the shear above, a reflection, a rotation with
/// unequal scales; each new one also scaled by 1000 and under a far translation undone
/// by a local offset. Local points through the full affine inverse. On every input:
/// (i) what is written is finite and in the box as the clip computes images (no slack);
/// (ii) on the original chord; (iii) nothing where both ends lie beyond one edge;
/// (iv) displacement: every written point that is not an original end images, exactly,
/// within kBound units of an edge (`unit`); (v) nothing in view dropped: the part of the
/// exact chord in the box shrunk by kBound + 1 units, and by twice the rounding of its
/// ends' images (where the clip's decisions can put it), lies within what is written;
/// (vi) the round cap is never reached.
TEST(CurveClip, TheSweepHoldsEveryProperty) {
  const std::array<double, 2> half = curve_clip_half_extents({8.0 * 16 / 9, 8});
  std::vector<double> xs = {0, 1, half[0], std::nextafter(half[0], 0.0), std::nextafter(half[0], 1e300), 2 * half[0],
                            1e4, 1e9, 1e15, 6000, 1e20};
  std::vector<double> ys = {0, 1, half[1], std::nextafter(half[1], 0.0), std::nextafter(half[1], 1e300), 2 * half[1],
                            1e4, 1e9, 1e15, 6000, 1e20};
  for (auto* v : {&xs, &ys}) {
    const std::size_t n = v->size();
    for (std::size_t k = 1; k < n; ++k) v->push_back(-(*v)[k]);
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
  std::size_t segments = 0;
  int max_rounds = 0;
  double worst_displacement = 0;  // in units, over every cut written
  for (const Case& c : cases) {
    const Mat4& m = c.m;
    auto wx = [&](double x, double y) { return m[0] * x + m[4] * y + m[12]; };
    auto wy = [&](double x, double y) { return m[1] * x + m[5] * y + m[13]; };
    auto code = [&](double x, double y) {
      return (!(x >= -half[0]) ? 1 : 0) | (!(x <= half[0]) ? 2 : 0) | (!(y >= -half[1]) ? 4 : 0) |
             (!(y <= half[1]) ? 8 : 0);
    };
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
    // (v)'s margin, per axis: kBound units and one more (a written point lies off the exact
    // chord by the rounding of its local doubles, one unit, so the chord's point at its
    // parameter may lie that much farther in; in the box, |local| is largest at a corner,
    // |local| being convex), plus where the clip's decisions can put the chord: its ends'
    // images are rounded, by up to the spacing of doubles at the sum of their terms, and
    // every point of the chord is placed between them (curve_clip.h's domain).
    auto shrunk_for = [&](const std::array<double, 2>& a, const std::array<double, 2>& b) {
      std::array<double, 2> h{};
      for (int k = 0; k < 2; ++k) {
        double rounding = 0;
        for (const auto& e : {a, b})
          rounding = std::max(rounding, spacing_at(std::abs(m[std::size_t(k)] * e[0]) +
                                                   std::abs(m[std::size_t(4 + k)] * e[1]) +
                                                   std::abs(m[std::size_t(12 + k)])));
        h[std::size_t(k)] = half[std::size_t(k)] - (kBound + 1) * unit(m, k, reach, reach) - 2 * rounding;
      }
      return h;
    };
    std::vector<std::array<double, 2>> pts;
    for (double x : xs)
      for (double y : ys) pts.push_back(local(x, y));
    for (const auto& a : pts)
      for (const auto& b : pts) {
        ++segments;
        const auto p = polyline({{V::MoveTo, a}, {V::LineTo, b}});
        CurveClipStats stats;
        const auto out = clip_curve(p, bounds_of(*p), m, half, &stats);
        max_rounds = std::max(max_rounds, stats.max_rounds);
        const int c0 = code(wx(a[0], a[1]), wy(a[0], a[1])), c1 = code(wx(b[0], b[1]), wy(b[0], b[1]));
        auto where = [&] {
          char s[256];
          std::snprintf(s, sizeof s, "%s (%.17g, %.17g) -> (%.17g, %.17g)", c.name.c_str(), a[0], a[1], b[0], b[1]);
          return std::string(s);
        };
        const double dx = b[0] - a[0], dy = b[1] - a[1];
        const double len = std::hypot(dx, dy);
        const double scale = std::max({std::abs(a[0]), std::abs(a[1]), std::abs(b[0]), std::abs(b[1])});
        for (std::size_t i = 0; i < out->points.size(); i += 2) {
          const double x = out->points[i], y = out->points[i + 1];
          // (i) finite and in the box, with no slack.
          ASSERT_TRUE(std::isfinite(x) && std::isfinite(y)) << where();
          ASSERT_EQ(code(wx(x, y), wy(x, y)), 0) << where() << " point " << i / 2;
          if (len > 0) {  // (ii) on the chord, to the rounding of a point of this size
            const double tp = ((x - a[0]) * dx + (y - a[1]) * dy) / (len * len);
            ASSERT_GE(tp, -1e-12) << where();
            ASSERT_LE(tp, 1 + 1e-12) << where();
            ASSERT_LE(std::abs((x - a[0]) * dy - (y - a[1]) * dx) / len, 16 * 0x1p-52 * scale) << where();
          } else {
            ASSERT_TRUE(x == a[0] && y == a[1]) << where();
          }
          // (iv) a cut lies within kBound units of an edge, its image taken exactly.
          const std::array<double, 2> pt = {x, y};
          if (pt == a || pt == b) continue;
          double nearest = std::numeric_limits<double>::infinity();
          for (int k = 0; k < 2; ++k) {
            const double w = value_of(image(m, k, x, y)), h = half[std::size_t(k)];
            nearest = std::min(nearest, std::min(std::abs(w - h), std::abs(w + h)) / unit(m, k, x, y));
          }
          worst_displacement = std::max(worst_displacement, nearest);
          ASSERT_LE(nearest, kBound) << where() << " point " << i / 2;
        }
        // (iii) no false stroke.
        if (c0 & c1) {
          ASSERT_TRUE(out->verbs.empty()) << where();
          continue;
        }
        if (c0 == 0 || c1 == 0) ASSERT_FALSE(out->verbs.empty()) << where();
        // (v) the exact chord's part in the shrunk box lies within what is written.
        if (len == 0) continue;
        const auto shrunk = shrunk_for(a, b);
        const auto in = visible(m, a, b, shrunk);
        if (!in) continue;
        ASSERT_EQ(out->verbs.size(), 2u) << where();
        DD t0 = parameter(a, b, {out->points[0], out->points[1]}), t1 = parameter(a, b, {out->points[2], out->points[3]});
        if (less(t1, t0)) std::swap(t0, t1);
        auto describe = [&] {
          char s[512];
          const double x0 = out->points[0], y0 = out->points[1], x1 = out->points[2], y1 = out->points[3];
          std::snprintf(s, sizeof s,
                        " out (%.17g, %.17g)->(%.17g, %.17g) images (%.17g, %.17g)->(%.17g, %.17g) units (%.3g, %.3g) "
                        "dt %.3g shrunk (%.17g, %.17g)",
                        x0, y0, x1, y1, value_of(image(m, 0, x0, y0)), value_of(image(m, 1, x0, y0)),
                        value_of(image(m, 0, x1, y1)), value_of(image(m, 1, x1, y1)), unit(m, 0, x0, y0),
                        unit(m, 1, x0, y0), value_of(sub(t0, (*in)[0])), shrunk[0], shrunk[1]);
          return std::string(s);
        };
        ASSERT_FALSE(less((*in)[0], t0)) << where() << " starts late" << describe();
        ASSERT_FALSE(less(t1, (*in)[1])) << where() << " ends early" << describe();
      }
  }
  // (vi) never at the cap.
  EXPECT_LE(max_rounds, 4);
  EXPECT_EQ(cases.size(), 20u);
  EXPECT_GT(segments, 3800000u);
  RecordProperty("segments", std::to_string(segments));
  RecordProperty("max_rounds", max_rounds);
  RecordProperty("worst_displacement_units", std::to_string(worst_displacement));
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

TEST(CurveClip, ASteepLineIsAStrokeThroughTheFrame) {
  // y = 1e20 x sampled at its ends: one chord, whose part in view is a vertical stroke.
  Package s;
  const auto line = s.sampled(0, 0, 1, 2, {-1, -1e20, 1, 1e20});
  auto b = build(s);
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(0);
  const auto& path = *sc.nodes[line].geometry.path;
  ASSERT_EQ(path.verbs, verbs({V::MoveTo, V::LineTo}));
  EXPECT_NEAR(path.points[1], -1024, 1e-9);
  EXPECT_NEAR(path.points[3], 1024, 1e-9);
  EXPECT_LT(std::abs(path.points[0]), 1e-15);
  EXPECT_LT(std::abs(path.points[2]), 1e-15);
}

/// A square of half side 1e5 about the view, as a SampledCurve (4 sides, closed by its
/// last point), and what the evaluator makes of it at `frame`.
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
    return e->evaluate(e->grid().frame_start(frame)).nodes[node].geometry.path->verbs.size();
  }
};

TEST(CurveClip, ACurveThatCanShowAFillKeepsItsWholePolyline) {
  {  // No fill: every side lies outside the box, so nothing is left to draw.
    FarSquare f;
    EXPECT_EQ(f.verbs_at(0), 0u);
  }
  {  // A constant fill: the outline is closed to fill it, so it is drawn whole.
    FarSquare f;
    f.s.base(f.node, P::FillOpacity, constant({0.5}));
    EXPECT_EQ(f.verbs_at(0), 5u);
  }
  {  // A base that is an expression, even one that is 0.
    FarSquare f;
    f.s.base(f.node, P::FillOpacity, expr({(f.s.b.time() * 0.0).id}));
    EXPECT_EQ(f.verbs_at(0), 5u);
  }
  // A writer of any kind on FillOpacity, later in the scene, the base 0: every clip
  // kind lives in the property's track.
  for (int kind = 0; kind < 6; ++kind) {
    FarSquare f;
    const auto first = f.s.frames(10), second = f.s.frames(10), step = f.s.frames(0);
    f.s.t().root = f.s.seq({first, second, step});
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
    EXPECT_EQ(f.verbs_at(0), 5u) << kind;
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

}  // namespace
}  // namespace palladion::eval::test
