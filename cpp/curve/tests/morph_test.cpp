// Morph alignment (C3 V2, composite AD8): Manim's rule against goldens of the pinned Manim's
// align_points (tests/parity/goldens/v2_align.json, made by tests/parity/generators/v2_morph.py),
// and the topology-aware rule's property on the registered fixture set
// (docs/doperpowers/ledgers/2026-12-05-p1-c3-v2-report.md).
#include "palladion/curve/morph.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include "json_lite.h"
#include "morph_check.h"

using namespace palladion::curve;

namespace {

json_lite::Value golden(const std::string& name) {
  const auto v = json_lite::read_file(std::string(PALLADION_PARITY_GOLDENS) + "/" + name);
  EXPECT_EQ(v["manim"].s, "0.20.1");
  return v;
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

int count(const PathD& p, Verb v) { return int(std::count(p.verbs.begin(), p.verbs.end(), std::uint8_t(v))); }

}  // namespace

// Equal within float64 noise: Manim multiplies its subdivision matrix through BLAS, whose order
// of additions and use of fused multiplies are its own, so the last bits of a subdivided point
// may differ. The tolerance is 1e-12 units on coordinates of a few units; the largest deviation
// is printed.
TEST(MorphParity, ManimAlignPoints) {
  const auto g = golden("v2_align.json");
  double worst = 0;
  int fixtures = 0;
  for (const auto& c : g["cases"].a) {
    SCOPED_TRACE(c["name"].s);
    const Aligned out = align(c["a"].numbers(), c["b"].numbers(), MorphRule::Manim);
    ASSERT_EQ(out.source.size(), out.target.size());
    const double diff =
        std::max(max_diff(out.source, c["aligned_a"].numbers()), max_diff(out.target, c["aligned_b"].numbers()));
    EXPECT_LE(diff, 1e-12);
    if (std::isfinite(diff)) worst = std::max(worst, diff);
    fixtures += c.has("fixture");
    // The straight path is the source at 0 and the target at 1, bit for bit.
    EXPECT_EQ(morph_points(out, 0), out.source);
    EXPECT_EQ(morph_points(out, 1), out.target);
  }
  EXPECT_EQ(fixtures, 18);  // the registered set, both directions, and the two reordered variants
  std::printf("largest deviation from Manim's align_points: %.3g units\n", worst);
}

TEST(Morph, ManimRuleStructure) {
  // A curve subdivided in three keeps its ends and its shape: the parts are cut at thirds.
  const std::vector<double> one = {0, 0, 3, 2, -1, 2, 2, 0};
  std::vector<double> three;
  for (int k = 0; k < 3; ++k) three.insert(three.end(), {double(k), 0, k + 1 / 3.0, 0, k + 2 / 3.0, 0, k + 1.0, 0});
  const Aligned out = align(one, three, MorphRule::Manim);
  ASSERT_EQ(out.source.size(), 24u);
  EXPECT_EQ(out.target, three);
  Curve c;
  c.degree = 3;
  std::copy(one.begin(), one.end(), c.p.begin());
  for (int k = 0; k < 3; ++k) {
    const Curve part = partial(c, k / 3.0, (k + 1) / 3.0);
    for (int j = 0; j < 8; ++j) EXPECT_NEAR(out.source[std::size_t(8 * k + j)], part.p[std::size_t(j)], 1e-14);
  }
  // Points that are not four per curve are refused, under either rule.
  const std::vector<double> ragged = {0, 0, 1, 1, 2, 2};
  EXPECT_THROW(align(ragged, one, MorphRule::Manim), std::invalid_argument);
  EXPECT_THROW(align(one, ragged, MorphRule::Manim), std::invalid_argument);
  // Two empty shapes are aligned as they are.
  EXPECT_TRUE(align({}, {}, MorphRule::Manim).source.empty());
}

TEST(Morph, PathOfManimPoints) {
  // Two subpaths: a closed triangle of lines, and an open curve that starts elsewhere.
  std::vector<double> p;
  auto line = [&](double x0, double y0, double x1, double y1) {
    p.insert(p.end(), {x0, y0, (2 * x0 + x1) / 3, (2 * y0 + y1) / 3, (x0 + 2 * x1) / 3, (y0 + 2 * y1) / 3, x1, y1});
  };
  line(0, 0, 1, 0);
  line(1, 0, 0, 1);
  line(0, 1, 0, 0);
  p.insert(p.end(), {5, 5, 6, 7, 7, 7, 8, 5});
  const PathD path = path_of_manim_points(p);
  EXPECT_EQ(path.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 4, 0, 3}));
  EXPECT_EQ(Spline::of(path).size(), 4u);
  EXPECT_EQ(count(path, Verb::Close), 1);
  // A curve that starts within Manim's tolerance of the last end continues the subpath.
  std::vector<double> q = {0, 0, 1, 0, 2, 0, 3, 0, 3 + 5e-7, 0, 4, 1, 5, 1, 6, 0};
  EXPECT_EQ(path_of_manim_points(q).verbs, (std::vector<std::uint8_t>{0, 3, 3}));
  q[8] = 3 + 1e-3;
  EXPECT_EQ(path_of_manim_points(q).verbs, (std::vector<std::uint8_t>{0, 3, 0, 3}));
  EXPECT_TRUE(path_of_manim_points({}).empty());
}

