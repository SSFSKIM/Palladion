#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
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
// that, near cusps included, where the normal sweeps half a turn in a tiny stretch of t. At a cusp the
// direction turns round in place, and all its normals there sweep is the stroke's: the disc.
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
    if (fine) return add(c, t1);
    if (depth >= 40) {  // a cusp
      const double tx0 = tx[k], ty0 = ty[k], x0 = x[k], y0 = y[k], from = std::atan2(ty0, tx0);
      for (int i = 1; i < 3200; ++i)
        x.push_back(x0), y.push_back(y0), tx.push_back(std::cos(from + i * kPi / 3200)), ty.push_back(std::sin(from + i * kPi / 3200));
      return add(c, t1);
    }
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

namespace {

// An outline of lines and quadratics as lines, sixteen for a quadratic.
Path unbent(const Path& p) {
  Path out;
  const Point* q = p.points().data();
  Point at{};
  for (Verb v : p.verbs()) {
    if (v == Verb::Close) out.close();
    else if (v == Verb::Move) out.move_to(at = *q++);
    else if (v == Verb::Line) out.line_to(at = *q++);
    else {
      EXPECT_EQ(v, Verb::Quad);
      for (int k = 1; k <= 16; ++k) {
        const double t = k / 16.0, u = 1 - t, a = u * u, b = 2 * u * t, c = t * t;
        out.line_to({float(a * at.x + b * q[0].x + c * q[1].x), float(a * at.y + b * q[0].y + c * q[1].y)});
      }
      at = q[1], q += 2;
    }
  }
  return out;
}

// The butt-capped stroke of curve c, r wide each side, at tolerance tol, against the true one:
// every vertex is finite; the outline's edges stay within tol of the true stroke; every point
// farther than tol from it is outside; and every point on a normal within r - tol of the curve
// is inside unless it lies within tol of the true stroke's edge (near the cusp of an inner
// offset the true stroke is thinner than that around its normals).
void expect_true_stroke(const Curve& c, double r, float tol, const std::string& what, bool curves);
void expect_true_stroke(const Curve& c, double r, float tol, const std::string& what) {
  for (bool curves : {false, true}) expect_true_stroke(c, r, tol, what + (curves ? ", with curves" : ""), curves);
}
void expect_true_stroke(const Curve& c, double r, float tol, const std::string& what, bool curves) {
  const double e = tol * 1.01;
  Path p;
  p.move_to(c.q[0]);
  if (c.q.size() == 3) p.quad_to(c.q[1], c.q[2]);
  else p.cubic_to(c.q[1], c.q[2], c.q[3]);
  const uint32_t open = 0;
  Path s = curves ? unbent(stroke_outline(p, {&open, 1}, 0, style(float(2 * r), Cap::Butt, Join::Miter), tol))
                  : stroke(p, style(float(2 * r), Cap::Butt, Join::Miter), tol);
  const TrueStroke truth(c, r);
  const auto& pts = s.points();
  ASSERT_FALSE(pts.empty()) << what;
  double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
  for (Point a : pts) ASSERT_TRUE(std::isfinite(a.x) && std::isfinite(a.y)) << what;
  for (size_t i = 0; i < pts.size(); ++i) {  // along every edge of the outline
    Point a = pts[i], b = pts[(i + 1) % pts.size()];
    x0 = std::min<double>(x0, a.x), x1 = std::max<double>(x1, a.x), y0 = std::min<double>(y0, a.y),
    y1 = std::max<double>(y1, a.y);
    for (int k = 0; k < 8; ++k) {
      double t = k / 8.0, x = a.x + t * (b.x - a.x), y = a.y + t * (b.y - a.y);
      ASSERT_LE(truth.outside_by(x, y), tol + kSlack) << what << ": outline point " << x << "," << y;
    }
  }
  for (double y = y0 - 0.5; y <= y1 + 0.5; y += 0.1237)
    for (double x = x0 - 0.5; x <= x1 + 0.5; x += 0.1237)
      if (truth.outside_by(x, y) > tol + kSlack)
        ASSERT_EQ(curve_test::winding_at(s, x, y), 0) << what << ": point " << x << "," << y;
  for (int i = 0; i < 400; ++i) {
    double t = (i + 0.371) / 400.0, x, y, tx, ty;  // off the flattener's samples, whose normals are edges
    c.at(t, x, y, tx, ty);
    for (double side : {-1.0, 1.0}) {
      double px = x - side * ty * (r - e), py = y + side * tx * (r - e);
      bool deep = true;
      for (int d = 0; d < 8 && deep; ++d)
        deep = truth.outside_by(px + e * std::cos(d * kPi / 4), py + e * std::sin(d * kPi / 4)) < 1e-3;
      if (deep) ASSERT_NE(curve_test::winding_at(s, px, py), 0) << what << ": t " << t << " side " << side;
    }
  }
}

struct Lcg {  // the same draws on every host
  uint64_t s;
  double operator()(double lo, double hi) {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    return lo + (hi - lo) * double(s >> 11) * 0x1.0p-53;
  }
};

}  // namespace

TEST(Stroke, TightTurnsNearAnEndStayWithinTheTrueStroke) {
  // Where a curve turns tighter than the stroke's radius close to a butt cap, the normals of
  // its first stretch sweep behind the cap line; the true stroke there is only what they sweep.
  const float tol = 0.05f;
  std::vector<std::pair<Curve, double>> cases = {
      {Curve{{{8, 5}, {8, 6.5f}, {18, 5}}}, 2},  // round 2's probe
      {Curve{{{0, 0}, {0.2f, 1}, {6, 0.5f}}}, 3},
      {Curve{{{0, 0}, {0, 2}, {1, 2}, {5, -3}}}, 2.5},
      {Curve{{{0, 0}, {4, 0}, {4, 0.6f}, {0, 0.8f}}}, 1.5},  // a hairpin
  };
  Lcg rnd{5};
  for (int k = 0; k < 6; ++k) {  // random curves whose first control leg is short
    Point a{float(rnd(0, 2)), float(rnd(0, 2))};
    Point b{a.x + float(rnd(-0.6, 0.6)), a.y + float(rnd(-0.6, 0.6))};
    Point c{float(rnd(-6, 6)), float(rnd(-6, 6))};
    if (k % 2) cases.push_back({Curve{{a, b, c}}, rnd(0.5, 3)});
    else cases.push_back({Curve{{a, b, c, {float(rnd(-6, 6)), float(rnd(-6, 6))}}}, rnd(0.5, 3)});
  }
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    expect_true_stroke(cases[ci].first, cases[ci].second, tol, "case " + std::to_string(ci));
    if (HasFatalFailure()) return;
  }
}

TEST(Stroke, CuspsAwayFromBisectionPointsStayFiniteAndTrue) {
  // A curve that stops and turns back where no subdivision lands: the pieces split down around
  // it round their control points together, but every tangent comes from the whole curve, and
  // the disc around the cusp is the stroke's, as it is that of every curve near this one.
  const float tol = 0.05f;
  expect_true_stroke(Curve{{{8, 5}, {10, 5}, {9, 5}}}, 2, tol, "the review's probe, cusp at t = 2/3");
  expect_true_stroke(Curve{{{8, 5}, {11, 8}, {9, 6}}}, 2, tol, "a slanted straight quadratic");
  expect_true_stroke(Curve{{{0, 0}, {6, 0}, {-2, 0}, {3, 0}}}, 1.5, tol, "a straight cubic with two cusps");
  // Cubics with an exact interior cusp, (a s^2, b s^3) for s = k t - j in integer control points,
  // one of them turned 45 degrees and scaled by a power of two: each side ends on its one-sided tangent.
  const std::pair<Curve, const char*> cubics[] = {
      {Curve{{{1, -1}, {-1, 2}, {0, -4}, {4, 8}}}, "cusp at t = 1/3"},
      {Curve{{{5, 1}, {-5, 1}, {3.75f, -5.25f}, {0, 13.5f}}}, "cusp at t = 2/5, turned"},
  };
  for (const auto& [c, what] : cubics) {
    expect_true_stroke(c, 1.2, tol, what);
    if (HasFatalFailure()) return;
  }
}

