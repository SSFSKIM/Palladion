// What a path carries at its points (Number, spline.h), and lines whose width varies (stroke.h).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include "geometry.h"
#include "palladion/curve/dash.h"
#include "palladion/curve/stroke.h"
#include "palladion/curve/trim.h"
#include "palladion/curve/warp.h"

using namespace palladion::curve;
using curve_test::nonzero_fill;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::uint8_t kM = 0, kL = 1, kQ = 2, kC = 3, kZ = 4;
constexpr std::uint8_t kBoth = bit(Number::Width) | bit(Number::Along);

// The numbers at a place, from the outside: the curve's own polynomials.
std::vector<double> at(const Spline& s, CurvePos p) {
  const Curve& c = s.curves()[p.index];
  std::vector<double> out;
  const int each = __builtin_popcount(s.carries());
  for (int d = 0; d < each; ++d) {
    std::vector<double> v;
    for (int k = 0; k <= c.degree; ++k) v.push_back(s.numbers(p.index)[k * each + d]);
    while (v.size() > 1) {
      for (std::size_t k = 0; k + 1 < v.size(); ++k) v[k] = (1 - p.t) * v[k] + p.t * v[k + 1];
      v.pop_back();
    }
    out.push_back(v[0]);
  }
  return out;
}

PathD wave() {
  PathD p{{kM, kC, kQ, kL, kM, kL, kL, kZ},
          {0, 0, 1, 2, 3, -1, 4, 0, 5, 1, 6, 0, 8, 1, 0, 5, 3, 5, 3, 8},
          bit(Number::Width),
          {.2, .5, 2, 1, 1.5, .3, 1, 1, 2, .5}};
  return with_distances(std::move(p));
}

// How far q lies outside the circles of a line's pen, less than 0 inside one.
double outside(Point q, const Path& path, const std::vector<float>& half, int steps = 400) {
  double best = 1e9;
  Point cur{}, start{};
  float r_cur = 0, r_start = 0;
  std::size_t k = 0;
  auto along = [&](const Point* c, const float* r, int n) {
    for (int i = 0; i <= steps; ++i) {
      const double t = double(i) / steps, u = 1 - t;
      double w[4] = {u, t, 0, 0};
      if (n == 3) w[0] = u * u, w[1] = 2 * u * t, w[2] = t * t;
      if (n == 4) w[0] = u * u * u, w[1] = 3 * u * u * t, w[2] = 3 * u * t * t, w[3] = t * t * t;
      double x = 0, y = 0, rr = 0;
      for (int j = 0; j < n; ++j) x += w[j] * c[j].x, y += w[j] * c[j].y, rr += w[j] * r[j];
      best = std::min(best, std::hypot(x - q.x, y - q.y) - rr);
    }
  };
  for (Verb v : path.verbs()) {
    if (v == Verb::Move) {
      cur = start = path.points()[k], r_cur = r_start = half[k], ++k;
      continue;
    }
    Point c[4] = {cur};
    float r[4] = {r_cur};
    const int n = v == Verb::Close ? 1 : verb_points(v);
    for (int j = 1; j <= n; ++j)
      if (v == Verb::Close) c[j] = start, r[j] = r_start;
      else c[j] = path.points()[k], r[j] = half[k], ++k;
    along(c, r, n + 1);
    cur = c[n], r_cur = r[n];
  }
  return best;
}

int winding(const Path& outline, Point q) {
  int w = 0;
  Point cur{}, start{};
  std::size_t k = 0;
  for (Verb v : outline.verbs()) {
    if (v == Verb::Move) {
      cur = start = outline.points()[k++];
      continue;
    }
    const Point to = v == Verb::Close ? start : outline.points()[k++];
    if ((cur.y > q.y) != (to.y > q.y)) {
      const double x = cur.x + (double(q.y) - cur.y) / (double(to.y) - cur.y) * (double(to.x) - cur.x);
      if (x > q.x) w += to.y > cur.y ? 1 : -1;
    }
    cur = to;
  }
  return w;
}

}  // namespace

TEST(Numbers, ACutLeavesThemWhereTheyWereOnTheCurve) {
  const PathD path = wave();
  const Spline whole = Spline::of(path);
  ASSERT_EQ(whole.size(), 6u);
  for (const auto& [a, b] : {std::pair{.07, .61}, std::pair{.4, .45}, std::pair{.55, 1.}, std::pair{0., .97}}) {
    const PathD part = trim(path, a, b, TrimMode::Proportion);
    ASSERT_EQ(part.carries, kBoth);
    ASSERT_EQ(part.numbers.size(), part.points.size());
    const Spline cut = Spline::of(part);
    const CurvePos from = whole.at_proportion(a), to = whole.at_proportion(b);
    for (std::uint32_t i = 0; i < cut.size(); ++i)
      for (double t : {0., .3, 1.}) {
        const std::uint32_t k = from.index + i;
        const double t0 = i == 0 ? from.t : 0, t1 = k == to.index ? to.t : 1;
        const CurvePos there{k, t0 + (t1 - t0) * t};
        const auto got = at(cut, {i, t}), want = at(whole, there);
        for (std::size_t d = 0; d < 2; ++d) EXPECT_NEAR(got[d], want[d], 1e-12) << a << " " << i << " " << t;
        EXPECT_NEAR(curve_point(cut.curves()[i], t)[0], curve_point(whole.curves()[k], there.t)[0], 1e-12);
      }
  }
}

