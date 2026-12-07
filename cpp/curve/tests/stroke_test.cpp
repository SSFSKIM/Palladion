#include <gtest/gtest.h>

#include <algorithm>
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

TEST(Stroke, ADotInsideAnotherSubpathsStrokeAddsToIt) {
  // A dot winds as the rest of the outline does, so where it overlaps a stroke it cannot cancel it.
  Path p = line({{0, 0}, {10, 0}});
  p.move_to({5, 0}).line_to({5, 0});
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Round, Join::Miter), 1e-3f), -3, 3), 20 + kPi, 2e-3);
  EXPECT_NEAR(area(stroke(p, style(2, Cap::Square, Join::Miter), 1e-3f), -3, 3), 24, 1e-3);
}

namespace {

struct Curve {  // a quadratic or cubic in double precision
  std::vector<Point> q;
  void at(double t, double& x, double& y, double& tx, double& ty) const {
    double mt = 1 - t;
    if (q.size() == 3) {
      x = mt * mt * q[0].x + 2 * mt * t * q[1].x + t * t * q[2].x;
      y = mt * mt * q[0].y + 2 * mt * t * q[1].y + t * t * q[2].y;
      tx = 2 * (mt * (q[1].x - q[0].x) + t * (q[2].x - q[1].x));
      ty = 2 * (mt * (q[1].y - q[0].y) + t * (q[2].y - q[1].y));
    } else {
      x = mt * mt * mt * q[0].x + 3 * mt * mt * t * q[1].x + 3 * mt * t * t * q[2].x + t * t * t * q[3].x;
      y = mt * mt * mt * q[0].y + 3 * mt * mt * t * q[1].y + 3 * mt * t * t * q[2].y + t * t * t * q[3].y;
      tx = 3 * (mt * mt * (q[1].x - q[0].x) + 2 * mt * t * (q[2].x - q[1].x) + t * t * (q[3].x - q[2].x));
      ty = 3 * (mt * mt * (q[1].y - q[0].y) + 2 * mt * t * (q[2].y - q[1].y) + t * t * (q[3].y - q[2].y));
    }
    double l = std::hypot(tx, ty);
    tx /= l;
    ty /= l;
  }
  // Distance to the true stroke with butt caps, r wide each side: the union of the normal
  // segments [B(t) - r N(t), B(t) + r N(t)], densely sampled.
  double outside_by(double x, double y, double r) const {
    double best = 1e30, cx, cy, tx, ty;
    for (int i = 0; i <= 20000; ++i) {
      at(i / 20000.0, cx, cy, tx, ty);
      double u = std::clamp((x - cx) * -ty + (y - cy) * tx, -r, r);  // along the normal (-ty, tx)
      best = std::min(best, std::hypot(cx - ty * u - x, cy + tx * u - y));
    }
    return best;
  }
};

}  // namespace

TEST(Stroke, AWideCurvedStrokeFollowsTheTrueStroke) {
  // The outline lies within the tolerance of the true stroke: along every normal, inside at
  // r - tol and outside at r + tol; the butt caps lie across the true end tangents. A point
  // must be outside the outline only when it lies farther than tol from the true stroke.
  const float tol = 0.05f;
  const double r = 3, e = tol * 1.01;
  for (const Curve& c : {Curve{{{0, 0}, {10, 20}, {20, 0}}}, Curve{{{0, 0}, {4, 18}, {16, -12}, {24, 6}}}}) {
    Path p;
    p.move_to(c.q[0]);
    if (c.q.size() == 3) p.quad_to(c.q[1], c.q[2]);
    else p.cubic_to(c.q[1], c.q[2], c.q[3]);
    Path s = stroke(p, style(float(2 * r), Cap::Butt, Join::Miter), tol);
    for (int i = 1; i < 200; ++i) {  // the ends lie on the caps, checked below
      double t = i / 200.0, x, y, tx, ty;
      c.at(t, x, y, tx, ty);
      double nx = -ty, ny = tx;
      for (double side : {-1.0, 1.0}) {
        double ix = x + side * (r - e) * nx, iy = y + side * (r - e) * ny;
        EXPECT_NE(curve_test::winding_at(s, ix, iy), 0) << "inside, t " << t << " side " << side;
        double ox = x + side * (r + e) * nx, oy = y + side * (r + e) * ny;
        if (c.outside_by(ox, oy, r) > tol)  // not within the tolerance of another part
          EXPECT_EQ(curve_test::winding_at(s, ox, oy), 0) << "outside, t " << t << " side " << side;
      }
    }
    for (double t : {0.0, 1.0}) {  // just beyond and just within each butt cap, across its width
      double x, y, tx, ty;
      c.at(t, x, y, tx, ty);
      double out = t == 0 ? -1 : 1;
      for (int k = -10; k <= 10; ++k) {
        double u = k / 10.0 * (r - e);
        double bx = x - ty * u, by = y + tx * u;
        double ox = bx + out * e * tx, oy = by + out * e * ty;
        if (c.outside_by(ox, oy, r) > tol) EXPECT_EQ(curve_test::winding_at(s, ox, oy), 0) << "beyond the cap at " << t;
        EXPECT_NE(curve_test::winding_at(s, bx - out * e * tx, by - out * e * ty), 0) << "within the cap at " << t;
      }
    }
  }
}

TEST(Stroke, AMiterBetweenACurveAndALineUsesTheTrueTangent) {
  Path p;
  p.move_to({0, 0}).quad_to({10, 20}, {20, 0}).line_to({30, 0});
  const double r = 1, tol = 0.01;
  Path s = stroke(p, style(float(2 * r), Cap::Butt, Join::Miter, 10), float(tol));
  // Arriving along (10, -20), leaving along (1, 0): a left turn (y up), so the miter is on the
  // right, at p - (n_in + n_out) r / (1 + k) with n the left normals.
  double ix = 10 / std::sqrt(500.0), iy = -20 / std::sqrt(500.0), k = ix;
  double mx = 20 - (-iy + 0) * r / (1 + k), my = 0 - (ix + 1) * r / (1 + k);
  double dx = mx - 20, dy = my, l = std::hypot(dx, dy);
  EXPECT_NE(curve_test::winding_at(s, 20 + dx * (1 - tol / l), dy * (1 - tol / l)), 0);
  EXPECT_EQ(curve_test::winding_at(s, 20 + dx * (1 + tol / l), dy * (1 + tol / l)), 0);
}