TEST(Stroke, TheDiscAroundACuspIsTheStrokes) {
  // Out to (2, 0) and back; the turn is inside the curve, so its join is no matter and its caps are elsewhere.
  Path line, cusp;
  line.move_to({0, 0}), line.quad_to({4, 0}, {0, 0});
  cusp.move_to({1, -1}), cusp.cubic_to({-1, 2}, {0, -4}, {4, 8});  // (s^2, s^3) for s = 3 t - 1
  for (auto [join, limit] : {std::pair{Join::Miter, 4.f}, {Join::Bevel, 4.f}, {Join::Round, 4.f}}) {
    StrokeStyle s = style(2, Cap::Butt, join);
    s.miter_limit = limit;
    for (double a = 0.05; a < 2 * kPi; a += 0.3) {
      const double x = 0.97 * std::cos(a), y = 0.97 * std::sin(a);
      EXPECT_NE(curve_test::winding_at(stroke(line, s, 0.01f), 2 + x, y), 0) << a;
      EXPECT_EQ(curve_test::winding_at(stroke(line, s, 0.01f), 2 + std::sqrt(std::max(0.0, 1.05 - y * y)), y), 0) << a;
      EXPECT_NE(curve_test::winding_at(stroke(cusp, s, 0.01f), x, y), 0) << a;
    }
  }
}

TEST(Stroke, AClosedSubpathTooSmallToSeeHasNoLength) {
  const float step = 1.0f / 256;
  const uint32_t closed = 1;
  auto tiny = [](float size) {  // a square, and a curve out and back: neither is a point
    Path p;
    p.move_to({5, 5}).line_to({5 + size, 5}).cubic_to({5 + size, 5 + size}, {5, 5 + size}, {5 + size, 5}).line_to({5, 5 + size}).close();
    return p;
  };
  auto drawn = [&](float size, Cap cap) {
    return stroke_outline(tiny(size), {&closed, 1}, step, style(8, cap, Join::Miter), 0.01f, false);
  };
  EXPECT_TRUE(drawn(step / 2, Cap::Butt).empty());
  EXPECT_TRUE(drawn(step / 2, Cap::Square).empty());
  EXPECT_EQ(curve_test::winding_at(drawn(step / 2, Cap::Round), 5 + 3.9, 5) != 0, true);
  EXPECT_FALSE(drawn(step * 4, Cap::Butt).empty());
}

TEST(Stroke, ACubicCuspIsTheSameWhereverItIs) {
  // The review's semicubical parabola (4 s^2, s^3), s = 3 t - 2: its true stroke at width 4 with
  // butt caps reaches left as far as the disc around its cusp, wherever the curve is placed; an
  // exact cusp found from the curve itself, not from where subdivision rounding lands, keeps it so.
  const float tol = 0.05f;
  for (Point d : {Point{0, 0}, Point{4, 4}, Point{-37.25f, 12.5f}, Point{1000, -700}}) {
    Curve c{{{16 + d.x, -8 + d.y}, {0 + d.x, 4 + d.y}, {-4 + d.x, -2 + d.y}, {4 + d.x, 1 + d.y}}};
    std::string what = "translated by " + std::to_string(d.x) + "," + std::to_string(d.y);
    Path p;
    p.move_to(c.q[0]).cubic_to(c.q[1], c.q[2], c.q[3]);
    Path s = stroke(p, style(4, Cap::Butt, Join::Miter), tol);
    double left = 1e30;
    for (Point a : s.points()) left = std::min<double>(left, a.x);
    EXPECT_NEAR(left - d.x, -2, tol) << what;
    for (int i = 0; i < 5; ++i)  // the pixel around (-1, 0.12), in the disc
      for (int k = 0; k < 5; ++k)
        EXPECT_NE(curve_test::winding_at(s, d.x - 1.4 + 0.2 * i, d.y + 0.12 - 0.4 + 0.2 * k), 0) << what;
    expect_true_stroke(c, 2, tol, what);
    if (HasFatalFailure()) return;
  }
}

TEST(Stroke, ANearCuspIsSweptWhereverItIs) {
  // The review's quadratic (0,0), (2,0), (1, 2^-17): its legs are not collinear, so it never
  // stops; it turns through every direction between in a tiny stretch at (4/3, ~0), and its true
  // stroke there is a half disc reaching x = 4/3 + 2. The decision depends on the derivative
  // alone, so every translate keeps the half disc (translations that keep the points exact in
  // float). A cubic near-cusp likewise: the semicubical parabola with one control point nudged.
  const float tol = 0.05f;
  const float e = 0x1p-17f;
  for (Point d : {Point{0, 0}, Point{6, 0}, Point{1000, 0}, Point{-37.25f, 3}}) {
    Curve c{{{d.x, d.y}, {2 + d.x, d.y}, {1 + d.x, e + d.y}}};
    std::string what = "quadratic translated by " + std::to_string(d.x) + "," + std::to_string(d.y);
    Path p;
    p.move_to(c.q[0]).quad_to(c.q[1], c.q[2]);
    Path s = stroke(p, style(4, Cap::Butt, Join::Miter), tol);
    double right = -1e30;
    for (Point a : s.points()) right = std::max<double>(right, a.x);
    EXPECT_NEAR(right - d.x, 4.0 / 3 + 2, tol) << what;
    EXPECT_NE(curve_test::winding_at(s, d.x + 4.0 / 3 + 1.9, d.y + 0.013), 0) << what;  // in the half disc
    expect_true_stroke(c, 2, tol, what);
    if (HasFatalFailure()) return;
  }
  double left0 = 0;
  for (Point d : {Point{0, 0}, Point{4, 4}, Point{1000, -700}}) {
    // (4 s^2, s^3), s = 3 t - 2, with the second control point moved by 1/64 in y.
    Curve c{{{16 + d.x, -8 + d.y}, {0 + d.x, 4 + 1.f / 64 + d.y}, {-4 + d.x, -2 + d.y}, {4 + d.x, 1 + d.y}}};
    std::string what = "cubic translated by " + std::to_string(d.x) + "," + std::to_string(d.y);
    Path p;
    p.move_to(c.q[0]).cubic_to(c.q[1], c.q[2], c.q[3]);
    Path s = stroke(p, style(4, Cap::Butt, Join::Miter), tol);
    double left = 1e30;
    for (Point a : s.points()) left = std::min<double>(left, a.x);
    if (d.x == 0) {
      left0 = left;
    } else {
      EXPECT_NEAR(left - d.x, left0, 1e-3) << what;  // the same outline wherever it is
    }
    expect_true_stroke(c, 2, tol, what);
    if (HasFatalFailure()) return;
  }
}

