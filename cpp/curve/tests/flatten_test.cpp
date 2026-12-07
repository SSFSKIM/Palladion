#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include "palladion/curve/flatten.h"

using namespace palladion::curve;

namespace {

struct Rng {  // splitmix64: the same inputs on every host
  uint64_t s;
  double next() {
    uint64_t z = (s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return double((z ^ (z >> 31)) >> 11) * 0x1.0p-53;
  }
  float range(double a, double b) { return float(a + (b - a) * next()); }
};

double dist_to_segment(double px, double py, const Segment& s) {
  double dx = double(s.x1) - s.x0, dy = double(s.y1) - s.y0;
  double l2 = dx * dx + dy * dy;
  double t = l2 > 0 ? std::clamp(((px - s.x0) * dx + (py - s.y0) * dy) / l2, 0.0, 1.0) : 0.0;
  double ex = s.x0 + t * dx - px, ey = s.y0 + t * dy - py;
  return std::sqrt(ex * ex + ey * ey);
}

// The curve evaluated in double precision.
void eval(const Point* q, int n, double t, double& x, double& y) {
  double mt = 1 - t;
  if (n == 3) {
    x = mt * mt * q[0].x + 2 * mt * t * q[1].x + t * t * q[2].x;
    y = mt * mt * q[0].y + 2 * mt * t * q[1].y + t * t * q[2].y;
  } else {
    x = mt * mt * mt * q[0].x + 3 * mt * mt * t * q[1].x + 3 * mt * t * t * q[2].x + t * t * t * q[3].x;
    y = mt * mt * mt * q[0].y + 3 * mt * mt * t * q[1].y + 3 * mt * t * t * q[2].y + t * t * t * q[3].y;
  }
}

Path curve_path(const Point* q, int n) {
  Path p;
  p.move_to(q[0]);
  if (n == 3) p.quad_to(q[1], q[2]);
  else p.cubic_to(q[1], q[2], q[3]);
  return p;
}

}  // namespace

TEST(Flatten, LinesCloseEverySubpath) {
  Path p;
  p.move_to({0, 0}).line_to({4, 0}).line_to({4, 4});    // open: closed implicitly
  p.move_to({10, 10}).line_to({12, 10}).line_to({12, 10}).close();  // a repeated point adds nothing
  std::vector<Segment> s;
  Bounds b;
  std::vector<uint32_t> contours;
  flatten(p, Affine::translate(1, 0), 0.1f, s, {&b, nullptr, &contours});
  std::vector<Segment> want{{1, 0, 5, 0}, {5, 0, 5, 4}, {5, 4, 1, 0}, {11, 10, 13, 10}, {13, 10, 11, 10}};
  EXPECT_EQ(s, want);
  EXPECT_EQ(b.x0, 1);
  EXPECT_EQ(b.y1, 10);
  EXPECT_EQ(b.x1, 13);
  EXPECT_EQ(contours, (std::vector<uint32_t>{0, 3}));
}

TEST(Flatten, CurvesStayWithinTheTolerance) {
  Rng rng{7};
  for (int iter = 0; iter < 400; ++iter) {
    int n = iter % 2 ? 4 : 3;
    Point q[4];
    for (int k = 0; k < n; ++k) q[k] = {rng.range(-300, 300), rng.range(-300, 300)};
    float tol = iter % 3 == 0 ? 0.1f : iter % 3 == 1 ? 0.02f : 0.5f;
    std::vector<Segment> s;
    flatten(curve_path(q, n), Affine{}, tol, s);
    ASSERT_FALSE(s.empty());
    EXPECT_EQ(s.front().x0, q[0].x);
    EXPECT_EQ(s.front().y0, q[0].y);
    for (int i = 0; i <= 2000; ++i) {
      double x, y, d = 1e30;
      eval(q, n, i / 2000.0, x, y);
      for (size_t k = 0; k + 1 < s.size(); ++k) d = std::min(d, dist_to_segment(x, y, s[k]));  // the last closes
      ASSERT_LE(d, tol * 1.0001 + 1e-4) << "iteration " << iter << " t " << i / 2000.0;
    }
  }
}

TEST(Flatten, ACurveAndItsReverseGiveTheSameSegments) {
  Rng rng{11};
  for (int iter = 0; iter < 200; ++iter) {
    int n = iter % 2 ? 4 : 3;
    Point q[4], r[4];
    for (int k = 0; k < n; ++k) q[k] = {rng.range(-50, 50), rng.range(-50, 50)};
    if (iter % 10 == 1) q[3] = q[0];  // a cubic loop: endpoints alone cannot orient it
    for (int k = 0; k < n; ++k) r[k] = q[n - 1 - k];
    Affine m{1.3f, 0.2f, -0.4f, 0.9f, 17.25f, -3.5f};
    std::vector<Segment> a, b;
    flatten(curve_path(q, n), m, 0.1f, a);
    flatten(curve_path(r, n), m, 0.1f, b);
    if (!(q[0] == q[n - 1])) {  // the closing segments differ only in direction
      a.pop_back();
      b.pop_back();
    }
    ASSERT_EQ(a.size(), b.size());
    for (size_t k = 0; k < a.size(); ++k) {
      const Segment& u = a[k];
      const Segment& v = b[b.size() - 1 - k];
      ASSERT_EQ(u, (Segment{v.x1, v.y1, v.x0, v.y0})) << "iteration " << iter;
    }
  }
}

TEST(Flatten, PathsSharingAnEdgeFlattenItIdentically) {
  // Two regions split by one cubic, each traversing it in its own direction.
  Point a{10, 10}, c1{40, -20}, c2{60, 70}, b{90, 30};
  Path left, right;
  left.move_to(a).cubic_to(c1, c2, b).line_to({90, 100}).line_to({10, 100}).close();
  right.move_to(b).cubic_to(c2, c1, a).line_to({10, -50}).line_to({90, -50}).close();
  Affine m{2.5f, 0.1f, -0.3f, 2.5f, 100.125f, 7.75f};
  std::vector<Segment> l, r;
  flatten(left, m, 0.1f, l);
  flatten(right, m, 0.1f, r);
  size_t shared = 0;
  for (const Segment& s : l)
    for (const Segment& t : r) shared += s == Segment{t.x1, t.y1, t.x0, t.y0};
  EXPECT_GE(shared, 10u);
  double steps = curve_steps(std::vector<Point>{m.apply(a), m.apply(c1), m.apply(c2), m.apply(b)}.data(), 4, 0.1f);
  EXPECT_EQ(double(shared), steps);
}

TEST(Flatten, ACurveNeedingManyStepsKeepsTheTolerance) {
  // A wide parabola whose apex sits at the origin needs about 7071 uniform steps at 0.1: more
  // than one uniform pass takes, so it is split, and the chords near the apex stay within 0.1.
  const float L = 1e7f;
  Point q[3] = {{-L, -L / 2}, {0, L / 2}, {L, -L / 2}};
  EXPECT_GT(curve_steps(q, 3, 0.1f), kMaxCurveSteps);
  std::vector<Segment> s;
  flatten(curve_path(q, 3), Affine{}, 0.1f, s);
  double worst = 0;
  for (int i = -1000; i <= 1000; ++i) {  // the stretch |x| <= 500 around the apex
    double t = 0.5 + i * 2.5e-8, x, y, d = 1e30;
    eval(q, 3, t, x, y);
    for (size_t k = 0; k + 1 < s.size(); ++k) d = std::min(d, dist_to_segment(x, y, s[k]));
    worst = std::max(worst, d);
  }
  EXPECT_LE(worst, 0.1 * 1.0001 + 1e-3);
}

TEST(Flatten, AViewCullsAHugeCurveAndTheSegmentBoundIsExplicit) {
  // Needs about 4e6 * 2 uniform steps: past the 2^22 bound without a view, a few pieces with one.
  Point q[3] = {{0, 0}, {1e13f, 0}, {0, 1}};
  std::vector<Segment> s;
  EXPECT_THROW(flatten(curve_path(q, 3), Affine{}, 0.1f, s), std::length_error);
  Bounds view{-1, -1, 1001, 1001};
  s.clear();
  flatten(curve_path(q, 3), Affine{}, 0.1f, s, {nullptr, &view});
  EXPECT_LT(s.size(), 100000u);
  for (int i = 0; i <= 1000; ++i) {  // the stretch near the start that crosses the view
    double t = i * 1e-13, x, y, d = 1e30;
    eval(q, 3, t, x, y);
    if (x > 1000) break;
    for (const Segment& g : s) d = std::min(d, dist_to_segment(x, y, g));
    ASSERT_LE(d, 0.1 * 1.0001 + 1e-3) << "t " << t;
  }
}

TEST(Flatten, NonFiniteCurvesAreRefused) {
  float nan = std::numeric_limits<float>::quiet_NaN();
  Point bad[4] = {{0, 0}, {nan, 0}, {1, 1}, {2, 2}};
  EXPECT_TRUE(std::isnan(curve_steps(bad, 4, 0.1f)));
  Point line[3] = {{0, 0}, {1, 1}, {2, 2}};
  EXPECT_EQ(curve_steps(line, 3, 0.1f), 1);
  Point q[3] = {{0, 0}, {1e10f, 0}, {0, 1e10f}};
  std::vector<Segment> s;
  EXPECT_THROW(flatten(curve_path(q, 3), Affine{1e30f, 0, 0, 1e30f, 0, 0}, 0.1f, s), std::range_error);
}