namespace {

std::vector<double> square_points(double cx, double cy, double half, bool clockwise = false) {
  std::vector<std::array<double, 2>> corners = {
      {cx + half, cy + half}, {cx - half, cy + half}, {cx - half, cy - half}, {cx + half, cy - half}};
  if (clockwise) std::reverse(corners.begin(), corners.end());
  std::vector<double> p;
  for (std::size_t i = 0; i < 4; ++i) {
    const auto a = corners[i], b = corners[(i + 1) % 4];
    p.insert(p.end(), {a[0], a[1], (2 * a[0] + b[0]) / 3, (2 * a[1] + b[1]) / 3, (a[0] + 2 * b[0]) / 3,
                       (a[1] + 2 * b[1]) / 3, b[0], b[1]});
  }
  return p;
}

std::vector<double> joined(std::initializer_list<std::vector<double>> parts) {
  std::vector<double> p;
  for (const auto& part : parts) p.insert(p.end(), part.begin(), part.end());
  return p;
}

// What cutting, turning and reversing contours must not change: the length of a shape's curves,
// and the area each subpath encloses, summed in absolute value. Both are exact up to rounding (x
// dy is a quintic, which three Gauss points integrate exactly).
struct Measure {
  double area = 0, length = 0;
};
Measure measure(const std::vector<double>& points) {
  Measure m;
  const double nodes[3] = {0.5 - 0.5 * std::sqrt(0.6), 0.5, 0.5 + 0.5 * std::sqrt(0.6)},
               weights[3] = {5 / 18.0, 8 / 18.0, 5 / 18.0};
  const PathD path = path_of_manim_points(points);
  double enclosed = 0;
  std::size_t k = 0;
  for (std::uint8_t v : path.verbs) {
    if (Verb(v) == Verb::Move) {
      m.area += std::fabs(enclosed);
      enclosed = 0;
      k += 2;
    } else if (Verb(v) == Verb::Cubic) {
      Curve c;
      c.degree = 3;
      std::copy(path.points.begin() + std::ptrdiff_t(k - 2), path.points.begin() + std::ptrdiff_t(k + 6), c.p.begin());
      m.length += curve_length(c);
      for (int i = 0; i < 3; ++i)
        enclosed += weights[i] * curve_point(c, nodes[i])[0] * curve_derivative(c, nodes[i])[1];
      k += 6;
    }
  }
  m.area += std::fabs(enclosed);
  return m;
}

// The first progress k / 64 at which the morph meets itself, and at how many of the 65.
struct Failure {
  int first = -1, count = 0;
  morph_check::Meeting meeting;
};
Failure failure_of(const Aligned& aligned) {
  Failure f;
  for (int k = 0; k <= 64; ++k) {
    const auto m = morph_check::meeting(morph_points(aligned, k / 64.0));
    if (!m) continue;
    if (f.first < 0) f.first = k, f.meeting = *m;
    ++f.count;
  }
  return f;
}

}  // namespace

