// Morph alignment (C3 V2, composite AD8): Manim's rule against goldens of the pinned Manim's
// align_points (tests/parity/goldens/v2_align.json, made by tests/parity/generators/v2_morph.py),
// and the topology-aware rule's property on the registered fixture set
// (docs/doperpowers/ledgers/2026-12-05-p1-c3-v2-report.md).
#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "json_lite.h"
#include "morph_check.h"

using namespace palladion::curve;
using morph_check::morph_points;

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

int count(const std::vector<std::uint8_t>& verbs, Verb v) {
  return int(std::count(verbs.begin(), verbs.end(), std::uint8_t(v)));
}

// A shape in Manim's layout as the renderer reads it, and an aligned morph at its two ends and at
// a progress: its points under its verbs.
PathD drawn(const std::vector<double>& manim_xy) { return path_of_manim_points(manim_xy); }
PathD source_of(const Aligned& a) { return {a.verbs, a.source}; }
PathD target_of(const Aligned& a) { return {a.verbs, a.target}; }
PathD path_at(const Aligned& a, double t) { return {a.verbs, morph_points(a, t)}; }

// A path of moves, cubics and closes in Manim's layout: four points per curve, its start the
// point before it.
std::vector<double> manim_layout(const PathD& path) {
  std::vector<double> out;
  std::size_t k = 0;
  for (std::uint8_t v : path.verbs) {
    if (Verb(v) == Verb::Move) {
      k += 2;
    } else if (Verb(v) == Verb::Cubic) {
      out.insert(out.end(), path.points.begin() + std::ptrdiff_t(k - 2), path.points.begin() + std::ptrdiff_t(k + 6));
      k += 6;
    }
  }
  return out;
}

// The points that verbs take from a shape in Manim's layout: each contour's first, and the three
// after every curve's start.
std::vector<double> taken(const std::vector<std::uint8_t>& verbs, const std::vector<double>& manim_xy) {
  std::vector<double> out;
  std::size_t curve = 0;
  for (std::uint8_t v : verbs) {
    if (8 * curve + 8 > manim_xy.size()) break;
    const auto at = manim_xy.begin() + std::ptrdiff_t(8 * curve);
    if (Verb(v) == Verb::Move) out.insert(out.end(), at, at + 2);
    if (Verb(v) == Verb::Cubic) out.insert(out.end(), at + 2, at + 8), ++curve;
  }
  return out;
}

// Whether Manim's renderer starts a subpath at a curve: it does not start where the last ended,
// within Manim's tolerance for equal points.
bool breaks_at(const std::vector<double>& manim_xy, std::size_t curve) {
  auto close = [](double a, double b) { return std::fabs(a - b) <= 1e-6 + 1e-5 * std::fabs(b); };
  const double* p = &manim_xy[8 * curve];
  return !(close(p[-2], p[0]) && close(p[-1], p[1]));
}

}  // namespace