TEST(Stroke, DegenerateCurvesGiveFiniteOutlines) {
  // Coincident control points, straight curves that turn back, and cusps at random t, in every
  // style: every vertex finite, and the outline never winds both ways.
  Lcg rnd{11};
  for (int iter = 0; iter < 300; ++iter) {
    int n = iter % 2 ? 4 : 3;
    Point q[4];
    for (int k = 0; k < n; ++k) q[k] = {float(rnd(0, 8)), float(rnd(0, 8))};
    switch (iter % 5) {
      case 0: q[1] = q[0]; break;               // a control point on an end
      case 1: q[n - 2] = q[n - 1]; break;
      case 2:                                    // on one line, in any order
        for (int k = 1; k < n; ++k) {
          float u = float(rnd(-1, 2));
          q[k] = {q[0].x + u * 4, q[0].y + u * 2};
        }
        break;
      case 3: {  // a cusp at random t (a cubic), or a turn back at random t (a quadratic)
        double t = rnd(0.05, 0.95);
        if (n == 4) {
          double k = 2 * t * (1 - t);
          float h1x = float(-((q[1].x - q[0].x) * (1 - t) * (1 - t) + (q[3].x - q[2].x) * t * t) / k);
          float h1y = float(-((q[1].y - q[0].y) * (1 - t) * (1 - t) + (q[3].y - q[2].y) * t * t) / k);
          Point h2{q[3].x - q[2].x, q[3].y - q[2].y};
          q[2] = {q[1].x + h1x, q[1].y + h1y};
          q[3] = {q[2].x + h2.x, q[2].y + h2.y};
        } else {
          q[2] = {float(q[1].x + (q[1].x - q[0].x) * (t - 1) / t), float(q[1].y + (q[1].y - q[0].y) * (t - 1) / t)};
        }
        break;
      }
      default: q[n - 1] = q[0]; break;  // a loop back to its start
    }
    Path p;
    p.move_to(q[0]);
    if (n == 3) p.quad_to(q[1], q[2]);
    else p.cubic_to(q[1], q[2], q[3]);
    if (iter % 7 == 0) p.line_to({q[0].x + 1, q[0].y});
    if (iter % 3 == 0) p.close();
    StrokeStyle st = style(float(rnd(0.1, 4)), Cap(iter % 3), Join((iter / 3) % 3));
    Path s = stroke(p, st, 0.05f);
    for (Point a : s.points()) ASSERT_TRUE(std::isfinite(a.x) && std::isfinite(a.y)) << "iteration " << iter;
    curve_test::Fill f = nonzero_fill(s, -6, 16, 1100);
    ASSERT_TRUE(f.min_winding >= 0 || f.max_winding <= 0) << "iteration " << iter;
  }
}

// --- K5.c: a stroked subpath whose ends coincide is joined, as the pinned Manim draws it ---

namespace {

bool same(const Path& a, const Path& b) { return a.verbs() == b.verbs() && a.points() == b.points(); }

size_t contours(const Path& p) { return size_t(std::count(p.verbs().begin(), p.verbs().end(), Verb::Move)); }

}  // namespace

TEST(Stroke, AClosedSubpathOfOneLineIsTheLineWithItsEndsJoined) {
  // Out along the segment and back: Cairo strokes it as one line whose ends are the joins of a
  // half turn, flat at the end point under Miter (no limit lets a half turn's miter through) and
  // Bevel, a half disc under Round, whatever the cap (the pinned Manim's Cairo 1.18.6, rendered).
  // So it is the open segment's stroke with butt caps, or round caps under Round, to the byte:
  // one contour that winds the line once, not two loops that each wind all of it.
  struct Case {
    Point a, b;
  };
  for (const Case& c : {Case{{0, 0}, {10, 0}}, Case{{2.5f, -1.25f}, {2.5f, 7.75f}}, Case{{1.1f, 2.3f}, {9.7f, 6.1f}},
                        Case{{-3.3f, 4.4f}, {-3.1f, -5.9f}}})
    for (Join j : {Join::Miter, Join::Bevel, Join::Round})
      for (Cap cap : {Cap::Butt, Cap::Square, Cap::Round})
        for (float limit : {1.f, 4.f, 1e3f}) {
          const std::string what = std::to_string(c.a.x) + "," + std::to_string(c.a.y) + " join " +
                                   std::to_string(int(j)) + " cap " + std::to_string(int(cap)) + " limit " +
                                   std::to_string(limit);
          const StrokeStyle st = style(1.5f, cap, j, limit);
          const StrokeStyle ends = style(1.5f, j == Join::Round ? Cap::Round : Cap::Butt, j, limit);
          const Path closed = stroke(line({c.a, c.b}, true), st, 1e-3f);
          EXPECT_TRUE(same(closed, stroke(line({c.a, c.b}), ends, 1e-3f))) << what;
          EXPECT_EQ(contours(closed), 1u) << what;
          // In the other direction, and with the start drawn again before the close (Cairo skips a
          // close that adds no length, as the flattener does): the same region.
          const double len = std::hypot(double(c.b.x) - c.a.x, double(c.b.y) - c.a.y);
          const double want = len * 1.5 + (j == Join::Round ? kPi * 0.75 * 0.75 : 0);
          for (const Path& p : {line({c.b, c.a}, true), line({c.a, c.b, c.a}, true)}) {
            curve_test::Fill f = nonzero_fill(stroke(p, st, 1e-3f), -12, 12, 24 * 2048);
            EXPECT_NEAR(f.area, want, 2e-3) << what;
            EXPECT_EQ(f.max_winding, 1) << what;
            EXPECT_EQ(f.min_winding, 0) << what;
          }
        }
}

TEST(Stroke, AStraightCurveClosedIsTheLineWithItsEndsJoinedAndABentOneKeepsItsLoops) {
  // A Manim Line reaches the stroker as a cubic with its handles at thirds: straight, flattened in
  // one step, a centre line of two vertices, so it strokes as the line does, its tangents its
  // control points' (the open cubic's stroke). A curve the flattener takes in several steps, and a
  // closed polyline of three distinct points, keep a closed subpath's two contours.
  Path straight;
  straight.move_to({1, 2}).cubic_to({1 + 9.f / 3, 2 + 3.f / 3}, {1 + 18.f / 3, 2 + 6.f / 3}, {10, 5});
  Path straight_closed = straight;
  straight_closed.close();
  Path bent;
  bent.move_to({0, 0}).quad_to({5, 4}, {10, 0}).close();
  Path loop;
  loop.move_to({0, 0}).cubic_to({12, 8}, {-12, 8}, {0, 0}).close();
  for (Join j : {Join::Miter, Join::Bevel, Join::Round}) {
    const StrokeStyle st = style(1.5f, Cap::Square, j);
    const StrokeStyle ends = style(1.5f, j == Join::Round ? Cap::Round : Cap::Butt, j);
    EXPECT_TRUE(same(stroke(straight_closed, st, 1e-3f), stroke(straight, ends, 1e-3f))) << int(j);
    EXPECT_EQ(contours(stroke(bent, st, 1e-3f)), 2u) << int(j);
    EXPECT_EQ(contours(stroke(loop, st, 1e-3f)), 2u) << int(j);
    EXPECT_EQ(contours(stroke(line({{0, 0}, {10, 0}, {5, 0.5f}}, true), st, 1e-3f)), 2u) << int(j);
  }
  // A curve bent within a coarse tolerance is taken in one step: two vertices, but its end tangents
  // tilt from its closing chord. 34 degrees on a 4-wide stroke moves an end farther than the
  // tolerance, so its corners stay joined, under every join. 11 degrees on a 2-wide one moves it
  // less: a flat end is within the tolerance under Bevel and Round, and under Miter too unless the
  // limit lets a miter through (a spike, as Cairo's spline faces give it).
  Path tilted;
  tilted.move_to({0, 0}).quad_to({1.46f, 1}, {2.92f, 0}).close();
  Path shallow;
  shallow.move_to({0, 0}).quad_to({5, 1}, {10, 0}).close();
  for (Join j : {Join::Miter, Join::Bevel, Join::Round}) {
    EXPECT_EQ(contours(stroke(tilted, style(4, Cap::Butt, j), 1.0f)), 2u) << int(j);
    EXPECT_EQ(contours(stroke(shallow, style(2, Cap::Butt, j), 1.0f)), 1u) << int(j);
  }
  EXPECT_EQ(contours(stroke(shallow, style(2, Cap::Butt, Join::Miter, 100), 1.0f)), 2u);
  // A Manim Line's handles at thirds, rounded to float32 off a diagonal: tilted by rounding alone,
  // still the line.
  Path rounded;
  const float x0 = 1900.37f, y0 = 1070.91f, dx = 3.1f, dy = -2.3f;
  rounded.move_to({x0, y0}).cubic_to({x0 + dx / 3, y0 + dy / 3}, {x0 + 2 * dx / 3, y0 + 2 * dy / 3}, {x0 + dx, y0 + dy}).close();
  EXPECT_EQ(contours(stroke(rounded, style(4, Cap::Butt, Join::Miter, 10), 0.05f)), 1u);
}