TEST(MorphCheck, TellsCrossingsContactsAndNesting) {
  using morph_check::meeting;
  EXPECT_FALSE(meeting(square_points(0, 0, 1)));
  EXPECT_FALSE(meeting(joined({square_points(0, 0, 1), square_points(0, 0, 0.5, true)})));  // nested
  EXPECT_FALSE(meeting(joined({square_points(0, 0, 1), square_points(3, 0, 1)})));          // apart
  // Two contours that cross, that share a stretch of an edge, and that touch at a corner.
  for (const auto& other : {square_points(1, 1, 1), square_points(2, 0.5, 1), square_points(2, 2, 1)}) {
    const auto m = meeting(joined({square_points(0, 0, 1), other}));
    ASSERT_TRUE(m);
    EXPECT_FALSE(m->self());
  }
  // A contour that crosses itself: a bow tie.
  std::vector<double> bow;
  const double c[4][2] = {{0, 0}, {1, 1}, {1, 0}, {0, 1}};
  for (int i = 0; i < 4; ++i) {
    const double* a = c[i];
    const double* b = c[(i + 1) % 4];
    bow.insert(bow.end(), {a[0], a[1], (2 * a[0] + b[0]) / 3, (2 * a[1] + b[1]) / 3, (a[0] + 2 * b[0]) / 3,
                           (a[1] + 2 * b[1]) / 3, b[0], b[1]});
  }
  const auto self = meeting(bow);
  ASSERT_TRUE(self);
  EXPECT_TRUE(self->self());
  // A contour collapsed to a point is ignored, on another's boundary too.
  EXPECT_FALSE(meeting(joined({square_points(0, 0, 1), square_points(1, 1, 0)})));
  // The flattening is within its tolerance of the curves: a four-arc circle keeps its area.
  const double h = 4 * (std::sqrt(2.0) - 1) / 3;
  const std::vector<double> circle = {1,  0, 1,  h,  h,  1,  0, 1,  0, 1,  -h, 1,  -1, h,  -1, 0,
                                      -1, 0, -1, -h, -h, -1, 0, -1, 0, -1, h,  -1, 1,  -h, 1,  0};
  const auto flat = morph_check::contours_of(circle);
  ASSERT_EQ(flat.size(), 1u);
  EXPECT_NEAR(flat[0].signed_area, measure(circle).area, 6.3 * 1e-4);
  EXPECT_LE(flat[0].perimeter, measure(circle).length);
  EXPECT_NEAR(flat[0].perimeter, measure(circle).length, 1e-3);
}

// The property the fixture set is registered for: at every t = k / 64 each contour is simple and
// no two contours meet. Both ends are the two shapes themselves.
TEST(MorphTopology, NoSelfIntersectionOnTheFixtureSet) {
  const auto g = golden("v2_align.json");
  int fixtures = 0;
  for (const auto& c : g["cases"].a) {
    if (!c.has("fixture")) continue;
    ++fixtures;
    SCOPED_TRACE("fixture " + c["fixture"].s + ": " + c["name"].s);
    const auto a = c["a"].numbers(), b = c["b"].numbers();
    const Aligned out = align(a, b, MorphRule::Topology);
    ASSERT_EQ(out.source.size(), out.target.size());
    const Measure sa = measure(a), sb = measure(b), oa = measure(out.source), ob = measure(out.target);
    EXPECT_NEAR(oa.area, sa.area, 1e-9);
    EXPECT_NEAR(oa.length, sa.length, 1e-9);
    EXPECT_NEAR(ob.area, sb.area, 1e-9);
    EXPECT_NEAR(ob.length, sb.length, 1e-9);
    const Failure f = failure_of(out);
    EXPECT_EQ(f.count, 0) << "first at t = " << f.first << "/64: " << f.meeting.text();
  }
  EXPECT_EQ(fixtures, 18);
}

// Manim's rule on the same set, for the report: a comparison, not a gate.
TEST(MorphTopology, ManimRuleOnTheFixtureSetForComparison) {
  const auto g = golden("v2_align.json");
  for (const auto& c : g["cases"].a) {
    if (!c.has("fixture")) continue;
    const Failure f = failure_of(align(c["a"].numbers(), c["b"].numbers(), MorphRule::Manim));
    if (f.count == 0)
      std::printf("manim  %-10s %-45s holds\n", c["fixture"].s.c_str(), c["name"].s.c_str());
    else
      std::printf("manim  %-10s %-45s fails at %d of 65, first t = %d/64: %s\n", c["fixture"].s.c_str(),
                  c["name"].s.c_str(), f.count, f.first, f.meeting.text().c_str());
  }
}