// Equal within float64 noise: Manim multiplies its subdivision matrix through BLAS, whose order
// of additions and use of fused multiplies are its own, so the last bits of a subdivided point
// may differ. The tolerance is 1e-12 units on coordinates of a few units; the largest deviation
// is printed.
//
// The goldens are in Manim's layout. The result holds every point of them that a renderer reads,
// Manim's too: a contour's first point, and each curve's three after its start. Its contours
// start exactly where Manim's renderer would start a subpath of either aligned shape.
TEST(MorphParity, ManimAlignPoints) {
  const auto g = golden("v2_align.json");
  double worst = 0;
  int fixtures = 0;
  for (const auto& c : g["cases"].a) {
    SCOPED_TRACE(c["name"].s);
    const Aligned out = align(c["a"].numbers(), c["b"].numbers(), MorphRule::Manim);
    const auto want_a = c["aligned_a"].numbers(), want_b = c["aligned_b"].numbers();
    ASSERT_EQ(out.source.size(), out.target.size());
    ASSERT_EQ(want_a.size(), want_b.size());
    ASSERT_EQ(std::size_t(count(out.verbs, Verb::Cubic)) * 8, want_a.size());
    EXPECT_NO_THROW(Spline::of(source_of(out)));
    const double diff =
        std::max(max_diff(out.source, taken(out.verbs, want_a)), max_diff(out.target, taken(out.verbs, want_b)));
    EXPECT_LE(diff, 1e-12);
    if (std::isfinite(diff)) worst = std::max(worst, diff);
    fixtures += c.has("fixture");
    std::size_t curve = 0;
    for (std::size_t i = 0; i < out.verbs.size(); ++i) {
      if (Verb(out.verbs[i]) != Verb::Cubic) continue;
      if (curve > 0)
        EXPECT_EQ(Verb(out.verbs[i - 1]) == Verb::Move, breaks_at(want_a, curve) || breaks_at(want_b, curve))
            << "curve " << curve;
      ++curve;
    }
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
  EXPECT_EQ(out.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3}));
  const auto cut = manim_layout(source_of(out));
  ASSERT_EQ(cut.size(), 24u);
  EXPECT_EQ(manim_layout(target_of(out)), three);
  Curve c;
  c.degree = 3;
  std::copy(one.begin(), one.end(), c.p.begin());
  for (int k = 0; k < 3; ++k) {
    const Curve part = partial(c, k / 3.0, (k + 1) / 3.0);
    for (int j = 0; j < 8; ++j) EXPECT_NEAR(cut[std::size_t(8 * k + j)], part.p[std::size_t(j)], 1e-14);
  }
  // Points that are not four per curve are refused, under either rule.
  const std::vector<double> ragged = {0, 0, 1, 1, 2, 2};
  EXPECT_THROW(align(ragged, one, MorphRule::Manim), std::invalid_argument);
  EXPECT_THROW(align(one, ragged, MorphRule::Manim), std::invalid_argument);
  // Two empty shapes are aligned as they are.
  EXPECT_TRUE(align({}, {}, MorphRule::Manim).source.empty());
  EXPECT_TRUE(align({}, {}, MorphRule::Manim).verbs.empty());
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
  EXPECT_EQ(count(path.verbs, Verb::Close), 1);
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
Measure measure(const PathD& path) {
  Measure m;
  const double nodes[3] = {0.5 - 0.5 * std::sqrt(0.6), 0.5, 0.5 + 0.5 * std::sqrt(0.6)},
               weights[3] = {5 / 18.0, 8 / 18.0, 5 / 18.0};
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
    const auto m = morph_check::meeting(path_at(aligned, k / 64.0));
    if (!m) continue;
    if (f.first < 0) f.first = k, f.meeting = *m;
    ++f.count;
  }
  return f;
}

}  // namespace

TEST(MorphCheck, TellsCrossingsContactsAndNesting) {
  auto meeting = [](const std::vector<double>& manim_xy) { return morph_check::meeting(drawn(manim_xy)); };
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
  const auto flat = morph_check::contours_of(drawn(circle));
  ASSERT_EQ(flat.size(), 1u);
  EXPECT_NEAR(flat[0].signed_area, measure(drawn(circle)).area, 6.3 * 1e-4);
  EXPECT_LE(flat[0].perimeter, measure(drawn(circle)).length);
  EXPECT_NEAR(flat[0].perimeter, measure(drawn(circle)).length, 1e-3);
}

// The property the fixture set is registered for: at every t = k / 64 each contour is simple and
// no two contours meet, the contours being those the aligned verbs state. Both ends are the two
// shapes themselves.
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
    const Measure sa = measure(drawn(a)), sb = measure(drawn(b)), oa = measure(source_of(out)),
                  ob = measure(target_of(out));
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
  EXPECT_EQ(source_of(same), drawn(square));
  EXPECT_EQ(target_of(same), drawn(square));
  EXPECT_EQ(same.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 3, 4}));
  // A shape and nothing: every contour grows from a point inside itself, a hole from its
  // parent's point.
  const auto ring = joined({square_points(3, 2, 1), square_points(3, 2, 0.5, true)});
  for (int direction = 0; direction < 2; ++direction) {
    const Aligned grown = direction ? align(ring, {}, MorphRule::Topology) : align({}, ring, MorphRule::Topology);
    const auto& full = direction ? grown.source : grown.target;
    const auto& null = direction ? grown.target : grown.source;
    EXPECT_EQ((PathD{grown.verbs, full}), drawn(ring));  // two contours, each closed
    ASSERT_EQ(null.size(), full.size());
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
  EXPECT_EQ(open.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3}));
  ASSERT_EQ(open.source.size(), 20u);
  EXPECT_EQ(target_of(open), drawn(three));
  EXPECT_EQ(open.source[0], 0);
  EXPECT_EQ(open.source[18], 2);
  EXPECT_EQ(open.source[19], 0);
  // Deterministic, and refusing what it cannot place.
  EXPECT_EQ(align(ring, square, MorphRule::Topology), align(ring, square, MorphRule::Topology));
  std::vector<double> bad = square;
  bad[3] = std::nan("");
  EXPECT_THROW(align(bad, square, MorphRule::Topology), std::invalid_argument);
  EXPECT_THROW(align(std::vector<double>{0, 0, 1, 1}, square, MorphRule::Topology), std::invalid_argument);
  // Dashes far too short make contours without end: an error at once, not a build that does not end.
  std::vector<double> dashes;
  for (int i = 0; i < 100000; ++i) {
    const double x = 0.001 * i;
    dashes.insert(dashes.end(), {x, 0, x + 0.0001, 0, x + 0.0002, 0, x + 0.0003, 0});
  }
  EXPECT_THROW(align(dashes, square, MorphRule::Topology), std::invalid_argument);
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
      ASSERT_NO_THROW(Spline::of(source_of(out)));  // the points are what the verbs take
      for (double v : out.source) ASSERT_TRUE(std::isfinite(v));
      for (double v : out.target) ASSERT_TRUE(std::isfinite(v));
      const Measure a = measure(drawn(shapes[i])), b = measure(drawn(shapes[j])), oa = measure(source_of(out)),
                    ob = measure(target_of(out));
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