namespace {

// The draw's stroke with its path in scene units already (`to_scene` the identity) and device
// units equal to them.
Path drawn(const Path& p, const StrokeStyle& st) { return stroke_draw(p, Affine{}, p, st, 1e-3f); }
// The same path through stroke() alone.
Path plain(const Path& p, const StrokeStyle& st) { return stroke(p, st, 1e-3f); }

}  // namespace

TEST(StrokeDraw, ThePredicateIsManimsPerCoordinateWithTheRelativeTermOnTheSecondPoint) {
  // consider_points_equals_2d(p0, p1): |p0 - p1| <= 1e-6 + 1e-5 |p1| for x, then for y.
  const double tiny = std::nextafter(1e-6, 1.0);
  EXPECT_TRUE(manim_points_equal_2d(0, 0, 0, 0));
  EXPECT_TRUE(manim_points_equal_2d(1e-6, 0, 0, 0));  // the absolute term alone, at 0
  EXPECT_FALSE(manim_points_equal_2d(tiny, 0, 0, 0));
  EXPECT_TRUE(manim_points_equal_2d(0, -1e-6, 0, 0));
  EXPECT_FALSE(manim_points_equal_2d(0, -tiny, 0, 0));
  // Each coordinate on its own: x within and y not, and the reverse.
  EXPECT_FALSE(manim_points_equal_2d(1, 1 + 2e-5, 1, 1));
  EXPECT_FALSE(manim_points_equal_2d(1 + 2e-5, 1, 1, 1));
  EXPECT_TRUE(manim_points_equal_2d(1 + 1e-5, 1 + 1e-5, 1, 1));
  // At large coordinates the relative term carries it: at 1e6 the bound is 10.000001, and the
  // differences below are exact in double.
  EXPECT_TRUE(manim_points_equal_2d(1e6 + 10, 0, 1e6, 0));
  EXPECT_FALSE(manim_points_equal_2d(1e6 + 10.0000015, 0, 1e6, 0));
  EXPECT_TRUE(manim_points_equal_2d(5, -1e6 - 10, 5, -1e6));
  EXPECT_FALSE(manim_points_equal_2d(5, -1e6 - 10.0000015, 5, -1e6));
  // In the other order the bound is the larger point's, 1e-6 + 1e-5 (1e6 + 10.0000015) =
  // 10.000101: the same two points are one that way only.
  EXPECT_TRUE(manim_points_equal_2d(1e6, 0, 1e6 + 10.0000015, 0));
  EXPECT_TRUE(manim_points_equal_2d(5, -1e6, 5, -1e6 - 10.0000015));
  EXPECT_FALSE(manim_points_equal_2d(1e6, 0, 1e6 + 10.0002, 0));
}

TEST(StrokeDraw, StrokerClosuresListsEachDrawingSubpathWithTheDecisionStrokeDrawMakes) {
  // The records a writer that cuts a path reads (stroker_closures): one per subpath that draws
  // something, its ends' indices, the verb a Close follows, and the test on the ends placed in
  // scene units, first against last.
  Path p;
  p.move_to({9, 9});                                       // a move alone: no record
  p.move_to({0x1.0c6fd2p-20f, 0}).line_to({0, 5}).line_to({0, 0});  // passes last against first only
  p.move_to({0, 0}).line_to({4, 0}).line_to({4, 3}).close();  // its own Close, ends apart
  p.line_to({0, 7}).line_to({0, 0});                       // after the Close: starts at (0, 0)
  p.move_to({2, 2}).quad_to({3, 3}, {2, 2});               // a curve back onto its start
  const auto r = stroker_closures(p, Affine{});
  ASSERT_EQ(r.size(), 4u);
  // x = 0x1.0c6fd2p-20, about 1.000005e-6: |x - 0| passes against the bound at x (1e-6 + 1e-5 x)
  // and fails against the bound at 0 (1e-6). First against last is the order tested: open.
  EXPECT_EQ(r[0].first, 1u);
  EXPECT_EQ(r[0].last, 3u);
  EXPECT_EQ(r[0].after_verb, 3u);
  EXPECT_FALSE(r[0].has_close);
  EXPECT_FALSE(r[0].closes);
  EXPECT_TRUE(manim_points_equal_2d(0, 0, 0x1.0c6fd2p-20, 0));
  EXPECT_EQ(r[1].first, 4u);
  EXPECT_EQ(r[1].last, 6u);
  EXPECT_EQ(r[1].after_verb, 7u);
  EXPECT_TRUE(r[1].has_close);
  EXPECT_FALSE(r[1].closes);
  EXPECT_EQ(r[2].first, 4u);  // the closed subpath's start
  EXPECT_EQ(r[2].last, 8u);
  EXPECT_EQ(r[2].after_verb, 9u);
  EXPECT_FALSE(r[2].has_close);
  EXPECT_TRUE(r[2].closes);
  EXPECT_EQ(r[3].first, 9u);
  EXPECT_EQ(r[3].last, 11u);
  EXPECT_EQ(r[3].controls, 1u);
  EXPECT_EQ(r[3].after_verb, 11u);
  EXPECT_TRUE(r[3].closes);
  // Through a map: the same open subpath read in scene units 1e-7 times smaller closes.
  Path q;
  q.move_to({0, 0}).line_to({5, 5}).line_to({3, 0});
  EXPECT_FALSE(stroker_closures(q, Affine{})[0].closes);
  EXPECT_TRUE(stroker_closures(q, Affine::scale(1e-7f))[0].closes);
}

TEST(StrokeDraw, AnOpenSubpathWhoseEndsCoincideStrokesAsTheSameSubpathClosed) {
  // A square drawn open, its last point a rounding step short of its first.
  const float short_by = 1e-6f;  // within 1e-6 + 1e-5 * 10 of the start
  const Path open = line({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {0, short_by}});
  const Path closed = line({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, true);
  for (Cap c : {Cap::Butt, Cap::Square, Cap::Round})
    for (Join j : {Join::Miter, Join::Round, Join::Bevel}) {
      const StrokeStyle st = style(2, c, j);
      EXPECT_TRUE(same(drawn(open, st), plain(closed, st))) << int(c) << " " << int(j);
      EXPECT_FALSE(same(plain(open, st), plain(closed, st)));  // stroke() alone caps it
    }
  // The corner at the seam is mitred like the other three: the closed square's area, not the
  // open one's with two butt caps.
  EXPECT_NEAR(area(drawn(open, style(2, Cap::Butt, Join::Miter)), -3, 13), 80, 1e-3);
}

TEST(StrokeDraw, EndsJustOutsideTheToleranceKeepTheirCaps) {
  // The bound is taken at the last point: at y = 3e-6 it is 1e-6 + 3e-11, so a gap of 3e-6 from a
  // start at y = 0 is outside it, and the subpath is stroked as it is, capped.
  const Path open = line({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 3e-6f}});
  for (Cap c : {Cap::Butt, Cap::Square, Cap::Round}) {
    const StrokeStyle st = style(2, c, Join::Miter);
    EXPECT_TRUE(same(drawn(open, st), plain(open, st))) << int(c);
  }
  // The same gap at y = 1 is within 1e-6 + 1e-5 and joins.
  const Path near_one = line({{0, 1}, {10, 1}, {10, 11}, {0, 11}, {0, 1 + 3e-6f}});
  const Path closed = line({{0, 1}, {10, 1}, {10, 11}, {0, 11}}, true);
  EXPECT_TRUE(same(drawn(near_one, style(2, Cap::Butt, Join::Miter)), plain(closed, style(2, Cap::Butt, Join::Miter))));
}