TEST(MorphTopology, Structure) {
  const auto square = square_points(0, 0, 1);
  // The same shape twice aligns to itself.
  const Aligned same = align(square, square, MorphRule::Topology);
  EXPECT_EQ(same.source, square);
  EXPECT_EQ(same.target, square);
  // A shape and nothing: every contour grows from a point inside itself, a hole from its
  // parent's point.
  const auto ring = joined({square_points(3, 2, 1), square_points(3, 2, 0.5, true)});
  for (int direction = 0; direction < 2; ++direction) {
    const Aligned grown = direction ? align(ring, {}, MorphRule::Topology) : align({}, ring, MorphRule::Topology);
    const auto& full = direction ? grown.source : grown.target;
    const auto& null = direction ? grown.target : grown.source;
    EXPECT_EQ(full, ring);
    ASSERT_EQ(null.size(), ring.size());
    for (std::size_t i = 0; i < null.size(); i += 2) {
      EXPECT_EQ(null[i], null[0]);
      EXPECT_EQ(null[i + 1], null[1]);
    }
    EXPECT_LT(std::fabs(null[0] - 3), 1);
    EXPECT_LT(std::fabs(null[1] - 2), 1);
    EXPECT_EQ(failure_of(grown).count, 0);
  }
  // Open paths pair in order and are cut to the same curves; their ends stay their ends.
  const std::vector<double> one = {0, 0, 3, 2, -1, 2, 2, 0};
  std::vector<double> three;
  for (int k = 0; k < 3; ++k) three.insert(three.end(), {double(k), 5, k + 1 / 3.0, 5, k + 2 / 3.0, 5, k + 1.0, 5});
  const Aligned open = align(one, three, MorphRule::Topology);
  ASSERT_EQ(open.source.size(), 24u);
  EXPECT_EQ(open.target, three);
  EXPECT_EQ(open.source[0], 0);
  EXPECT_EQ(open.source[22], 2);
  EXPECT_EQ(open.source[23], 0);
  // Deterministic, and refusing what it cannot place.
  EXPECT_EQ(align(ring, square, MorphRule::Topology), align(ring, square, MorphRule::Topology));
  std::vector<double> bad = square;
  bad[3] = std::nan("");
  EXPECT_THROW(align(bad, square, MorphRule::Topology), std::invalid_argument);
  EXPECT_THROW(align(std::vector<double>{0, 0, 1, 1}, square, MorphRule::Topology), std::invalid_argument);
}

// Every pair of shapes of the goldens, fixtures and the rest (open paths, a shape with useless
// end curves, an empty one), each against each: the aligned arrays are the two shapes, cut.
TEST(MorphTopology, AnyPairKeepsBothShapes) {
  const auto g = golden("v2_align.json");
  std::vector<std::vector<double>> shapes;
  for (const auto& c : g["cases"].a)
    if (c["name"].s.find("_reversed") == std::string::npos)
      shapes.push_back(c["a"].numbers()), shapes.push_back(c["b"].numbers());
  for (std::size_t i = 0; i < shapes.size(); ++i)
    for (std::size_t j = 0; j < shapes.size(); ++j) {
      SCOPED_TRACE("shapes " + std::to_string(i) + " and " + std::to_string(j));
      const Aligned out = align(shapes[i], shapes[j], MorphRule::Topology);
      ASSERT_EQ(out.source.size(), out.target.size());
      ASSERT_EQ(out.source.size() % 8, 0u);
      for (double v : out.source) ASSERT_TRUE(std::isfinite(v));
      for (double v : out.target) ASSERT_TRUE(std::isfinite(v));
      const Measure a = measure(shapes[i]), b = measure(shapes[j]), oa = measure(out.source), ob = measure(out.target);
      EXPECT_NEAR(oa.area, a.area, 1e-9);
      EXPECT_NEAR(oa.length, a.length, 1e-9);
      EXPECT_NEAR(ob.area, b.area, 1e-9);
      EXPECT_NEAR(ob.length, b.length, 1e-9);
    }
}