// The winding number of a path's fill at a point: every contour counted as the renderer fills
// it, an open one closed by a line back to its start.
int winding_at(const PathD& path, double x, double y) {
  int w = 0;
  for (const auto& c : morph_check::contours_of(path)) {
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
  ASSERT_NE(winding_at(drawn(target), 1.5, 1.5), 0);
  ASSERT_EQ(winding_at(drawn(target), 0, -0.5), 0);  // inside the triangle
  const Aligned out = align(source, target, MorphRule::Topology);
  EXPECT_NE(winding_at(target_of(out), 1.5, 1.5), 0);
  EXPECT_EQ(winding_at(target_of(out), 0, -0.5), 0);
  EXPECT_NE(winding_at(source_of(out), 1.5, 1.5), 0);
  EXPECT_NE(winding_at(source_of(out), 0, -0.5), 0);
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
      EXPECT_NEAR(measure({out.verbs, *side}).length, measure(drawn(path)).length, 1e-6);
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
  EXPECT_EQ(count(out.verbs, Verb::Move), 1);
  EXPECT_GE(count(out.verbs, Verb::Cubic), n);
  EXPECT_LE(count(out.verbs, Verb::Cubic), 2 * n);
  EXPECT_EQ(out.source[0], a[0]);
  EXPECT_EQ(out.source[out.source.size() - 2], a[a.size() - 2]);
  EXPECT_EQ(out.target[1], b[1]);
  EXPECT_EQ(out.target.back(), b.back());
  EXPECT_NEAR(measure(source_of(out)).length, measure(drawn(a)).length, 1e-6);
  EXPECT_NEAR(measure(target_of(out)).length, measure(drawn(b)).length, 1e-6);
  std::printf("two contours of %d segments aligned in %.3f s\n", n, seconds);
}

// Manim computes its subdivision matrix in int32 and overflows from 1291 parts of one curve;
// the port does not, so a line cut in 1291 still ends where it ends.
TEST(Morph, ManimRuleBeyondManimsOverflow) {
  const auto line = polyline_points({{1, 0}, {2, 0}});
  std::vector<double> many;
  for (int i = 0; i < 1291; ++i) many.insert(many.end(), {double(i), 3, i + 1 / 3.0, 3, i + 2 / 3.0, 3, i + 1.0, 3});
  const Aligned out = align(line, many, MorphRule::Manim);
  const auto cut = manim_layout(source_of(out));
  ASSERT_EQ(cut.size(), many.size());
  EXPECT_EQ(cut[0], 1);
  EXPECT_NEAR(cut[cut.size() - 2], 2, 1e-12);
  for (std::size_t k = 0; k + 8 <= cut.size(); k += 8) {
    EXPECT_NEAR(cut[k], 1 + double(k / 8) / 1291, 1e-12);
    EXPECT_NEAR(cut[k + 6], 1 + double(k / 8 + 1) / 1291, 1e-12);
  }
}

namespace {

int moves(const PathD& path) { return count(path.verbs, Verb::Move); }
// How many subpaths Manim's renderer would find in a path's points, reading them back: the
// reading a morph is not drawn by.
int moves_read_back(const PathD& path) { return moves(drawn(manim_layout(path))); }

const std::vector<std::uint8_t> kTwoLines = {0, 3, 0, 3}, kThreeLines = {0, 3, 0, 3, 0, 3};

}  // namespace

// The verbs of Manim's rule: a contour per pair of subpaths, closed when both sides are.
TEST(Morph, WhatIsOnePointGoesByHowFarOutItLiesInTheScene) {
  // Two small squares beside one another are two contours, wherever the origin of the coordinates that say them is.
  const std::vector<double> two = joined({square_points(0, 0, .1), square_points(.3, 0, .1)}), one = square_points(3, 0, 2);
  const auto off = [](std::vector<double> p) {
    for (std::size_t i = 0; i < p.size(); ++i) p[i] += i % 2 ? 6e4 : -5e4;
    return p;
  };
  for (const MorphRule rule : {MorphRule::Manim, MorphRule::Topology}) {
    const Aligned here = align(one, two, rule), there = align(off(one), off(two), rule, {}, {}, {}, {}, {-5e4, 6e4});
    EXPECT_EQ(here.verbs, there.verbs);
    const std::vector<double> source = off(here.source), target = off(here.target);
    ASSERT_EQ(target.size(), there.target.size());
    for (std::size_t i = 0; i < target.size(); ++i) {
      EXPECT_NEAR(target[i], there.target[i], 1e-9);
      EXPECT_NEAR(source[i], there.source[i], 1e-9);
    }
  }
  EXPECT_NE(align(one, two, MorphRule::Manim).verbs, align(off(one), off(two), MorphRule::Manim).verbs);
}

TEST(Morph, ManimRuleVerbs) {
  const auto square = square_points(0, 0, 1);
  const std::vector<std::uint8_t> closed = {0, 3, 3, 3, 3, 4};
  // One square into two: the second meets a null subpath at the first's last point, and is its
  // own closed contour from the start. Read back from the points it would be four more curves of
  // the first square.
  const Aligned split = align(square, joined({square, square_points(5, 0, 1)}), MorphRule::Manim);
  EXPECT_EQ(split.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 3, 4, 0, 3, 3, 3, 3, 4}));
  EXPECT_EQ(moves_read_back(source_of(split)), 1);
  ASSERT_EQ(split.source.size(), 52u);
  for (std::size_t i = 26; i < split.source.size(); i += 2) {
    EXPECT_EQ(split.source[i], square[30]);
    EXPECT_EQ(split.source[i + 1], square[31]);
  }
  // A closed subpath paired with an open one is an open contour: no line is drawn back to its
  // start on the way.
  const Aligned opened =
      align(square, polyline_points({{0, 3}, {1, 3}, {2, 4}, {3, 3}, {4, 3}, {5, 4}}), MorphRule::Manim);
  EXPECT_EQ(opened.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 3, 3}));
  // Equal counts, which Manim takes as aligned: a contour starts wherever a subpath of either
  // shape does, as Manim's renderer finds them between the two ends.
  const Aligned eager =
      align(square, joined({polyline_points({{0, 3}, {1, 3}, {2, 4}}), polyline_points({{5, 3}, {6, 3}, {7, 4}})}),
            MorphRule::Manim);
  EXPECT_EQ(eager.verbs, (std::vector<std::uint8_t>{0, 3, 3, 0, 3, 3}));
  EXPECT_EQ(manim_layout(source_of(eager)), square);
  for (int k = 1; k < 64; ++k) EXPECT_EQ(moves_read_back(path_at(eager, k / 64.0)), 2);
  EXPECT_EQ(align(square, square, MorphRule::Manim).verbs, closed);
}

