// Warp (C3 V2, composite AD8) against goldens of the pinned Manim's Homotopy
// (tests/parity/goldens/v2_warp.json, made by tests/parity/generators/v2_morph.py), and its
// structural rules.
#include "palladion/curve/warp.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "json_lite.h"
#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"

using namespace palladion::curve;

namespace {

// The generator's WARP, operation for operation.
std::array<double, 2> homotopy(double x, double y, double t) {
  return {x + t * 0.25 * y * y, y + t * (0.3 * x * y - 0.1 * x * x)};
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

// The bound CarriedHandlesAgreeWithAMatrixOnEveryControlPoint asserts, in units in the last place
// of the largest coordinate (at most 3.1e-14 of it). The test measures 135.0. A handle is the
// anchor plus a hundred times a difference of two mapped points, each right to about half a
// unit, so a little over a hundred is what the rule costs.
constexpr double kAffineBoundUlps = 140;

PathD path_of(std::initializer_list<std::uint8_t> verbs, std::initializer_list<double> points) {
  PathD p;
  p.verbs = verbs;
  p.points = points;
  return p;
}

}  // namespace

// Manim's Homotopy is VMobject.apply_function at each progress, and "smoothed" is that followed
// by make_smooth. The map is polynomial, so both sides do the same IEEE operations; 1e-12 leaves
// room only for the last bits of a handle pushed back out a hundredfold. The largest deviation
// is printed.
TEST(WarpParity, ManimHomotopy) {
  const auto g = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/v2_warp.json");
  ASSERT_EQ(g["manim"].s, "0.20.1");
  double worst = 0;
  int cases = 0, smoothed_closed = 0, smoothed_open = 0;
  for (const auto& c : g["cases"].a) {
    const double t = c["t"].n;
    const bool smoothed = c["kind"].s == "smoothed";
    SCOPED_TRACE(c["shape"].s + " " + c["kind"].s + " t=" + std::to_string(t));
    const auto points = c["points"].numbers(), want = c["warped"].numbers();
    const PointMap map = [t](double x, double y) { return homotopy(x, y, t); };
    // On Manim's points, and on the path they draw (moves, cubics and closes).
    const double on_points = max_diff(warp_points(points, map, smoothed), want);
    const PathD path = path_of_manim_points(points);
    const PathD warped = warp(path, map, smoothed);
    const double on_path = max_diff(manim_points(warped), want);
    EXPECT_LE(on_points, 1e-12);
    EXPECT_LE(on_path, 1e-12);
    EXPECT_EQ(warped.verbs, path.verbs);
    if (std::isfinite(on_points) && std::isfinite(on_path)) worst = std::max({worst, on_points, on_path});
    ++cases;
    // The glyph outlines exercise both of Manim's smoothings: a closed subpath that starts at a
    // positive coordinate is smoothed as closed, one that starts at a negative coordinate as open.
    if (smoothed && c["shape"].s == "letter_d_shifted") ++smoothed_closed;
    if (smoothed && c["shape"].s == "letter_b") ++smoothed_open;
  }
  EXPECT_EQ(cases, 40);
  EXPECT_EQ(smoothed_closed, 5);
  EXPECT_EQ(smoothed_open, 5);
  std::printf("largest deviation from Manim's Homotopy: %.3g units\n", worst);
}

// Under an affine map a carried handle is the map of the handle, as it is of an anchor: the
// engine's one rule agrees with a matrix applied to every control point. The agreement is up to
// rounding that the hundredfold push enlarges; it is measured here in units in the last place
// (the gap from the largest coordinate a case holds to the next double), and held under a bound.
TEST(Warp, CarriedHandlesAgreeWithAMatrixOnEveryControlPoint) {
  const auto g = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/v2_warp.json");
  struct Matrix {
    double a, b, c, d, e, f;  // x' = a x + c y + e, y' = b x + d y + f
  };
  const Matrix maps[] = {{1, 0, 0.5, 1, 0, 0},          // a shear
                         {0.6, 0.8, -0.8, 0.6, 0, 0},   // a turn
                         {2.5, 0, 0, -0.4, 0, 0},       // an uneven scale with a flip
                         {1.3, 0.7, -0.2, 0.9, 3, -2},  // any of them, moved
                         {1, 0, 0, 1, 1000, 1000},      // far from the origin
                         {1e-3, 0, 0, 1e3, 0, 0}};
  double worst = 0;  // in ulps of the largest coordinate a case holds, before or after
  int cases = 0;
  for (const auto& c : g["cases"].a) {
    if (c["t"].n != 0 || c["kind"].s != "homotopy") continue;  // each outline once
    const auto points = c["points"].numbers();
    for (const Matrix& m : maps) {
      const PointMap map = [m](double x, double y) {
        return std::array<double, 2>{m.a * x + m.c * y + m.e, m.b * x + m.d * y + m.f};
      };
      double size = 0;
      auto through = [&](std::vector<double> p) {
        for (std::size_t i = 0; i < p.size(); i += 2) {
          const auto q = map(p[i], p[i + 1]);
          size = std::max({size, std::fabs(p[i]), std::fabs(p[i + 1]), std::fabs(q[0]), std::fabs(q[1])});
          p[i] = q[0], p[i + 1] = q[1];
        }
        return p;
      };
      const auto every = through(points);
      const auto carried = warp_points(points, map, false);
      worst = std::max(worst, max_diff(carried, every) / (std::nextafter(size, INFINITY) - size));
      // Anchors are the map itself, bit for bit.
      for (std::size_t k = 0; k < carried.size(); k += 8) {
        EXPECT_EQ(carried[k], every[k]);
        EXPECT_EQ(carried[k + 7], every[k + 7]);
      }
      // And on a path, where lines and quadratics are raised first: raising commutes with the map.
      const PathD path = path_of({0, 1, 2, 3, 4}, {0.5, -1, 2, 0.25, 3, 1, 2, 2, 1, 3, -1, 3, -1.5, 1});
      size = 0;
      const auto mapped = through(manim_points(path));
      worst = std::max(
          worst, max_diff(manim_points(warp(path, map, false)), mapped) / (std::nextafter(size, INFINITY) - size));
      ++cases;
    }
  }
  EXPECT_EQ(cases, 24);
  EXPECT_LE(worst, kAffineBoundUlps);
  std::printf("carried handles under affine maps: within %.1f ulps of the largest coordinate\n", worst);
}

TEST(Warp, RaisesLinesAndKeepsCurveCounts) {
  // A triangle of lines closed by its close, a quadratic, and a lone move.
  const PathD path = path_of({0, 1, 1, 4, 0, 2, 0}, {0, 0, 2, 0, 1, 2, 5, 5, 6, 7, 7, 5, 9, 9});
  const PointMap bend = [](double x, double y) { return homotopy(x, y, 1.0); };
  for (bool smooth : {false, true}) {
    const PathD out = warp(path, bend, smooth);
    // Lines and the quadratic are cubics, the line the close draws is a curve before it, and the
    // lone move stays.
    EXPECT_EQ(out.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 4, 0, 3, 0}));
    EXPECT_EQ(Spline::of(out).size(), Spline::of(path).size());
    // Anchors are the map of the path's anchors.
    const auto a = Spline::of(path).curves();
    const auto b = Spline::of(out).curves();
    for (std::size_t i = 0; i < a.size(); ++i) {
      const auto s = homotopy(a[i].start()[0], a[i].start()[1], 1.0), e = homotopy(a[i].end()[0], a[i].end()[1], 1.0);
      EXPECT_EQ(b[i].start(), s);
      EXPECT_EQ(b[i].end(), e);
    }
    const auto q = homotopy(9, 9, 1.0);
    EXPECT_EQ(out.points[out.points.size() - 2], q[0]);
    EXPECT_EQ(out.points.back(), q[1]);
  }
  // A straight edge bends under a map that bends. The map sends the edge x = 0 to the parabola
  // x = y^2 / 4: the warped curve's middle is on it within 1e-3 (a handle pulled to a hundredth
  // is a finite difference, not the derivative), where the chord of the mapped ends is at 0.25.
  const PathD edge = path_of({0, 1}, {0, -1, 0, 1});
  const PathD bent = warp(edge, bend, false);
  EXPECT_EQ(bent.verbs, (std::vector<std::uint8_t>{0, 3}));
  EXPECT_NEAR(curve_point(Spline::of(bent).curves()[0], 0.5)[0], 0.0, 1e-3);
  EXPECT_EQ(bent.points[0], 0.25);
  EXPECT_EQ(bent.points[6], 0.25);
  // The batch form is the same map.
  const BatchMap batch = [](std::span<double> xy) {
    for (std::size_t i = 0; i < xy.size(); i += 2) {
      const auto q = homotopy(xy[i], xy[i + 1], 1.0);
      xy[i] = q[0], xy[i + 1] = q[1];
    }
  };
  for (bool smooth : {false, true}) EXPECT_EQ(warp_batch(path, batch, smooth), warp(path, bend, smooth));
}