namespace {

std::vector<double> polyline_points(std::initializer_list<std::array<double, 2>> corners) {
  std::vector<double> p;
  const std::array<double, 2>* a = nullptr;
  for (const auto& b : corners) {
    if (a)
      p.insert(p.end(), {(*a)[0], (*a)[1], (2 * (*a)[0] + b[0]) / 3, (2 * (*a)[1] + b[1]) / 3, ((*a)[0] + 2 * b[0]) / 3,
                         ((*a)[1] + 2 * b[1]) / 3, b[0], b[1]});
    a = &b;
  }
  return p;
}

// The winding number of a shape's fill at a point: every contour counted as the renderer fills
// it, an open one closed by a line back to its start.
int winding_at(const std::vector<double>& points, double x, double y) {
  int w = 0;
  for (const auto& c : morph_check::contours_of(points)) {
    const std::size_t n = c.v.size();
    for (std::size_t i = 0; i < n; ++i) {
      const auto& a = c.v[i];
      const auto& b = c.v[(i + 1) % n];
      if (a[1] == b[1] || y < std::min(a[1], b[1]) || y >= std::max(a[1], b[1])) continue;
      if (a[0] + (y - a[1]) / (b[1] - a[1]) * (b[0] - a[0]) < x) w += b[1] > a[1] ? 1 : -1;
    }
  }
  return w;
}

}  // namespace

// Reversing the target's winding reverses every contour that takes part in its fill, an open
// one too: a clockwise open triangle inside a counter-clockwise square is a hole, and stays one.
TEST(MorphTopology, ReversalKeepsTheFill) {
  const auto source = square_points(0, 0, 2, true);  // clockwise
  const auto target = joined({square_points(0, 0, 2), polyline_points({{-1, -1}, {0, 1}, {1, -1}})});
  ASSERT_NE(winding_at(target, 1.5, 1.5), 0);
  ASSERT_EQ(winding_at(target, 0, -0.5), 0);  // inside the triangle
  const Aligned out = align(source, target, MorphRule::Topology);
  EXPECT_NE(winding_at(out.target, 1.5, 1.5), 0);
  EXPECT_EQ(winding_at(out.target, 0, -0.5), 0);
  EXPECT_NE(winding_at(out.source, 1.5, 1.5), 0);
  EXPECT_NE(winding_at(out.source, 0, -0.5), 0);
}

// An open contour's polygon reaches its last point: a contour with no partner is checked against
// all of the line it would cross. Here a line grows beside one that sweeps past, and at the
// rule's own progress steps the two do not meet. (The registered check ignores a straight open
// contour, which has no area, so the segments are tested directly.)
TEST(MorphTopology, OpenContoursAreCheckedToTheirEnd) {
  const auto source = polyline_points({{-3, 5}, {-2, -3}});
  const auto target = joined({polyline_points({{-5, 1}, {-2, 1}}), polyline_points({{-2, 2}, {0, -2}})});
  const Aligned out = align(source, target, MorphRule::Topology);
  ASSERT_EQ(out.source.size(), 16u);
  for (int k = 1; k < 16; ++k) {
    const auto p = morph_points(out, k / 16.0);
    EXPECT_FALSE(morph_check::segments_meet({p[0], p[1]}, {p[6], p[7]}, {p[8], p[9]}, {p[14], p[15]}))
        << "at t = " << k << "/16";
  }
}

// Far from the origin, where Manim's tolerance for equal points is wide, and on a path long
// beside one of its curves, every curve that draws something is kept.
TEST(MorphTopology, KeepsShortCurves) {
  for (const auto& path :
       {polyline_points({{99998, 0}, {100000, 0}, {100000.5, 0}}), polyline_points({{0, 0}, {1e9, 0}, {1e9, 0.5}})}) {
    const Aligned out = align(path, path, MorphRule::Topology);
    for (const auto* side : {&out.source, &out.target}) {
      ASSERT_GE(side->size(), 8u);
      EXPECT_EQ((*side)[side->size() - 2], path[path.size() - 2]);
      EXPECT_EQ(side->back(), path.back());
      EXPECT_NEAR(measure(*side).length, measure(path).length, 1e-6);
    }
  }
}