// A contour of the result is a subpath of every path of the morph, whatever order the contours
// come in and whichever way they are turned: two lines that share a point, at an end or on the
// way, do not become one bent line whose fill is a triangle. Nothing is put between them either.
TEST(MorphTopology, ContoursStaySeparateSubpaths) {
  // Reversed with the whole shape, the first line ends where the second starts.
  const auto corner =
      joined({square_points(0, 0, 2), polyline_points({{5, 0}, {6, 0}}), polyline_points({{5, 1}, {5, 0}})});
  ASSERT_EQ(moves(drawn(corner)), 3);
  const Aligned turned = align(square_points(0, 0, 2, true), corner, MorphRule::Topology);
  EXPECT_EQ(turned.verbs, (std::vector<std::uint8_t>{0, 3, 3, 3, 3, 4, 0, 3, 0, 3}));
  EXPECT_EQ(winding_at(target_of(turned), 5.25, 0.25), 0);
  EXPECT_NEAR(measure(target_of(turned)).length, measure(drawn(corner)).length, 1e-12);
  // In the source's order, a line follows the one it shares a point with.
  const auto source = joined({polyline_points({{0, -3}, {1, -3}}), polyline_points({{1.2, -3}, {1.2, -2}}),
                              polyline_points({{5, 2}, {6, 2}})});
  const auto target =
      joined({polyline_points({{0, 0}, {1, 0}}), polyline_points({{5, 5}, {6, 5}}), polyline_points({{1, 0}, {1, 1}})});
  ASSERT_EQ(moves(drawn(target)), 3);
  const Aligned ordered = align(source, target, MorphRule::Topology);
  EXPECT_EQ(ordered.verbs, kThreeLines);
  EXPECT_EQ(winding_at(target_of(ordered), 0.75, 0.25), 0);
  EXPECT_NEAR(measure(target_of(ordered)).length, measure(drawn(target)).length, 1e-12);
  // The second starts where the first ends in the source, and the first starts where the second
  // ends in the target: in either order the two would read back as one subpath at an end. They
  // are two contours, and nothing else is in the result: no point stands between them to be
  // stroked as a dot.
  const auto first = joined({polyline_points({{0, 0}, {1, 0}}), polyline_points({{5, 5}, {0, 0}})});
  const auto second = joined({polyline_points({{10, 5}, {13, 0}}), polyline_points({{10, 0}, {10, 5}})});
  ASSERT_EQ(moves(drawn(first)), 2);
  ASSERT_EQ(moves(drawn(second)), 2);
  const Aligned apart = align(first, second, MorphRule::Topology);
  EXPECT_EQ(apart.verbs, kTwoLines);
  ASSERT_EQ(apart.source.size(), 16u);
  EXPECT_EQ(moves_read_back(source_of(apart)) + moves_read_back(target_of(apart)), 3);  // one end reads back as one
  EXPECT_NEAR(measure(source_of(apart)).length, measure(drawn(first)).length, 1e-12);
  EXPECT_NEAR(measure(target_of(apart)).length, measure(drawn(second)).length, 1e-12);
  for (int k = 0; k <= 64; ++k) {
    const PathD at = path_at(apart, k / 64.0);
    const Spline spline = Spline::of(at);
    ASSERT_EQ(spline.subpaths().size(), 2u);
    for (const Curve& c : spline.curves()) EXPECT_GT(curve_length(c), 0.5) << "at t = " << k << "/64";
  }
}