TEST(StrokeDraw, TheTestIsInSceneUnitsAfterTheDrawsTransformNotInDeviceUnits) {
  // V5's scale-before-the-reveal case: a square of side 1e-5 in local units whose last point is
  // 8e-7 short of its first. Within Manim's tolerance where it lies, but the draw scales it by 1e5
  // into the scene, where the gap is 0.08: Manim leaves it open.
  const Path local = line({{0, 0}, {1e-5f, 0}, {1e-5f, 1e-5f}, {0, 1e-5f}, {0, 8e-7f}});
  auto mapped = [&](float px) {  // the path in device units at `px` per local unit
    std::vector<Point> d;
    for (Point q : local.points()) d.push_back(Affine::scale(px).apply(q));
    return Path::from(local.verbs(), d);
  };
  auto closed = [&](float px) {  // the same, closed: its last point moved onto its first when the
                                 // two lie on one step of Cairo's 1/256-pixel grid
    std::vector<Point> d = mapped(px).points();
    if (8e-7 * px < 1.0 / 512) d.back() = d.front();
    if (1e-5 * px < 1.0 / 512) std::ranges::fill(d, d.front());  // all of it on one step: without length
    std::vector<Verb> v = local.verbs();
    v.push_back(Verb::Close);
    return Path::from(v, d);
  };
  const StrokeStyle st = style(4, Cap::Butt, Join::Miter);
  EXPECT_TRUE(same(stroke_draw(local, Affine::scale(1e5f), mapped(2e7f), st, 1e-3f), plain(mapped(2e7f), st)));
  // Placed in the scene at scale 1 it joins, at every device size: pixels do not enter the test.
  for (float px : {1.f, 1e3f, 2e7f, 1e9f})
    EXPECT_TRUE(same(stroke_draw(local, Affine{}, mapped(px), st, 1e-3f), plain(closed(px), st))) << px;
}

TEST(StrokeDraw, EndsApartOnCairosGridKeepThePlacesAndTheCloseDrawsTheLineBetween) {
  // Seen from close up (a frame 4e-6 scene units wide at 320 pixels), a line from (0, 0) to
  // (8e-7, 0) passes Manim's test, and Cairo closes it with a line 64 pixels long back to its start:
  // the stroke of the closed line, not a point.
  Path local;
  local.move_to({0, 0}).line_to({8e-7f, 0});
  const float px = 8e7f;
  std::vector<Point> d;
  for (Point q : local.points()) d.push_back(Affine::scale(px).apply(q));
  const Path device = Path::from(local.verbs(), d);
  Path closed = device;
  closed.close();
  for (Cap c : {Cap::Butt, Cap::Square, Cap::Round}) {
    const StrokeStyle st = style(4, c, Join::Miter);
    const Path out = stroke_draw(local, Affine{}, device, st, 1e-3f);
    EXPECT_TRUE(same(out, plain(closed, st))) << int(c);
    EXPECT_FALSE(out.empty());
  }
  // A step of the grid apart (1/256 pixel and more) the ends stay; within one they meet.
  Path near_dev;
  near_dev.move_to({0, 0}).line_to({10, 0}).line_to({10, 10}).line_to({0, 10}).line_to({0, 1.0f / 1024});
  Path snapped;
  snapped.move_to({0, 0}).line_to({10, 0}).line_to({10, 10}).line_to({0, 10}).line_to({0, 0}).close();
  const StrokeStyle st = style(2, Cap::Butt, Join::Miter);
  EXPECT_TRUE(same(stroke_draw(near_dev, Affine::scale(1e-5f), near_dev, st, 1e-3f), plain(snapped, st)));
  Path far_dev = Path::from(near_dev.verbs(), [&] {
    auto v = near_dev.points();
    v.back() = {0, 1.0f / 64};
    return v;
  }());
  Path far_closed = far_dev;
  far_closed.close();
  EXPECT_TRUE(same(stroke_draw(far_dev, Affine::scale(1e-5f), far_dev, st, 1e-3f), plain(far_closed, st)));
}

TEST(StrokeDraw, CairosGridRoundsHalfwayToEven) {
  // Ends half a step apart: 160 and 160 + 1/512 pixels are 40960 and 40960.5 steps, which Cairo
  // rounds to the same even step, so they meet; 160 + 1/256 + 1/512 rounds up, a step apart.
  const StrokeStyle st = style(2, Cap::Round, Join::Miter);
  auto line_to = [](float x) {
    Path p;
    p.move_to({160, 5}).line_to({x, 5});
    return p;
  };
  Path dot;
  dot.move_to({160, 5}).line_to({160, 5}).close();
  const float half = 160 + 1.0f / 512, step_and_half = 160 + 3.0f / 512;
  EXPECT_TRUE(same(stroke_draw(line_to(half), Affine::scale(1e-8f), line_to(half), st, 1e-3f), plain(dot, st)));
  Path apart = line_to(step_and_half);
  apart.close();
  EXPECT_TRUE(same(stroke_draw(line_to(step_and_half), Affine::scale(1e-8f), line_to(step_and_half), st, 1e-3f),
                   plain(apart, st)));
  // Inside one step (160 + 1/1024 is 40960.25 steps): they meet. On adjacent steps, a hair apart
  // across the boundary at 40960.5 + ... (160 + 1/512 + 1/4096 is 40960.5625): they stay apart.
  const float inside = 160 + 1.0f / 1024, across = 160 + 1.0f / 512 + 1.0f / 4096;
  EXPECT_TRUE(same(stroke_draw(line_to(inside), Affine::scale(1e-8f), line_to(inside), st, 1e-3f), plain(dot, st)));
  Path adjacent = line_to(across);
  adjacent.close();
  EXPECT_TRUE(same(stroke_draw(line_to(across), Affine::scale(1e-8f), line_to(across), st, 1e-3f), plain(adjacent, st)));
}

TEST(StrokeDraw, AnExplicitlyClosedSubpathWhoseEndsAreOneDevicePointDrawsAsAClosedPoint) {
  // An allowance under "no change to a path whose ends do not coincide", ruled by the C1 design
  // session (2026-12-10): ends 2e-6 apart in the scene fail Manim's test, but both lie on one float
  // in pixels, so the stroker sees a closed point and draws what Cairo draws for one: nothing under
  // square caps (SVG's rule drew a square), a dot under round caps.
  Path local;
  local.move_to({0, 0}).line_to({2e-6f, 0}).close();
  Path device;
  device.move_to({160, 90}).line_to({160, 90}).close();
  EXPECT_FALSE(manim_points_equal_2d(0, 0, 2e-6, 0));
  EXPECT_TRUE(stroke_draw(local, Affine{}, device, style(4, Cap::Square, Join::Miter), 1e-3f).empty());
  EXPECT_NEAR(area(stroke_draw(local, Affine{}, device, style(2, Cap::Round, Join::Miter), 1e-3f), 88, 92), kPi, 3e-3);
}