// The turn of three points against integer arithmetic: points on a lattice, collinear by
// construction or one step off, scaled by powers of two.
TEST(MorphCheck, OrientationIsExact) {
  std::uint64_t state = 0x9e3779b97f4a7c15ull;
  auto next = [&](std::int64_t range) {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return std::int64_t((state >> 20) % std::uint64_t(2 * range + 1)) - range;
  };
  int collinear = 0;
  for (int trial = 0; trial < 200000; ++trial) {
    const std::int64_t range = trial % 2 ? (std::int64_t(1) << 20) : (std::int64_t(1) << 50);
    const std::int64_t ax = next(range), ay = next(range), dx = next(range >> 8), dy = next(range >> 8), k = next(100);
    const std::int64_t bx = ax + dx, by = ay + dy;
    const std::int64_t cx = ax + k * dx + (trial % 3 == 1 ? next(1) : 0),
                       cy = ay + k * dy + (trial % 3 == 2 ? next(1) : 0);
    const __int128 det = __int128(bx - ax) * (cy - ay) - __int128(by - ay) * (cx - ax);
    const int want = det > 0 ? 1 : det < 0 ? -1 : 0;
    collinear += want == 0;
    const double scale = std::ldexp(1.0, int(trial % 7) * 9 - 60);
    const double a[2] = {double(ax) * scale, double(ay) * scale}, b[2] = {double(bx) * scale, double(by) * scale};
    const double c[2] = {double(cx) * scale, double(cy) * scale};
    ASSERT_EQ(orientation(a, b, c), want) << "trial " << trial;
    ASSERT_EQ(orientation(b, a, c), -want) << "trial " << trial;
    ASSERT_EQ(orientation(c, a, b), want) << "trial " << trial;
  }
  EXPECT_GT(collinear, 50000);
}

// The contact test is exact: a point on a segment's line is found there whatever the rounding
// of the cross product.
TEST(MorphCheck, ExactContacts) {
  const double e = std::ldexp(1.0, -52);
  EXPECT_TRUE(morph_check::segments_meet({1, 5}, {-0.25, -1.25}, {e, 5 * e}, {e, -1}));
  EXPECT_TRUE(morph_check::segments_meet({e, 5 * e}, {e, -1}, {1, 5}, {-0.25, -1.25}));
  // And a point one unit in the last place above the line is not on it.
  EXPECT_FALSE(morph_check::segments_meet({1, 5}, {-0.25, -1.25}, {e, 5 * e + std::ldexp(1.0, -102)}, {e, 1}));
}

// Long contours: a hundred thousand segments a side come out whole, in as many curves as the two
// hold between them. The time is printed, not asserted (a unit test runs on loaded hosts and
// under sanitizers); the report has it as a benchmark.
TEST(MorphTopology, LongContours) {
  std::vector<double> a, b;
  const int n = 100000;
  for (int i = 0; i < n; ++i) {
    const double x0 = i * 1e-3, x1 = (i + 1) * 1e-3, y0 = (i % 2) * 1e-3, y1 = ((i + 1) % 2) * 1e-3;
    a.insert(a.end(), {x0, y0, (2 * x0 + x1) / 3, (2 * y0 + y1) / 3, (x0 + 2 * x1) / 3, (y0 + 2 * y1) / 3, x1, y1});
    b.insert(b.end(), {x0, 5 + 2 * y0, (2 * x0 + x1) / 3, 5 + 2 * (2 * y0 + y1) / 3, (x0 + 2 * x1) / 3,
                       5 + 2 * (y0 + 2 * y1) / 3, x1, 5 + 2 * y1});
  }
  const auto begin = std::chrono::steady_clock::now();
  const Aligned out = align(a, b, MorphRule::Topology);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
  ASSERT_EQ(out.source.size(), out.target.size());
  EXPECT_GE(out.source.size(), a.size());
  EXPECT_LE(out.source.size(), a.size() + b.size());
  EXPECT_EQ(out.source[0], a[0]);
  EXPECT_EQ(out.source[out.source.size() - 2], a[a.size() - 2]);
  EXPECT_EQ(out.target[1], b[1]);
  EXPECT_EQ(out.target.back(), b.back());
  EXPECT_NEAR(measure(out.source).length, measure(a).length, 1e-6);
  EXPECT_NEAR(measure(out.target).length, measure(b).length, 1e-6);
  std::printf("two contours of %d segments aligned in %.3f s\n", n, seconds);
}