// A contour that grows from a point passes other contours on its way. Far from the origin, where
// Manim's tolerance for equal points is a unit wide, a level line growing past the end of an
// upright one would read back as one bent subpath with it and fill a triangle. Under the verbs
// they are two lines at every progress, and nothing is filled.
TEST(MorphTopology, AGrowingContourJoinsNoOther) {
  const auto upright = polyline_points({{100000, 99990}, {100000, 100000}});
  const auto level = polyline_points({{100010, 100001}, {99990, 100001}});
  const Aligned out = align(upright, joined({upright, level}), MorphRule::Topology);
  EXPECT_EQ(out.verbs, kTwoLines);
  EXPECT_EQ(target_of(out), drawn(joined({upright, level})));
  int read_back_as_one = 0, filled_read_back = 0;
  for (int k = 0; k <= 64; ++k) {
    const PathD at = path_at(out, k / 64.0);
    ASSERT_EQ(Spline::of(at).subpaths().size(), 2u);
    // Read back, the path would be one bent line from the upright's start by its end to the
    // level line's end, filling the triangle of the three. As it is, nothing is filled there.
    const double x = (at.points[0] + at.points[6] + at.points[14]) / 3;
    const double y = (at.points[1] + at.points[7] + at.points[15]) / 3;
    EXPECT_EQ(winding_at(at, x, y), 0) << "at t = " << k << "/64";
    if (moves_read_back(at) != 1) continue;
    ++read_back_as_one;
    filled_read_back += winding_at(drawn(manim_layout(at)), x, y) != 0;
  }
  // The case is met: the two do come within the tolerance on the way.
  EXPECT_GT(read_back_as_one, 0);
  EXPECT_GT(filled_read_back, 0);
}

// An open contour is turned only with its whole shape. One whose lobes cancel has no net area
// and still fills: turned alone inside a square, its lobe and its hole would change places.
TEST(MorphTopology, OpenContoursTurnOnlyWithTheWholeShape) {
  const auto wave = polyline_points({{0, 0}, {1, 1}, {2, -1}, {3, 0}});
  const auto back = polyline_points({{3, 0}, {2, -1}, {1, 1}, {0, 0}});
  const auto target = joined({square_points(1.5, 0, 4), wave});
  const Aligned out = align(joined({square_points(1.5, 0, 4), back}), target, MorphRule::Topology);
  const PathD want = drawn(target), got = target_of(out);
  ASSERT_NE(winding_at(want, 0.9, 0.4) == 0, winding_at(want, 2.1, -0.4) == 0);  // one lobe fills, one is a hole
  EXPECT_EQ(winding_at(got, 0.9, 0.4) == 0, winding_at(want, 0.9, 0.4) == 0);
  EXPECT_EQ(winding_at(got, 2.1, -0.4) == 0, winding_at(want, 2.1, -0.4) == 0);
}