TEST(StrokeDraw, AHandleOnTheSameGridStepAsTheSeamMovesWithIt) {
  // A square whose last side is a cubic ending, with its last handle, 2^-14 px right of the start:
  // Cairo puts both on the start, so the curve arrives straight down and the seam is mitred like
  // the other corners. Moving only the end would leave the handle behind, and the curve would
  // arrive from the right, turning back on itself at the seam.
  const float e = 1.0f / 16384;
  Path p;
  p.move_to({0, 0}).line_to({64, 0}).line_to({64, 64}).line_to({0, 64}).cubic_to({0, 32}, {e, 0}, {e, 0});
  Path q;
  q.move_to({0, 0}).line_to({64, 0}).line_to({64, 64}).line_to({0, 64}).cubic_to({0, 32}, {0, 0}, {0, 0}).close();
  const StrokeStyle st = style(8, Cap::Butt, Join::Miter);
  EXPECT_TRUE(same(stroke_draw(p, Affine::scale(1.0f / 64), p, st, 1e-3f), plain(q, st)));
  // The seam's outer corner is there: the area of a closed, mitred square ring.
  EXPECT_NEAR(area(stroke_draw(p, Affine::scale(1.0f / 64), p, st, 1e-3f), -10, 74), 72.0 * 72 - 56.0 * 56, 0.05);
}

TEST(StrokeDraw, EverySubpathIsDecidedOnItsOwnEnds) {
  // Three subpaths: one whose ends coincide, one open, and one drawn after a close (which starts
  // at the closed subpath's start) whose ends coincide too.
  Path p;
  p.move_to({0, 0}).line_to({4, 0}).line_to({4, 4}).line_to({0, 1e-6f});
  p.move_to({10, 0}).line_to({14, 0}).line_to({14, 4});
  p.move_to({20, 0}).line_to({24, 0}).close().line_to({20, 4}).line_to({20 + 1e-5f, 0});
  Path q;
  q.move_to({0, 0}).line_to({4, 0}).line_to({4, 4}).line_to({0, 0}).close();
  q.move_to({10, 0}).line_to({14, 0}).line_to({14, 4});
  q.move_to({20, 0}).line_to({24, 0}).close().line_to({20, 4}).line_to({20, 0}).close();
  const StrokeStyle st = style(1, Cap::Square, Join::Miter);
  EXPECT_TRUE(same(drawn(p, st), plain(q, st)));
}