// Manim computes its subdivision matrix in int32 and overflows from 1291 parts of one curve;
// the port does not, so a line cut in 1291 still ends where it ends.
TEST(Morph, ManimRuleBeyondManimsOverflow) {
  const auto line = polyline_points({{1, 0}, {2, 0}});
  std::vector<double> many;
  for (int i = 0; i < 1291; ++i) many.insert(many.end(), {double(i), 3, i + 1 / 3.0, 3, i + 2 / 3.0, 3, i + 1.0, 3});
  const Aligned out = align(line, many, MorphRule::Manim);
  ASSERT_EQ(out.source.size(), many.size());
  EXPECT_EQ(out.source[0], 1);
  EXPECT_NEAR(out.source[out.source.size() - 2], 2, 1e-12);
  for (std::size_t k = 0; k + 8 <= out.source.size(); k += 8) {
    EXPECT_NEAR(out.source[k], 1 + double(k / 8) / 1291, 1e-12);
    EXPECT_NEAR(out.source[k + 6], 1 + double(k / 8 + 1) / 1291, 1e-12);
  }
}

namespace {

int subpaths_drawn(const std::vector<double>& points) { return count(path_of_manim_points(points), Verb::Move); }

}  // namespace

// Contours that were separate subpaths are drawn as separate subpaths, whatever order they are
// emitted in and whichever way they are turned: two lines that share a point do not become one
// bent line whose fill is a triangle.
TEST(MorphTopology, ContoursStaySeparateSubpaths) {
  // Reversed with the whole shape, the first line ends where the second starts.
  const auto corner =
      joined({square_points(0, 0, 2), polyline_points({{5, 0}, {6, 0}}), polyline_points({{5, 1}, {5, 0}})});
  ASSERT_EQ(subpaths_drawn(corner), 3);
  const Aligned turned = align(square_points(0, 0, 2, true), corner, MorphRule::Topology);
  EXPECT_EQ(subpaths_drawn(turned.target), 3);
  EXPECT_EQ(winding_at(turned.target, 5.25, 0.25), 0);
  for (int k = 1; k <= 64; ++k) EXPECT_EQ(subpaths_drawn(morph_points(turned, k / 64.0)), 3) << "at t = " << k << "/64";
  // Emitted in the source's order, a line would follow the one it shares a point with.
  const auto source = joined({polyline_points({{0, -3}, {1, -3}}), polyline_points({{1.2, -3}, {1.2, -2}}),
                              polyline_points({{5, 2}, {6, 2}})});
  const auto target =
      joined({polyline_points({{0, 0}, {1, 0}}), polyline_points({{5, 5}, {6, 5}}), polyline_points({{1, 0}, {1, 1}})});
  ASSERT_EQ(subpaths_drawn(target), 3);
  const Aligned ordered = align(source, target, MorphRule::Topology);
  EXPECT_EQ(winding_at(ordered.target, 0.75, 0.25), 0);
  for (int k = 0; k <= 64; ++k)
    EXPECT_EQ(subpaths_drawn(morph_points(ordered, k / 64.0)), 3) << "at t = " << k << "/64";
  EXPECT_NEAR(measure(ordered.target).length, measure(target).length, 1e-12);
  // No order keeps these two apart: the second starts where the first ends in the source, and
  // the first starts where the second ends in the target. A null curve goes between them, and
  // each is drawn alone at every progress.
  const auto first = joined({polyline_points({{0, 0}, {1, 0}}), polyline_points({{5, 5}, {0, 0}})});
  const auto second = joined({polyline_points({{10, 5}, {13, 0}}), polyline_points({{10, 0}, {10, 5}})});
  ASSERT_EQ(subpaths_drawn(first), 2);
  ASSERT_EQ(subpaths_drawn(second), 2);
  const Aligned parted = align(first, second, MorphRule::Topology);
  ASSERT_EQ(parted.source.size(), 24u);  // two lines and the null curve between them
  for (int k = 0; k <= 64; ++k) {
    const auto shape = morph_points(parted, k / 64.0);
    EXPECT_EQ(subpaths_drawn(shape), 3) << "at t = " << k << "/64";
    // The null curve is the middle one, within a hair of the end of the line before it.
    for (std::size_t j = 0; j < 8; j += 2) {
      EXPECT_EQ(shape[8 + j], shape[8]);
      EXPECT_EQ(shape[9 + j], shape[9]);
    }
    EXPECT_GT(std::hypot(shape[8] - shape[6], shape[9] - shape[7]), 1e-5);
    EXPECT_LT(std::hypot(shape[8] - shape[6], shape[9] - shape[7]), 2e-3);
  }
  EXPECT_NEAR(measure(parted.source).length, measure(first).length, 1e-12);
  EXPECT_NEAR(measure(parted.target).length, measure(second).length, 1e-12);
}