// Where two curves join within Manim's tolerance the renderer draws the second from the first's
// end and never sees its own start. Turning the shape round keeps that: what is drawn is the
// same curves, the other way.
TEST(MorphTopology, ReversalKeepsWhatIsDrawn) {
  const auto loose =
      joined({polyline_points({{100000, -1}, {100000, 0}}), polyline_points({{100000.5, 0}, {100000.5, 1}})});
  ASSERT_EQ(moves(drawn(loose)), 1);
  const auto target = joined({square_points(0, 0, 2), loose});
  const Aligned out = align(square_points(0, 0, 2, true), target, MorphRule::Topology);
  EXPECT_EQ(moves(target_of(out)), 2);
  EXPECT_NEAR(measure(target_of(out)).length, measure(drawn(target)).length, 1e-9);
  // The start the renderer discards is not a point of the result.
  for (std::size_t i = 0; i + 2 <= out.target.size(); i += 2)
    EXPECT_FALSE(out.target[i] == 100000.5 && out.target[i + 1] == 0);
  // A contour closed at the very edge of Manim's tolerance, which is relative to the later of two
  // points, would not be closed read the other way round. It is read once, and stays closed.
  const auto edge = polyline_points({{100000, 0}, {100010, 0}, {100005, 10}, {100001.000005, 0}});
  ASSERT_EQ(count(drawn(edge).verbs, Verb::Close), 1);
  const auto edge_turned = polyline_points({{100001.000005, 0}, {100005, 10}, {100010, 0}, {100000, 0}});
  ASSERT_EQ(count(drawn(edge_turned).verbs, Verb::Close), 0);
  const Aligned closed =
      align(square_points(0, 0, 2, true), joined({square_points(0, 0, 2), edge}), MorphRule::Topology);
  EXPECT_EQ(count(closed.verbs, Verb::Close), 2);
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

// C3 AD15: a path drawn under aligned verbs comes back in Manim's layout a curve per cubic, the
// pen as each curve's start and a close dropped; so the aligned source of every golden pair
// comes back a curve per Cubic verb, and no closing curve is added where manim_points adds one.
// A line or a quad comes back as manim_points gives it.
TEST(Morph, AlignedManimPointsIsTheResultsLayoutBack) {
  // A contour closed short of its start, then an open one.
  const PathD square{{0, 3, 3, 4, 0, 3}, {0, 0, 1, 0, 2, 0, 3, 0, 3, 1, 3, 2, 0, 0.5, 5, 5, 6, 5, 7, 5, 8, 5}};
  EXPECT_EQ(aligned_manim_points(square),
            (std::vector<double>{0, 0, 1, 0, 2, 0, 3, 0, 3, 0, 3, 1, 3, 2, 0, 0.5, 5, 5, 6, 5, 7, 5, 8, 5}));
  EXPECT_EQ(manim_points(square).size(), aligned_manim_points(square).size() + 8);  // the closing line
  const auto g = golden("v2_align.json");
  for (const auto& c : g["cases"].a) {
    SCOPED_TRACE(c["name"].s);
    const Aligned out = align(c["a"].numbers(), c["b"].numbers(), MorphRule::Manim);
    const std::vector<double> back = aligned_manim_points({out.verbs, out.source});
    ASSERT_EQ(back.size(), std::size_t(count(out.verbs, Verb::Cubic)) * 8);
    EXPECT_EQ(taken(out.verbs, back), out.source);  // every point the path holds, as it holds it
  }
  // A line and a quad (what a trim can expose) are raised as manim_points raises them.
  const PathD open{{0, 1, 2, 3}, {0, 0, 3, 0, 4, 1, 3, 3, 2, 3, 1, 3, 0, 3}};
  EXPECT_EQ(aligned_manim_points(open), manim_points(open));
  EXPECT_THROW(aligned_manim_points({{3}, {0, 0, 1, 1, 2, 2}}), std::invalid_argument);  // no pen
  EXPECT_THROW(aligned_manim_points({{1}, {0, 0}}), std::invalid_argument);              // no pen
  EXPECT_THROW(aligned_manim_points({{0, 9}, {0, 0}}), std::invalid_argument);           // no such verb
  EXPECT_THROW(aligned_manim_points({{0, 3}, {0, 0, 1, 1}}), std::invalid_argument);  // too few points
}

// ---- Curves that were cut into pieces ----

namespace {

/// Each curve of `p` cut into as many equal parts of its parameter as `cuts` says.
std::vector<double> cut_up(const std::vector<double>& p, const std::vector<std::uint32_t>& cuts) {
  std::vector<double> out;
  for (std::size_t k = 0; k < cuts.size(); ++k) {
    Curve c;
    c.degree = 3;
    std::copy_n(p.begin() + std::ptrdiff_t(8 * k), 8, c.p.begin());
    for (std::uint32_t j = 0; j < cuts[k]; ++j) {
      const Curve q = cuts[k] == 1 ? c : partial(c, double(j) / cuts[k], double(j + 1) / cuts[k]);
      out.insert(out.end(), q.p.begin(), q.p.end());
    }
  }
  return out;
}

/// A point of a path at a proportion of its curves, those before a cut counted where it has pieces.
std::array<double, 2> at(const PathD& path, const std::vector<std::uint32_t>& pieces, double a) {
  const Spline s = Spline::of(path, pieces);
  const CurvePos p = s.at_proportion(a);
  return curve_point(s.curves()[p.index], p.t);
}

}  // namespace

// Outlines cut into pieces are paired as the outlines they were cut from: at every proportion of the pairs, either end
// and a mixture lie where the uncut pair's do, and every cut of either side is a joint of the result.
// A width that goes as the place does is cut as the place is; a side given none has 1 at each point; and what comes out of a
// point, or goes into one, has the widths it has where it is a shape.
TEST(Morph, AStrokesWidthsGoWithItsPoints) {
  std::mt19937_64 rng(5);
  std::uniform_real_distribution<double> number(-3, 3);
  const auto shape = [&](int contours, int curves) {
    std::vector<double> out;
    for (int c = 0; c < contours; ++c) {
      double x = number(rng), y = number(rng);
      for (int k = 0; k < curves; ++k) {
        out.insert(out.end(), {x, y});
        for (int i = 0; i < 2; ++i) out.push_back(number(rng)), out.push_back(number(rng));
        out.insert(out.end(), {x = number(rng), y = number(rng)});
      }
    }
    return out;
  };
  const auto by = [](double x, double y) { return 20 + 2 * x - 3 * y; };
  const auto widths = [&](const std::vector<double>& p) {
    std::vector<double> out;
    for (std::size_t k = 0; k < p.size(); k += 2) out.push_back(by(p[k], p[k + 1]));
    return out;
  };
  for (const MorphRule rule : {MorphRule::Manim, MorphRule::Topology})
    for (int seed = 0; seed < 40; ++seed) {
      const auto from = shape(1, 1 + int(rng() % 6)), to = shape(1, 1 + int(rng() % 6));
      const Aligned plain = align(from, to, rule), both = align(from, to, rule, {}, {}, widths(from), widths(to)),
                    one = align(from, to, rule, {}, {}, {}, widths(to));
      EXPECT_TRUE(plain.source_widths.empty() && plain.target_widths.empty());
      for (const Aligned* a : {&both, &one}) {
        EXPECT_EQ(a->verbs, plain.verbs);
        EXPECT_EQ(a->source, plain.source);
        EXPECT_EQ(a->target, plain.target);
        ASSERT_EQ(a->source_widths.size() * 2, a->source.size());
        ASSERT_EQ(a->target_widths.size() * 2, a->target.size());
      }
      for (std::size_t k = 0; k < both.source_widths.size(); ++k) {
        EXPECT_NEAR(both.source_widths[k], by(both.source[2 * k], both.source[2 * k + 1]), 1e-9);
        EXPECT_NEAR(both.target_widths[k], by(both.target[2 * k], both.target[2 * k + 1]), 1e-9);
        EXPECT_EQ(one.source_widths[k], 1);
      }
      EXPECT_EQ(one.target_widths, both.target_widths);
    }
  const auto from = shape(1, 3), to = shape(2, 3);
  const Aligned a = align(from, to, MorphRule::Manim, {}, {}, widths(from), widths(to));
  std::size_t points = 0;
  for (std::size_t k = 0; k < a.source_widths.size(); ++k) {
    const bool point = k > 9;  // the second contour, which has no partner
    EXPECT_NEAR(a.source_widths[k], point ? a.target_widths[k] : by(a.source[2 * k], a.source[2 * k + 1]), 1e-9) << k;
    points += point;
  }
  EXPECT_EQ(points, 10u);
  EXPECT_THROW(align(from, to, MorphRule::Manim, {}, {}, std::vector<double>{1, 2}, {}), std::invalid_argument);
}

TEST(Morph, PairsTheCurvesBeforeACut) {
  const auto g = golden("v2_align.json");
  std::mt19937 rng(48);
  int cut_pairs = 0;
  for (std::size_t k = 0; k < 3 * g["cases"].a.size(); ++k) {
    const auto& c = g["cases"].a[k / 3];
    const std::size_t alone = k % 3;  // cut one side alone, or both
    SCOPED_TRACE(c["name"].s + ", " + std::to_string(alone));
    const std::vector<double> a = c["a"].numbers(), b = c["b"].numbers();
    const Aligned whole = align(a, b, MorphRule::Manim);
    EXPECT_TRUE(whole.pieces.empty());
    std::vector<std::uint32_t> ca(a.size() / 8, 1), cb(b.size() / 8, 1);
    for (std::size_t side = 0; side < 2; ++side)
      for (std::uint32_t& n : side ? cb : ca)
        if (alone == 2 || side == alone) n = 1 + rng() % 4;
    EXPECT_EQ(align(a, b, MorphRule::Manim, std::vector<std::uint32_t>(ca.size(), 1), {}), whole);
    const std::vector<double> pa = cut_up(a, ca), pb = cut_up(b, cb);
    const Aligned out = align(pa, pb, MorphRule::Manim, ca, cb);
    ASSERT_EQ(out.source.size(), out.target.size());
    ASSERT_EQ(out.pieces.empty(), std::max(ca.empty() ? 1 : *std::max_element(ca.begin(), ca.end()),
                                           cb.empty() ? 1 : *std::max_element(cb.begin(), cb.end())) == 1);
    if (out.pieces.empty()) continue;
    ++cut_pairs;
    ASSERT_EQ(int(out.pieces.size()), count(whole.verbs, Verb::Cubic));  // the pairs of the uncut shapes
    double size = 1;
    for (double v : a) size = std::max(size, std::fabs(v));
    for (double v : b) size = std::max(size, std::fabs(v));
    for (double t : {0.0, 0.3, 1.0})
      for (int k = 0; k <= 40; ++k) {
        // A shape that closes short of its start draws one more line, cut or not: the counts agree.
        const auto p = at(path_at(whole, t), {}, k / 40.0), q = at(path_at(out, t), out.pieces, k / 40.0);
        EXPECT_NEAR(p[0], q[0], 1e-9 * size) << "t " << t << ", proportion " << k / 40.0;
        EXPECT_NEAR(p[1], q[1], 1e-9 * size) << "t " << t << ", proportion " << k / 40.0;
      }
  }
  EXPECT_GT(cut_pairs, 5);
}

TEST(Morph, PiecesThatDoNotAddUpAreRefused) {
  const std::vector<double> line = {0, 0, 1, 0, 2, 0, 3, 0}, apart = {0, 0, 1, 0, 2, 0, 3, 0, 5, 0, 6, 0, 7, 0, 8, 0};
  const std::vector<std::uint32_t> two = {2}, none = {0, 1}, over = {2};
  EXPECT_THROW(align(line, line, MorphRule::Manim, two, {}), std::invalid_argument);
  EXPECT_THROW(align(line, line, MorphRule::Manim, {}, none), std::invalid_argument);
  EXPECT_THROW(align(apart, line, MorphRule::Manim, over, {}), std::invalid_argument);  // over a subpath's end
}

// The topology rule counts the same way: the pieces of the result add up to its curves, a pair begins where a curve an
// author drew does, and both ends keep their shapes.
TEST(Morph, TheTopologyRuleCountsPairsToo) {
  const std::vector<double> ring = square_points(0, 0, 2), other = square_points(4, 1, 1);
  std::vector<std::uint32_t> ca(ring.size() / 8, 3), cb(other.size() / 8, 2);
  const Aligned whole = align(ring, other, MorphRule::Topology);
  const Aligned out = align(cut_up(ring, ca), cut_up(other, cb), MorphRule::Topology, ca, cb);
  std::uint32_t sum = 0;
  for (std::uint32_t n : out.pieces) sum += n;
  EXPECT_EQ(int(sum), count(out.verbs, Verb::Cubic));
  EXPECT_EQ(int(out.pieces.size()), count(whole.verbs, Verb::Cubic));
  for (int k = 0; k <= 12; ++k) {
    const auto p = at(target_of(whole), {}, k / 12.0), q = at(target_of(out), out.pieces, k / 12.0);
    if (k % 3) continue;  // at the author's own corners; between them its cuts lie by length, not by parameter
    EXPECT_NEAR(p[0], q[0], 1e-9);
    EXPECT_NEAR(p[1], q[1], 1e-9);
  }
}