TEST(Numbers, WithoutThemEveryPathIsAsItWas) {
  PathD with = wave(), without = with;
  without.carries = 0, without.numbers.clear();
  const auto same = [](const PathD& a, const PathD& b) { return a.verbs == b.verbs && a.points == b.points && b.numbers.empty() && !b.carries; };
  EXPECT_TRUE(same(trim(with, .1, .8, TrimMode::ArcLength), trim(without, .1, .8, TrimMode::ArcLength)));
  EXPECT_TRUE(same(dash(with, DashPattern{{1, .5}, .2}), dash(without, DashPattern{{1, .5}, .2})));
  const PointMap map = [](double x, double y) { return std::array{x + .2 * y * y, y - .1 * x * x}; };
  EXPECT_TRUE(same(warp(with, map, false), warp(without, map, false)));
}

TEST(Numbers, DistancesAlongAreTheCurvesOwn) {
  const PathD path = wave();
  const Spline s = Spline::of(path);
  const ArcLengths lengths(s);
  double before = 0;
  for (std::uint32_t i = 0; i < s.size(); ++i) {
    if (i == 3) before = lengths.cumulative[3];  // the second subpath starts from 0
    for (double t : {0., 1.}) EXPECT_NEAR(at(s, {i, t})[1], lengths.to(s, {i, t}) - before, 1e-12) << i;
    for (double t : {.25, .5, .75}) EXPECT_NEAR(at(s, {i, t})[1], lengths.to(s, {i, t}) - before, .06 * lengths.lengths[i]);
  }
  EXPECT_NEAR(at(s, {5, 1})[1], 6 + std::sqrt(18.), 1e-12);  // the closing line goes on
  EXPECT_NEAR(at(s, {5, 1})[0], 1, 1e-12);                   // and comes back to the start's width
}

TEST(Numbers, ADashThroughTheSeamGoesOnAlong) {
  PathD square = with_distances({{kM, kL, kL, kL, kL, kZ}, {0, 0, 1, 0, 1, 1, 0, 1, 0, 0}, bit(Number::Width), {1, 2, 3, 2, 1}});
  const PathD dashed = dash(square, DashPattern{{1, .5}, .75});  // paints across the start
  ASSERT_EQ(dashed.numbers.size(), dashed.points.size());
  const Spline s = Spline::of(dashed);
  for (std::uint32_t i = 0; i < s.size(); ++i) {
    const Curve& c = s.curves()[i];
    const auto a = at(s, {i, 0}), b = at(s, {i, 1});
    EXPECT_NEAR(b[1] - a[1], curve_length(c), 1e-12);
    if (i && s.curves()[i - 1].subpath == c.subpath) EXPECT_NEAR(at(s, {i - 1, 1})[1], a[1], 1e-12);
    // A width is that of the place on the square.
    const auto p = c.start();
    EXPECT_NEAR(a[0], 1 + p[0] + p[1], 1e-12);
  }
}

TEST(Numbers, AWarpBendsThePathAndNotWhatItCarries) {
  const PathD path = wave();
  const PathD bent = warp(path, [](double x, double y) { return std::array{x + .2 * y * y, y - .1 * x * x}; }, false);
  ASSERT_EQ(bent.numbers.size(), bent.points.size());
  const Spline a = Spline::of(path), b = Spline::of(bent);
  ASSERT_EQ(a.size(), b.size());
  for (std::uint32_t i = 0; i < a.size(); ++i)
    for (double t : {0., .4, 1.})
      for (std::size_t d = 0; d < 2; ++d) EXPECT_NEAR(at(a, {i, t})[d], at(b, {i, t})[d], 1e-12) << i;
}

TEST(Numbers, ThoseThatDoNotFitThePathAreRefused) {
  PathD p{{kM, kL}, {0, 0, 1, 0}, bit(Number::Width), {1}};
  EXPECT_THROW(Spline::of(p), std::invalid_argument);
  p.numbers = {1, NAN};
  EXPECT_THROW(Spline::of(p), std::invalid_argument);
  p.numbers = {1, 1}, p.carries = 8;
  EXPECT_THROW(Spline::of(p), std::invalid_argument);
}

// ------------------------------------------------------------------ lines whose width varies