// An open contour is turned only with its whole shape. One whose lobes cancel has no net area
// and still fills: turned alone inside a square, its lobe and its hole would change places.
TEST(MorphTopology, OpenContoursTurnOnlyWithTheWholeShape) {
  const auto wave = polyline_points({{0, 0}, {1, 1}, {2, -1}, {3, 0}});
  const auto back = polyline_points({{3, 0}, {2, -1}, {1, 1}, {0, 0}});
  const auto target = joined({square_points(1.5, 0, 4), wave});
  const Aligned out = align(joined({square_points(1.5, 0, 4), back}), target, MorphRule::Topology);
  ASSERT_NE(winding_at(target, 0.9, 0.4) == 0, winding_at(target, 2.1, -0.4) == 0);  // one lobe fills, one is a hole
  EXPECT_EQ(winding_at(out.target, 0.9, 0.4) == 0, winding_at(target, 0.9, 0.4) == 0);
  EXPECT_EQ(winding_at(out.target, 2.1, -0.4) == 0, winding_at(target, 2.1, -0.4) == 0);
}

// Where two curves join within Manim's tolerance the renderer draws the second from the first's
// end and never sees its own start. Turning the shape round keeps that: what is drawn is the
// same curves, the other way.
TEST(MorphTopology, ReversalKeepsWhatIsDrawn) {
  const auto loose =
      joined({polyline_points({{100000, -1}, {100000, 0}}), polyline_points({{100000.5, 0}, {100000.5, 1}})});
  ASSERT_EQ(subpaths_drawn(loose), 1);
  const auto target = joined({square_points(0, 0, 2), loose});
  const Aligned out = align(square_points(0, 0, 2, true), target, MorphRule::Topology);
  EXPECT_NEAR(measure(out.target).length, measure(target).length, 1e-9);
  // The start the renderer discards is not a point of the result.
  for (std::size_t i = 0; i + 2 <= out.target.size(); i += 2)
    EXPECT_FALSE(out.target[i] == 100000.5 && out.target[i + 1] == 0);
}

// The turn stays exact where products of coordinates leave the range of doubles: the points are
// brought to unit size first.
TEST(MorphCheck, OrientationAcrossTheExponentRange) {
  const double s = std::ldexp(1.0, -510), u = std::ldexp(1.0, -562);
  const double a[2] = {0, 0}, b[2] = {s, u}, c[2] = {u, 0};  // the determinant is -u * u, below the smallest double
  EXPECT_EQ(orientation(a, b, c), -1);
  EXPECT_EQ(orientation(a, c, b), 1);
  for (int e : {-1000, -600, 600, 1000}) {
    const double k = std::ldexp(1.0, e);
    const double p[2] = {k, 5 * k}, q[2] = {-0.25 * k, -1.25 * k}, on[2] = {0.5 * k, 2.5 * k};
    const double off[2] = {0.5 * k, std::nextafter(2.5 * k, INFINITY)};
    EXPECT_EQ(orientation(p, q, on), 0) << e;
    EXPECT_EQ(orientation(q, p, off), -orientation(p, q, off)) << e;
    EXPECT_NE(orientation(p, q, off), 0) << e;
  }
}