TEST(StrokeDraw, AClosedSubpathWhoseEndsAlmostMeetEndsExactlyAtItsStart) {
  // Its own Close would add a closing segment 1e-6 long, in a direction rounding chose; Manim's
  // camera sees one point there, so the last point is moved onto the first and the close adds
  // nothing.
  Path p = line({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {1e-6f, 1e-6f}}, true);
  const Path closed = line({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, true);
  for (Join j : {Join::Miter, Join::Round, Join::Bevel})
    EXPECT_TRUE(same(drawn(p, style(2, Cap::Butt, j)), plain(closed, style(2, Cap::Butt, j)))) << int(j);
}

TEST(StrokeDraw, ASubpathAllOfOnePointIsADotWithRoundCapsAndNothingOtherwise) {
  // Manim closes it (its ends are one) and Cairo strokes a closed point as a dot under round caps
  // and not at all under butt or square caps, whatever the join (rendered with the pinned Manim).
  Path dot;
  dot.move_to({5, 5}).cubic_to({5, 5}, {5, 5}, {5, 5});
  for (Join j : {Join::Miter, Join::Round, Join::Bevel}) {
    EXPECT_NEAR(area(drawn(dot, style(2, Cap::Round, j)), 3, 7), kPi, 3e-3);
    EXPECT_TRUE(drawn(dot, style(2, Cap::Square, j)).empty());
    EXPECT_TRUE(drawn(dot, style(2, Cap::Butt, j)).empty());
  }
  // stroke() alone keeps SVG's square for an open point, and Cairo's rule for a closed one.
  EXPECT_NEAR(area(stroke(dot, style(2, Cap::Square, Join::Miter), 1e-3f), 3, 7), 4, 1e-3);
  Path closed_dot = dot;
  closed_dot.close();
  EXPECT_TRUE(stroke(closed_dot, style(2, Cap::Square, Join::Miter), 1e-3f).empty());
  // A lone move draws nothing and is not closed into a dot.
  Path lone;
  lone.move_to({1, 1});
  EXPECT_TRUE(drawn(lone, style(2, Cap::Round, Join::Round)).empty());
}

TEST(StrokeDraw, ALineTheTestClosesIsStrokedAsTheOpenLineWithJoinedEnds) {
  // A lattice line's piece far out under a large magnification: about 707 units from the scene
  // origin, where Manim's tolerance is about 7e-3, a piece 4e-3 long passes the test and is closed.
  // In pixels its ends are far apart. It strokes as the open line with flat ends under Miter and
  // Bevel and round ones under Round, whatever its cap (C1 K5.f, issue #257).
  Path local;
  local.move_to({707.1f, -707.1f}).line_to({707.104f, -707.1f});
  Path device;
  device.move_to({-200.25f, 540.5f}).line_to({1620.75f, 540.5f});
  ASSERT_TRUE(manim_points_equal_2d(707.1f, -707.1f, 707.104f, -707.1f));
  ASSERT_FALSE(local.points()[0] == local.points()[1]);
  for (Join j : {Join::Miter, Join::Bevel, Join::Round})
    for (Cap c : {Cap::Butt, Cap::Square, Cap::Round}) {
      const StrokeStyle st = style(5.4f, c, j);
      const StrokeStyle ends = style(5.4f, j == Join::Round ? Cap::Round : Cap::Butt, j);
      const Path out = stroke_draw(local, Affine{}, device, st, 0.05f);
      EXPECT_TRUE(same(out, stroke(device, ends, 0.05f))) << int(j) << " " << int(c);
      EXPECT_EQ(contours(out), 1u);
    }
}

TEST(StrokeDraw, RefusesADevicePathThatIsNotTheLocalOne) {
  const Path a = line({{0, 0}, {1, 0}});
  const Path b = line({{0, 0}, {1, 0}, {2, 0}});
  EXPECT_THROW(stroke_draw(a, Affine{}, b, style(1, Cap::Butt, Join::Miter), 1e-3f), std::invalid_argument);
}

// N5's rule. stroke_draw's grid test and this one agree but where the grid has a say.
TEST(StrokeOutline, EndsMeetByTheirDistanceNotByWhereTheGridLies) {
  const StrokeStyle st = style(8, Cap::Butt, Join::Miter);
  const uint32_t yes = 1, no = 0;
  const float step = 1.0f / 256;
  auto ring = [](float x, float gap) { return line({{x, 0}, {x + 64, 0}, {x + 64, 64}, {x, 64}, {x + gap, gap}}); };
  auto out = [&](const Path& p, uint32_t bit, float closing) { return stroke_outline(p, {&bit, 1}, closing, st, 1e-3f, false); };
  // A gap of 1/1024 px across a boundary of Cairo's grid, and one inside a step: the same outline, moved.
  for (float x : {0.0f, 1.0f / 512 - 1.0f / 2048, 0.125f}) {
    const Path met = line({{x, 0}, {x + 64, 0}, {x + 64, 64}, {x, 64}}, true);
    Path snapped = line({{x, 0}, {x + 64, 0}, {x + 64, 64}, {x, 64}, {x, 0}});
    snapped.close();
    EXPECT_TRUE(same(out(ring(x, step / 4), yes, step), plain(snapped, st))) << x;
    EXPECT_TRUE(same(out(ring(x, step), yes, step), plain(snapped, st))) << x;  // at most
    Path apart = ring(x, step * 1.25f);
    apart.close();
    EXPECT_TRUE(same(out(ring(x, step * 1.25f), yes, step), plain(apart, st))) << x;
    EXPECT_TRUE(same(out(ring(x, step), yes, step / 2), plain([&] {
      Path p = ring(x, step);
      p.close();
      return p;
    }(), st))) << x;
    EXPECT_TRUE(same(out(ring(x, step / 4), no, step), plain(ring(x, step / 4), st))) << x;
    EXPECT_NEAR(area(out(ring(x, step / 4), yes, step), -10, 74), area(plain(met, st), -10, 74), 1e-6);
  }
  // A control point as near moves too; one farther stays.
  Path p, q;
  p.move_to({0, 0}).line_to({64, 0}).line_to({64, 64}).line_to({0, 64}).cubic_to({step * 2, 32}, {step, 0}, {step, step});
  q.move_to({0, 0}).line_to({64, 0}).line_to({64, 64}).line_to({0, 64}).cubic_to({step * 2, 32}, {0, 0}, {0, 0}).close();
  EXPECT_TRUE(same(out(p, yes, step), plain(q, st)));
  // Also when the end is on the start already, with the subpath's own Close or without.
  Path met;
  met.move_to({0, 0}).line_to({64, 0}).line_to({64, 64}).line_to({0, 64}).cubic_to({step * 2, 32}, {step, 0}, {0, 0});
  EXPECT_TRUE(same(out(met, yes, step), plain(q, st)));
  EXPECT_FALSE(same(out(met, no, step), plain(q, st)));
  met.close();
  EXPECT_TRUE(same(out(met, yes, step), plain(q, st)));
  EXPECT_THROW(stroke_outline(p, {}, step, st, 1e-3f), std::invalid_argument);
}

TEST(StrokeOutline, ClosedBitsAreStrokerClosures) {
  // Forty subpaths, some closed by their ends, some by a Close, some followed by a lone move.
  Path p;
  for (int i = 0; i < 40; ++i) {
    const float x = float(i);
    p.move_to({x, 0}).quad_to({x + 1, 0}, {x + 1, 1}).line_to({x, i % 3 ? 0.0f : 0.5f});
    if (i % 4 == 1) p.close();
    if (i % 7 == 2) p.line_to({x, 2});
    if (i % 5 == 0) p.move_to({9, 9});
  }
  std::vector<uint8_t> verbs;
  std::vector<std::array<float, 2>> points;
  for (Verb v : p.verbs()) verbs.push_back(uint8_t(v));
  for (Point q : p.points()) points.push_back({q.x, q.y});
  const auto want = stroker_closures(p, Affine{2, 1, -1, 2, 5, 6});
  std::vector<uint32_t> bits{77, 77, 77, 77};
  closed_subpaths(verbs, points, Affine{2, 1, -1, 2, 5, 6}, bits);
  ASSERT_GT(want.size(), 40u);
  ASSERT_EQ(bits.size(), (want.size() + 31) / 32);
  for (size_t i = 0; i < want.size(); ++i) EXPECT_EQ(bits[i / 32] >> (i % 32) & 1, uint32_t(want[i].closes)) << i;
  points.pop_back();
  EXPECT_THROW(closed_subpaths(verbs, points, Affine{}, bits), std::invalid_argument);
}

TEST(Stroke, ATurnThatTakesTooManySegmentsIsRefused) {
  // Every piece is within the tolerance; the width asks for ten million of them.
  Path p;
  p.move_to({0, 0}).cubic_to({0, 4.f / 3}, {1, 4.f / 3}, {1, 0});
  EXPECT_THROW(stroke(p, style(1e14f, Cap::Butt, Join::Miter), 1), std::length_error);
}

TEST(StrokeOutline, ItsQuadraticsLieOnTheTrueOffsets) {
  // Curves of every size and bend, under strokes from thin to wide. Where a whole side is quadratics,
  // each of their points must lie by the true offset: within a fifth of the tolerance, but for what
  // measuring only a step's middle can overlook.
  Lcg next{5};
  const double tol = 0.05;
  int fitted = 0;
  size_t quads = 0;
  for (int k = 0; k < 1500; ++k) {
    const double size = std::pow(10, next(0, 2.7)), r = std::pow(10, next(-0.5, 1.7));
    Curve c;
    double along = next(0, 2 * kPi), x = 0, y = 0;
    c.q.push_back({0, 0});
    for (int i = k % 3 ? 3 : 2; i; --i) {
      along += next(-1.2, 1.2);
      const double leg = size * next(0.1, 1);
      x += leg * std::cos(along), y += leg * std::sin(along);
      c.q.push_back({float(x), float(y)});
    }
    Path p;
    p.move_to(c.q[0]);
    if (c.q.size() == 3) p.quad_to(c.q[1], c.q[2]);
    else p.cubic_to(c.q[1], c.q[2], c.q[3]);
    const uint32_t open = 0;
    const Path s = stroke_outline(p, {&open, 1}, 0, style(float(2 * r), Cap::Butt, Join::Miter), float(tol));
    const auto lines = std::ranges::count(s.verbs(), Verb::Line);
    if (lines != 1) continue;  // more than the cap between the sides
    ++fitted, quads += s.verbs().size() - 3;
    constexpr int kSamples = 2000;
    std::vector<double> ox, oy;
    for (double side : {1.0, -1.0})
      for (int i = 0; i <= kSamples; ++i) {
        double px, py, tx, ty;
        c.at(double(i) / kSamples, px, py, tx, ty);
        ox.push_back(px - side * r * ty), oy.push_back(py + side * r * tx);
      }
    const auto by = [&](int side, double px, double py) {
      double best = 1e30;
      for (int i = side * (kSamples + 1), end = i + kSamples; i < end; ++i) {
        const double ax = px - ox[size_t(i)], ay = py - oy[size_t(i)];
        const double dx = ox[size_t(i) + 1] - ox[size_t(i)], dy = oy[size_t(i) + 1] - oy[size_t(i)], l = dx * dx + dy * dy;
        const double h = l > 0 ? std::clamp((ax * dx + ay * dy) / l, 0.0, 1.0) : 0;
        best = std::min(best, (ax - h * dx) * (ax - h * dx) + (ay - h * dy) * (ay - h * dy));
      }
      return std::sqrt(best);
    };
    const Point* q = s.points().data();
    Point at = *q++;
    int side = 0;
    double most = 0;
    for (Verb v : s.verbs()) {
      if (v == Verb::Line) at = *q++, side = 1;
      if (v != Verb::Quad) continue;
      for (int j = 1; j <= 4; ++j) {
        const double t = j / 4.0, u = 1 - t;
        most = std::max(most, by(side, u * u * at.x + 2 * u * t * q[0].x + t * t * q[1].x, u * u * at.y + 2 * u * t * q[0].y + t * t * q[1].y));
      }
      at = q[1], q += 2;
    }
    EXPECT_LE(most, 0.4 * tol) << k;
  }
  EXPECT_GT(fitted, 750);
  EXPECT_LT(quads, size_t(fitted) * 40);
}

TEST(StrokeOutline, ACurveThatTurnsAllButRoundKeepsItsEnd) {
  // All but straight, it goes past an end and back; both ends of each step look alike.
  const Curve c{{{0x1.27cd52p+8f, -0x1.e60606p+5f}, {0x1.316f7ep+8f, -0x1.231d6ap+6f}, {0x1.fa436ap+7f, -0x1.df1eap+2f}, {0x1.8c5998p+8f, -0x1.748a38p+7f}}};
  Path p;
  p.move_to(c.q[0]).cubic_to(c.q[1], c.q[2], c.q[3]);
  const uint32_t open = 0;
  const Path s = stroke_outline(p, {&open, 1}, 0, style(3, Cap::Butt, Join::Miter), 0.05f);
  for (int i = 0; i <= 200; ++i) {
    double x, y, tx, ty;
    c.at((i + 0.371) / 202, x, y, tx, ty);
    EXPECT_NE(curve_test::winding_at(s, x, y), 0) << i;
  }
}

// A path to stroke, and how.
struct AnyStroke {
  Path path;
  uint32_t closed;
  float closing;
  StrokeStyle style;
  float tolerance;
};
template <class Next>
AnyStroke any_stroke(Next&& next) {
  // On a small grid points meet, lines reverse and curves stop; off it nothing does.
  const float scale = std::ldexp(1.f, int(next(6)) * 3 - 7);
  const uint32_t cells = next(2) ? 9 : 1u << 20;
  const float unit = scale * 16 / float(cells);
  const auto any = [&] { return Point{(float(next(cells)) - float(cells / 2)) * unit, (float(next(cells)) - float(cells / 2)) * unit}; };
  Path p;
  uint32_t closed = next(16);
  for (uint32_t s = 0, subpaths = 1 + next(4) / 2; s < subpaths; ++s) {
    Point at = any(), handle{};
    const Point first = at;
    p.move_to(at);
    for (uint32_t v = 0, n = next(6); v < n; ++v) {
      Point c1 = any(), c2 = any(), to = v + 1 == n && next(2) ? first : any();
      if (next(2)) c1 = {2 * at.x - handle.x, 2 * at.y - handle.y};  // smooth, once there is a handle
      if (next(8) == 0) c2 = to;
      if (next(8) == 0) c1 = at;
      switch (next(4)) {
        case 0: p.line_to(to), handle = at; break;
        case 1: p.quad_to(c1, to), handle = c1; break;
        default: p.cubic_to(c1, c2, to), handle = c2; break;
      }
      at = to;
    }
    if (next(3) == 0) p.close();
  }
  const StrokeStyle st{next(40) ? scale * std::ldexp(1 + float(next(8)) / 8, int(next(9)) - 5) : 0, Cap(next(3)), Join(next(3)), float(next(12)) / 2};
  const float tolerance = std::ldexp(scale, -int(next(8)) - 1), closing = next(2) ? unit : unit / 256;
  return {std::move(p), closed, closing, st, tolerance};
}

// The bits of the outlines: what draws one outline on two machines or keeps one across versions
// compares them so. (Last changed when the disc around a cusp became the stroke's.)
class StrokeBits : public testing::TestWithParam<bool> {};
INSTANTIATE_TEST_SUITE_P(StrokeOutline, StrokeBits, testing::Bool());
TEST_P(StrokeBits, OfACorpusStay) {
  const bool curves = GetParam();
  uint64_t seed = 1, digest = 0xcbf29ce484222325u;
  const auto next = [&](uint32_t n) {
    seed = seed * 6364136223846793005u + 1442695040888963407u;
    return uint32_t((seed >> 33) % n);
  };
  const auto take = [&](uint32_t w) { digest = (digest ^ w) * 0x100000001b3u; };
  size_t outlines = 0, vertices = 0;
  for (int k = 0; k < 40000; ++k) {
    const auto [p, closed, closing, st, tolerance] = any_stroke(next);
    const Path out = stroke_outline(p, {&closed, 1}, closing, st, tolerance, curves);
    for (Verb v : out.verbs()) take(uint32_t(v));
    for (Point q : out.points()) take(std::bit_cast<uint32_t>(q.x)), take(std::bit_cast<uint32_t>(q.y));
    outlines += !out.empty(), vertices += out.points().size();
  }
  EXPECT_EQ(outlines, 35231u);
  EXPECT_EQ(vertices, curves ? 10690195u : 11209589u);
  EXPECT_EQ(digest, curves ? 14856722079820165103u : 2873635578783302169u);
}

TEST(StrokeSides, EachLiesBesideItsCubic) {
  uint32_t state = 11;
  const auto next = [&](uint32_t n) {
    state = state * 1664525u + 1013904223u;
    return uint32_t(uint64_t(state) * n >> 32);
  };
  Stroker stroker;
  size_t sides = 0, wrong = 0;
  for (int k = 0; k < 40000; ++k) {
    const auto [path, closed, closing, style, tolerance] = any_stroke(next);
    std::vector<uint8_t> verbs;
    std::vector<std::array<float, 2>> points;
    for (Verb v : path.verbs()) verbs.push_back(uint8_t(v));
    for (Point q : path.points()) points.push_back({q.x, q.y});
    const Contours& made = stroker.sides(verbs, points, {1, 0, 0, 1}, {&closed, 1}, closing, style, tolerance);
    EXPECT_TRUE(made.sides.empty() || made.half == .5f * style.width);
    size_t contour = 0, before = 0;
    for (const Contours::Side& s : made.sides) {
      while (made.ends.at(contour) <= s.end) ++contour;
      const uint32_t first = contour ? made.ends[contour - 1] : 0;
      ASSERT_TRUE(s.end > before && s.end > first && s.curve < made.curves.size()) << k;  // one after another, from a point of the contour
      before = s.end;
      const auto& c = made.curves[s.curve];
      ASSERT_TRUE(c.chords > 1 && c.chords < 4096 && c.depth < 7 && c.index < 1u << c.depth && !made.controls[s.end] && !made.controls[s.end - 1]) << k;
      const auto of = c.part();
      const Point p[4] = {of[s.back ? 3 : 0], of[s.back ? 2 : 1], of[s.back ? 1 : 2], of[s.back ? 0 : 3]};
      for (const auto& [at, a, b] : {std::tuple{s.end - 1, p[0], p[1]}, {s.end, p[2], p[3]}}) {
        const Point on = at == s.end ? p[3] : p[0];
        const double x = double(b.x) - a.x, y = double(b.y) - a.y, l = std::hypot(x, y), h = made.half;
        const Point q = made.points[at];
        // Two that go on from one another within a quarter of the tolerance, across, have one end.
        wrong += !(std::hypot(on.x - y / l * h - q.x, on.y + x / l * h - q.y) <= .36 * tolerance + 1e-6 * (h + std::fabs(on.x) + std::fabs(on.y)));
      }
      ++sides;
    }
  }
  EXPECT_EQ(wrong, 0u);
  EXPECT_GT(sides, 10000u);
  std::printf("%zu sides\n", sides);
}

TEST(StrokeSides, ReachAsFarAsTheOutline) {
  // Short bends and hairpins under wide strokes: what a line from end to end, or halves whose points lie too close, leave out.
  struct Case { Point p[4]; float width; };
  constexpr float kGap = 0x1p-13f;
  Stroker stroker;
  for (const Case& c : {Case{{{0, 0}, {.1f, 0}, {.2f, .002f}, {.3f, .002f}}, 200}, Case{{{0, 1024}, {100, 1024}, {100, 1024 + kGap}, {0, 1024 + kGap}}, 20},
                        Case{{{0, 0}, {.4f, .3f}, {.1f, .3f}, {.5f, 0}}, 40}, Case{{{1000, 1000}, {1100, 1000}, {1100, 1000.02f}, {1000, 1000.02f}}, 6}}) {
    SCOPED_TRACE(c.width);
    const std::vector<uint8_t> verbs{0, 3};
    std::vector<std::array<float, 2>> points;
    for (Point q : c.p) points.push_back({q.x, q.y});
    const uint32_t open = 0;
    const StrokeStyle st = style(c.width, Cap::Butt, Join::Miter);
    const auto reach = [](const Contours& o) {
      std::array<float, 4> box{1e9f, 1e9f, -1e9f, -1e9f};
      for (Point q : o.points) box = {std::min(box[0], q.x), std::min(box[1], q.y), std::max(box[2], q.x), std::max(box[3], q.y)};
      return box;
    };
    const auto want = reach(stroker.outline(verbs, points, {1, 0, 0, 1}, {&open, 1}, 0, st, .025f));
    const auto got = reach(stroker.sides(verbs, points, {1, 0, 0, 1}, {&open, 1}, 0, st, .025f));
    for (int i = 0; i < 4; ++i) EXPECT_NEAR(got[size_t(i)], want[size_t(i)], .05) << i;
  }
}
