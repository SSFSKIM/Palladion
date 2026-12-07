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
};

// The true stroke of a curve with butt caps, r wide each side: the union of the normal segments
// [B(t) - r N(t), B(t) + r N(t)], sampled where the normal turns by at most 0.002 and the curve
// moves by at most 0.005 between samples (bisecting in t), so that a point between two sampled
// segments lies within kSlack of one: the measured distance overstates the true one by at most
// that, near cusps included, where the normal sweeps half a turn in a tiny stretch of t.
constexpr double kSlack = 0.006;
struct TrueStroke {
  double r;
  std::vector<double> x, y, tx, ty;
  TrueStroke(const Curve& c, double radius) : r(radius) {
    add(c, 0);
    for (int i = 0; i < 256; ++i) refine(c, i / 256.0, (i + 1) / 256.0, 0);
  }
  double outside_by(double px, double py) const {  // distance from the true stroke
    double best = 1e30;
    for (size_t i = 0; i < x.size(); ++i) {
      double u = std::clamp((px - x[i]) * -ty[i] + (py - y[i]) * tx[i], -r, r);  // along N = (-ty, tx)
      double dx = x[i] - ty[i] * u - px, dy = y[i] + tx[i] * u - py;
      best = std::min(best, dx * dx + dy * dy);
    }
    return std::sqrt(best);
  }

 private:
  void add(const Curve& c, double t) {
    double a, b, u, v;
    c.at(t, a, b, u, v);
    x.push_back(a), y.push_back(b), tx.push_back(u), ty.push_back(v);
  }
  void refine(const Curve& c, double t0, double t1, int depth) {  // samples (t0, t1]
    double a, b, u, v;
    c.at(t1, a, b, u, v);
    size_t k = x.size() - 1;
    bool fine = std::hypot(a - x[k], b - y[k]) <= 0.005 && u * tx[k] + v * ty[k] >= std::cos(0.002);
    if (fine || depth >= 40) return add(c, t1);
    refine(c, t0, 0.5 * (t0 + t1), depth + 1);
    refine(c, 0.5 * (t0 + t1), t1, depth + 1);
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
    const TrueStroke truth(c, r);
    for (int i = 1; i < 200; ++i) {  // the ends lie on the caps, checked below
      double t = i / 200.0, x, y, tx, ty;
      c.at(t, x, y, tx, ty);
      double nx = -ty, ny = tx;
      for (double side : {-1.0, 1.0}) {
        double ix = x + side * (r - e) * nx, iy = y + side * (r - e) * ny;
        EXPECT_NE(curve_test::winding_at(s, ix, iy), 0) << "inside, t " << t << " side " << side;
        double ox = x + side * (r + e) * nx, oy = y + side * (r + e) * ny;
        if (truth.outside_by(ox, oy) > tol + kSlack)  // not within the tolerance of another part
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
        if (truth.outside_by(ox, oy) > tol + kSlack) EXPECT_EQ(curve_test::winding_at(s, ox, oy), 0) << "beyond the cap at " << t;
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

TEST(Stroke, TightTurnsNearAnEndStayWithinTheTrueStroke) {
  // Where a curve turns tighter than the stroke's radius close to a butt cap, the normals of
  // its first stretch sweep behind the cap line; the true stroke there is only what they sweep.
  // The outline's edges stay within tol of the true stroke, every point farther than tol from it
  // is outside, and every point on a normal within r - tol of the curve is inside unless it lies
  // within tol of the true stroke's edge (near the cusp of the inner offset the true stroke is
  // thinner than that around its normals).
  const float tol = 0.05f;
  const double e = tol * 1.01;
  std::vector<std::pair<Curve, double>> cases = {
      {Curve{{{8, 5}, {8, 6.5f}, {18, 5}}}, 2},  // the review's probe
      {Curve{{{0, 0}, {0.2f, 1}, {6, 0.5f}}}, 3},
      {Curve{{{0, 0}, {0, 2}, {1, 2}, {5, -3}}}, 2.5},
      {Curve{{{0, 0}, {4, 0}, {4, 0.6f}, {0, 0.8f}}}, 1.5},  // a hairpin
  };
  uint64_t seed = 5;
  auto rnd = [&seed](double lo, double hi) {
    seed = seed * 6364136223846793005ull + 1442695040888963407ull;
    return lo + (hi - lo) * double(seed >> 11) * 0x1.0p-53;
  };
  for (int k = 0; k < 6; ++k) {  // random curves whose first control leg is short
    Point a{float(rnd(0, 2)), float(rnd(0, 2))};
    Point b{a.x + float(rnd(-0.6, 0.6)), a.y + float(rnd(-0.6, 0.6))};
    Point c{float(rnd(-6, 6)), float(rnd(-6, 6))};
    if (k % 2) cases.push_back({Curve{{a, b, c}}, rnd(0.5, 3)});
    else cases.push_back({Curve{{a, b, c, {float(rnd(-6, 6)), float(rnd(-6, 6))}}}, rnd(0.5, 3)});
  }
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const Curve& c = cases[ci].first;
    const double r = cases[ci].second;
    Path p;
    p.move_to(c.q[0]);
    if (c.q.size() == 3) p.quad_to(c.q[1], c.q[2]);
    else p.cubic_to(c.q[1], c.q[2], c.q[3]);
    Path s = stroke(p, style(float(2 * r), Cap::Butt, Join::Miter), tol);
    const TrueStroke truth(c, r);
    const auto& pts = s.points();
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    for (size_t i = 0; i < pts.size(); ++i) {  // along every edge of the outline
      Point a = pts[i], b = pts[(i + 1) % pts.size()];
      x0 = std::min<double>(x0, a.x), x1 = std::max<double>(x1, a.x), y0 = std::min<double>(y0, a.y),
      y1 = std::max<double>(y1, a.y);
      for (int k = 0; k < 8; ++k) {
        double t = k / 8.0, x = a.x + t * (b.x - a.x), y = a.y + t * (b.y - a.y);
        ASSERT_LE(truth.outside_by(x, y), tol + kSlack) << "case " << ci << " outline point " << x << "," << y;
      }
    }
    for (double y = y0 - 0.5; y <= y1 + 0.5; y += 0.1237)
      for (double x = x0 - 0.5; x <= x1 + 0.5; x += 0.1237)
        if (truth.outside_by(x, y) > tol + kSlack)
          ASSERT_EQ(curve_test::winding_at(s, x, y), 0) << "case " << ci << " point " << x << "," << y;
    for (int i = 0; i < 400; ++i) {
      double t = (i + 0.371) / 400.0, x, y, tx, ty;  // off the flattener's samples, whose normals are edges
      c.at(t, x, y, tx, ty);
      for (double side : {-1.0, 1.0}) {
        double px = x - side * ty * (r - e), py = y + side * tx * (r - e);
        bool deep = true;
        for (int d = 0; d < 8 && deep; ++d)
          deep = truth.outside_by(px + e * std::cos(d * kPi / 4), py + e * std::sin(d * kPi / 4)) < 1e-3;
        if (deep)
          ASSERT_NE(curve_test::winding_at(s, px, py), 0) << "case " << ci << " t " << t << " side " << side;
      }
    }
  }
}