TEST(Warp, SmoothHandles) {
  // Through its anchors, with one tangent at each inner anchor: the handles on either side of an
  // anchor mirror each other.
  std::vector<double> p;
  const double anchors[5][2] = {{1, 1}, {2, 3}, {4, 3.5}, {5, 1}, {7, 2}};
  for (int i = 0; i < 4; ++i)
    p.insert(p.end(), {anchors[i][0], anchors[i][1], 0, 0, 0, 0, anchors[i + 1][0], anchors[i + 1][1]});
  make_smooth(p);
  for (int i = 0; i < 4; ++i) {
    EXPECT_EQ(p[std::size_t(8 * i)], anchors[i][0]);
    EXPECT_EQ(p[std::size_t(8 * i + 7)], anchors[i + 1][1]);
  }
  for (int i = 1; i < 4; ++i)
    for (int d = 0; d < 2; ++d)
      EXPECT_NEAR(p[std::size_t(8 * i + 2 + d)] - anchors[i][d], anchors[i][d] - p[std::size_t(8 * (i - 1) + 4 + d)],
                  1e-14);
  // One curve becomes a straight line.
  std::vector<double> one = {0, 0, 5, 5, -5, 5, 3, 0};
  make_smooth(one);
  EXPECT_NEAR(one[2], 1, 1e-15);
  EXPECT_NEAR(one[4], 2, 1e-15);
  EXPECT_EQ(one[3], 0);
  EXPECT_THROW(make_smooth(one = {0, 0, 1, 1}), std::invalid_argument);
  const PointMap same = [](double x, double y) { return std::array<double, 2>{x, y}; };
  EXPECT_THROW(warp_points(std::vector<double>{0, 0, 1, 1}, same, false), std::invalid_argument);
}