TEST(WideStroke, ALineThatWidensIsAConeBetweenItsCircles) {
  Path p;
  p.move_to({0, 0}).line_to({10, 0});
  const std::vector<float> w{.25f, 1.f};  // of 8: circles of 1 and 4
  StrokeStyle s{8, Cap::Round, Join::Miter, 4, w};
  // Two sectors and two trapezia, with sin a = 3 / 10.
  const double a = std::asin(.3), c = std::cos(a);
  const double want = (kPi / 2 - a) * 1 + (kPi / 2 + a) * 16 + (1 + 4) * 10 * c;
  auto area = [&](const StrokeStyle& style) {
    const auto f = nonzero_fill(stroke(p, style, 1e-3f), -5, 5, 20480);
    EXPECT_TRUE(f.min_winding >= 0 || f.max_winding <= 0);
    return f.area;
  };
  EXPECT_NEAR(area(s), want, 5e-3);
  s.cap = Cap::Butt;  // the leaning sides, cut across at the ends
  EXPECT_NEAR(area(s), 10 * (1 + 4) / c, 5e-3);
}

TEST(WideStroke, OfOneWidthItIsTheOrdinaryStroke) {
  Path p;
  p.move_to({0, 0}).cubic_to({3, 6}, {7, -6}, {10, 0}).line_to({12, 4}).quad_to({15, 8}, {9, 9});
  for (Join j : {Join::Miter, Join::Round, Join::Bevel})
    for (Cap c : {Cap::Butt, Cap::Square, Cap::Round}) {
      StrokeStyle s{1.5f, c, j, 4};
      const double plain = nonzero_fill(stroke(p, s, 1e-3f), -8, 14, 1 << 14).area;
      const std::vector<float> w(p.points().size(), 1.f);
      s.widths = w;
      EXPECT_NEAR(nonzero_fill(stroke(p, s, 1e-3f), -8, 14, 1 << 14).area, plain, 4e-3);
    }
}

TEST(WideStroke, IsTheUnionOfItsPensCircles) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<float> place(0, 100), share(0, 1);
  constexpr float kTol = .05f;
  int wrong = 0, seen = 0;
  for (int n = 0; n < 300; ++n) {
    Path p;
    p.move_to({place(rng), place(rng)});
    for (int k = 0; k < 1 + n % 3; ++k) {
      if (n % 4 == 0) p.line_to({place(rng), place(rng)});
      else if (n % 4 == 1) p.quad_to({place(rng), place(rng)}, {place(rng), place(rng)});
      else p.cubic_to({place(rng), place(rng)}, {place(rng), place(rng)}, {place(rng), place(rng)});
    }
    if (n % 5 == 4) p.close();
    std::vector<float> w, half;
    for (std::size_t k = 0; k < p.points().size(); ++k) w.push_back(share(rng)), half.push_back(10 * w.back());
    const Path outline = stroke(p, StrokeStyle{20, Cap::Round, Join::Round, 4, w}, kTol);
    for (int i = 0; i < 400; ++i) {
      const Point q{place(rng) * 1.2f - 10, place(rng) * 1.2f - 10};
      double d = outside(q, p, half);
      if (std::fabs(d) < 2 * kTol) continue;
      ++seen;
      const int at = winding(outline, q);
      if ((at != 0) != (d < 0)) {
        d = outside(q, p, half, 100000);  // a thin line's circles stand far apart above
        if (std::fabs(d) < 2 * kTol || (at != 0) == (d < 0)) continue;
        if (++wrong < 12) ADD_FAILURE() << "path " << n << " at " << q.x << ", " << q.y << ": " << d << " outside, winding " << at;
      }
    }
  }
  EXPECT_GT(seen, 100000);
  EXPECT_EQ(wrong, 0) << "of " << seen;
}

TEST(WideStroke, AClosedLineWhoseWidthJumpsAtItsSeamHasEndsThere) {
  Path p;
  p.move_to({0, 0}).line_to({10, 0}).line_to({10, 10}).line_to({0, 0}).close();
  const std::vector<float> even{1, .5f, .5f, 1}, jump{1, .5f, .5f, .2f};
  EXPECT_EQ(std::ranges::count(stroke(p, StrokeStyle{2, Cap::Round, Join::Round, 4, even}, .01f).verbs(), Verb::Move), 2);
  EXPECT_EQ(std::ranges::count(stroke(p, StrokeStyle{2, Cap::Round, Join::Round, 4, jump}, .01f).verbs(), Verb::Move), 1);
}

TEST(WideStroke, WidthsThatDoNotFitAreRefused) {
  Path p;
  p.move_to({0, 0}).line_to({10, 0});
  for (const std::vector<float>& w : {std::vector<float>{1}, {1, -1}, {1, NAN}})
    EXPECT_THROW(stroke(p, StrokeStyle{2, Cap::Butt, Join::Miter, 4, w}, .1f), std::invalid_argument);
}
