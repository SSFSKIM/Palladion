// Morph alignment (C3 V2, composite AD8): Manim's rule against goldens of the pinned Manim's
// align_points (tests/parity/goldens/v2_align.json, made by tests/parity/generators/v2_morph.py),
// and the topology-aware rule's property on the registered fixture set
// (docs/doperpowers/ledgers/2026-12-05-p1-c3-v2-report.md).
#include "palladion/curve/morph.h"

#include <gtest/gtest.h>

#include <algorithm>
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
