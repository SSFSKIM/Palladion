#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "geometry.h"
#include "palladion/curve/stroke.h"

using namespace palladion::curve;
using curve_test::nonzero_fill;

namespace {

constexpr double kPi = 3.14159265358979323846;

double area(const Path& p, double y0, double y1) {
  // Rows of 1/2048: the horizontal edges of these shapes fall on row boundaries.
  curve_test::Fill f = nonzero_fill(p, y0, y1, int((y1 - y0) * 2048));
  EXPECT_TRUE(f.min_winding >= 0 || f.max_winding <= 0);  // every part winds the same way
  return f.area;
}

Path line(std::initializer_list<Point> pts, bool closed = false) {
  Path p;
  bool first = true;
  for (Point q : pts) {
    if (first) p.move_to(q);
    else p.line_to(q);
    first = false;
  }
  if (closed) p.close();
  return p;
}

StrokeStyle style(float w, Cap c, Join j, float limit = 4) { return {w, c, j, limit}; }

Path circle(float cx, float cy, float r) {  // four cubics
  const float k = 0.5522847498f * r;
  Path p;
  p.move_to({cx + r, cy})
      .cubic_to({cx + r, cy + k}, {cx + k, cy + r}, {cx, cy + r})
      .cubic_to({cx - k, cy + r}, {cx - r, cy + k}, {cx - r, cy})
      .cubic_to({cx - r, cy - k}, {cx - k, cy - r}, {cx, cy - r})
      .cubic_to({cx + k, cy - r}, {cx + r, cy - k}, {cx + r, cy})
      .close();
  return p;
}

}  // namespace

TEST(Stroke, CapsOfAStraightSegment) {
  Path p = line({{0, 0}, {10, 0}});
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Miter), 1e-3f), -3, 3), 20, 1e-3);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Square, Join::Miter), 1e-3f), -3, 3), 24, 1e-3);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Round, Join::Miter), 1e-3f), -3, 3), 20 + kPi, 2e-3);
}

TEST(Stroke, JoinsOfARightAngle) {
  Path p = line({{0, 0}, {10, 0}, {10, 10}});
  // Two 10 x 2 rectangles overlapping in 1 x 1, plus the outer corner.
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Miter), 1e-3f), -3, 13), 40, 1e-3);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Bevel), 1e-3f), -3, 13), 39.5, 1e-3);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Round), 1e-3f), -3, 13), 39 + kPi / 4, 2e-3);
  // The miter of a right angle is sqrt(2) widths long: a limit below that bevels it.
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Miter, 1.4f), 1e-3f), -3, 13), 39.5, 1e-3);
}

TEST(Stroke, ClosedSquare) {
  Path p = line({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, true);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Miter), 1e-3f), -3, 13), 144 - 64, 1e-3);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Bevel), 1e-3f), -3, 13), 80 - 2, 1e-3);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Butt, Join::Round), 1e-3f), -3, 13), 80 - 4 * (1 - kPi / 4), 3e-3);
  // Caps do not apply to a closed subpath.
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Square, Join::Miter), 1e-3f), -3, 13), 80, 1e-3);
}

TEST(Stroke, WiderThanTheShapeStillFillsTheUnion) {
  // A stroke wider than the square's interior: the inner offsets cross, the fill is a solid square.
  Path p = line({{0, 0}, {4, 0}, {4, 4}, {0, 4}}, true);
  EXPECT_NEAR(area(stroke(p, style(6, Cap::Butt, Join::Miter), 1e-3f), -4, 8), 100, 1e-3);
}

TEST(Stroke, CircleRingWithinTolerance) {
  const float tol = 0.01f;
  Path s = stroke(circle(0, 0, 10), style(2, Cap::Butt, Join::Miter), tol);
  EXPECT_NEAR(area(s, -12, 12), kPi * (121 - 81), 2 * kPi * 20 * tol);
  // Every outline vertex lies within the tolerance of radius 9 or 11: no miter spikes where the
  // cubics meet, since their tangents agree there.
  for (Point q : s.points()) {
    double d = std::hypot(double(q.x), double(q.y));
    EXPECT_TRUE(std::fabs(d - 9) <= tol || std::fabs(d - 11) <= tol) << d;
  }
}

TEST(Stroke, DotsAndLoneMoves) {
  Path dot;
  dot.move_to({5, 5}).line_to({5, 5});
  EXPECT_NEAR(area(stroke(dot, style(2, Cap::Round, Join::Miter), 1e-3f), 3, 7), kPi, 3e-3);
  EXPECT_NEAR(area(stroke(dot, style(2, Cap::Square, Join::Miter), 1e-3f), 3, 7), 4, 1e-3);
  EXPECT_TRUE(stroke(dot, style(2, Cap::Butt, Join::Miter), 1e-3f).empty());
  Path lone;
  lone.move_to({1, 1});
  EXPECT_TRUE(stroke(lone, style(2, Cap::Round, Join::Round), 1e-3f).empty());
  EXPECT_TRUE(stroke(line({{0, 0}, {3, 0}}), style(0, Cap::Round, Join::Round), 1e-3f).empty());
}

TEST(Stroke, RejectsBadStyle) {
  Path p = line({{0, 0}, {1, 0}});
  EXPECT_THROW(stroke(p, style(-1, Cap::Butt, Join::Miter), 0.1f), std::invalid_argument);
  EXPECT_THROW(stroke(p, style(NAN, Cap::Butt, Join::Miter), 0.1f), std::invalid_argument);
  EXPECT_THROW(stroke(p, style(1, Cap::Butt, Join::Miter), 0), std::invalid_argument);
}

TEST(Stroke, RandomPolylinesNeverWindNegatively) {
  // Self-crossing, back-tracking and nearly degenerate polylines in every style.
  uint64_t s = 99;
  auto rnd = [&s] {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    return float((s >> 33) % 2001) / 100.f;  // 0 .. 20 in steps of 0.01
  };
  for (int iter = 0; iter < 120; ++iter) {
    Path p;
    p.move_to({rnd(), rnd()});
    int n = 2 + iter % 7;
    for (int k = 0; k < n; ++k) {
      if (k % 3 == 2) p.quad_to({rnd(), rnd()}, {rnd(), rnd()});
      else p.line_to({rnd(), rnd()});
    }
    if (iter % 2) p.close();
    StrokeStyle st = style(0.2f + rnd() / 4, Cap(iter % 3), Join((iter / 3) % 3));
    curve_test::Fill f = nonzero_fill(stroke(p, st, 0.01f), -6, 26, 4000);
    ASSERT_TRUE(f.min_winding >= 0 || f.max_winding <= 0) << "iteration " << iter;
    ASSERT_GT(f.area, 0) << "iteration " << iter;
  }
}
