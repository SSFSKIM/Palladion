// Curves that their sampling does not resolve (loose_curves.h): each is drawn from as many of its
// points as the sampling came to, never across a pole, and the frame says how far off the line may be;
// one with no finite point is drawn as nothing, and the frame says that.
#include "palladion/eval/loose_curves.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include "palladion/eval/plot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using V = S::PathVerb;

struct Curve {
  EvaluatedPath path;
  std::vector<double> params;
  /// The runs of its vertices that are joined, by index.
  std::vector<std::pair<std::size_t, std::size_t>> joined() const {
    std::vector<std::pair<std::size_t, std::size_t>> out;
    for (std::size_t k = 1; k < path.verbs.size(); ++k)
      if (path.verbs[k] == std::uint8_t(V::LineTo)) out.emplace_back(k - 1, k);
    return out;
  }
};
constexpr double kTolerance = 0x1p-13;  // of a frame 8 units high

template <class F>
Curve sampled(F f, double t0, double t1, double tolerance = kTolerance, CurveForm form = CurveForm::Lines) {
  Builder b;
  const E t = b.param(0);
  std::string error;
  const std::uint32_t outputs[2] = {t.id, f(t).id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  EXPECT_TRUE(p) << error;
  Curve out;
  out.path = sample_curve(*p, t0, t1, 0, {}, tolerance, &out.params, {}, form);
  EXPECT_EQ(out.params.size(), out.path.verbs.size());
  return out;
}

TEST(LooseCurves, AnOscillationFinerThanTheSamplingIsDrawnAcrossItsWholeHeight) {
  // Both are 0 at every multiple of 2^-20, so at every point of the bisections, on which alone each would be
  // a flat line; and at one share of every step they have one height, which is not theirs.
  for (const double f : {0x1p20, 0x1p21}) {
    const Curve c = sampled([&](E t) { return sin(t * (std::numbers::pi * f)); }, 0, 1);
    EXPECT_FALSE(c.path.complete);
    EXPECT_TRUE(c.path.drawable());
    EXPECT_LT(c.path.verbs.size(), 2 * 0x1p13 / 16 * 1.1);  // two to a strip of 16 tolerances
    double low = 0, high = 0;
    for (std::size_t k = 0; k < c.params.size(); ++k) {
      const double y = c.path.points[2 * k + 1];
      EXPECT_EQ(c.path.points[2 * k], c.params[k]);
      EXPECT_NEAR(y, std::sin(c.params[k] * std::numbers::pi * f), 1e-9);  // a point of the curve
      low = std::min(low, y), high = std::max(high, y);
    }
    EXPECT_GT(high - low, 1.99);
    EXPECT_GT(c.path.loose.bound, 0.99);  // the curve's height from a chord along its middle
    EXPECT_LT(c.path.loose.bound, 4);
    EXPECT_GT(c.path.loose.seen, 0.9);
    EXPECT_LE(c.path.loose.seen, c.path.loose.bound);
    EXPECT_EQ(c.path.loose.t0, 0);
    EXPECT_EQ(c.path.loose.t1, 1);
  }
}

TEST(LooseCurves, WhatIsDrawnCoversTheCurveWithFewVertices) {
  // The band an oscillation finer than a pixel fills, and what is left between its extremes where it
  // grows: any point of the curve is on the line, but for the last of its height that no sample met.
  const double w = 0x1p21 * std::numbers::pi;
  const Curve c = sampled([&](E t) { return sin(t * w) * t * t * 3.0; }, 0, 1);
  EXPECT_FALSE(c.path.complete);
  EXPECT_LT(c.path.verbs.size(), 2 * 0x1p13 / 16 * 1.1);
  double worst = 0;
  for (int i = 1; i < 2000; ++i) {
    const double t = std::fmod(i * std::numbers::phi, 1.0), y = std::sin(t * w) * t * t * 3;
    double nearest = 1e9;
    for (const auto& [a, b] : c.joined()) {
      const double ax = c.path.points[2 * a], ay = c.path.points[2 * a + 1];
      const double dx = c.path.points[2 * b] - ax, dy = c.path.points[2 * b + 1] - ay, l2 = dx * dx + dy * dy;
      const double u = l2 > 0 ? std::clamp(((t - ax) * dx + (y - ay) * dy) / l2, 0.0, 1.0) : 0;
      nearest = std::min(nearest, std::hypot(ax + u * dx - t, ay + u * dy - y));
    }
    worst = std::max(worst, nearest);
  }
  EXPECT_LT(worst, 0.05);
}

TEST(LooseCurves, OnlyThePartThatDoesNotResolveIsLoose) {
  // sin(1/t) oscillates without end at 0 alone: everywhere else it is drawn within the tolerance, and
  // what is said names the parameters about 0.
  const Curve c = sampled([](E t) { return sin(1.0 / t); }, -1, 1);
  EXPECT_FALSE(c.path.complete);
  EXPECT_LT(c.path.loose.t0, 0);
  EXPECT_GT(c.path.loose.t1, 0);
  EXPECT_LT(c.path.loose.t1 - c.path.loose.t0, 0.02);
  double worst = 0;
  for (const auto& [a, b] : c.joined()) {
    if (c.params[a] >= c.path.loose.t0 && c.params[b] <= c.path.loose.t1) continue;
    for (int i = 1; i < 8; ++i) {
      const double u = i / 8.0, t = c.params[a] + u * (c.params[b] - c.params[a]);
      worst = std::max(worst, std::abs(std::sin(1 / t) - std::lerp(c.path.points[2 * a + 1], c.path.points[2 * b + 1], u)) /
                                  std::hypot(1.0, (c.path.points[2 * b + 1] - c.path.points[2 * a + 1]) / (c.params[b] - c.params[a])));
    }
  }
  EXPECT_LE(worst, kTolerance);
}

TEST(LooseCurves, AStripThinnerThanTheToleranceIsDrawnByItsEnds) {
  // The same in cubics: what no cubic certifies lies so near 0 that the two farthest points of each side are
  // the curve there, to within the tolerance.
  const Curve c = sampled([](E t) { return sin(1.0 / t); }, -1, 1, kTolerance, CurveForm::Cubics);
  EXPECT_TRUE(c.path.complete) << c.path.loose.bound;
  double low = 1, high = -1, nearest = 1;
  for (std::size_t k = 0, at = 0; k < c.params.size(); ++k) {
    at += c.path.verbs[k] == std::uint8_t(V::CubicTo) ? 3 : 1;
    if (std::abs(c.params[k]) > kTolerance) continue;
    nearest = std::min(nearest, std::abs(c.params[k]));
    low = std::min(low, c.path.points[2 * at - 1]), high = std::max(high, c.path.points[2 * at - 1]);
  }
  EXPECT_LT(nearest, 0x1p-30);
  EXPECT_LT(low, -0.999);
  EXPECT_GT(high, 0.999);
  EXPECT_LT(c.path.verbs.size(), 1u << 18);
}

/// How far the curve is, at `looks` of its points, from what is drawn between the vertices on either side: at the same
/// parameter, or on a steep run at the nearest place, which is another.
template <class F>
double strays(const Curve& c, F y, std::size_t looks) {
  double worst = 0;
  std::size_t k = 1;
  std::vector<std::size_t> at(c.params.size());  // each vertex's own point
  for (std::size_t i = 0, end = 0; i < at.size(); ++i)
    at[i] = (end += c.path.verbs[i] == std::uint8_t(V::CubicTo) ? 3 : 1) - 1;
  for (std::size_t i = 0; i <= looks; ++i) {
    const double t = std::lerp(c.params.front(), c.params.back(), double(i) / double(looks));
    while (k + 1 < c.params.size() && (c.params[k] < t) == (c.params.front() < c.params.back())) ++k;
    if (c.path.verbs[k] == std::uint8_t(V::MoveTo)) continue;
    const std::size_t a = at[k - 1], b = at[k];
    const auto drawn = [&](double u) {  // and its derivative
      std::array<std::array<double, 2>, 2> r;
      for (int d = 0; d < 2; ++d) {
        const auto p = [&](std::size_t v) { return c.path.points[2 * v + std::size_t(d)]; };
        const double w = 1 - u;
        if (b - a == 3)
          r[d] = {w * w * w * p(a) + 3 * w * w * u * p(a + 1) + 3 * w * u * u * p(a + 2) + u * u * u * p(b),
                  3 * (w * w * (p(a + 1) - p(a)) + 2 * w * u * (p(a + 2) - p(a + 1)) + u * u * (p(b) - p(a + 2)))};
        else
          r[d] = {w * p(a) + u * p(b), p(b) - p(a)};
      }
      return r;
    };
    double off = std::numeric_limits<double>::infinity();
    double u = std::clamp((t - c.params[k - 1]) / (c.params[k] - c.params[k - 1]), 0.0, 1.0);
    for (int step = 0; step < 6; ++step) {
      const auto [x, h] = drawn(u);
      const double ex = t - x[0], ey = y(t) - h[0];
      off = std::min(off, std::hypot(ex, ey));
      u = std::clamp(u + (ex * x[1] + ey * h[1]) / (x[1] * x[1] + h[1] * h[1]), 0.0, 1.0);
    }
    worst = std::max(worst, off);
  }
  return worst;
}

TEST(LooseCurves, ATableOfNoiseIsDrawnThroughItsSamples) {
  // Thousands of samples at random, whose corners are where the table has them: read along the parameter or
  // backwards and at another speed; times a smooth function; and the sum of two tables.
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> at(-1, 1);
  for (const std::uint32_t count : {3000u, 6000u, 20000u}) {
    const auto noise = [&](std::uint32_t n, double lo, double hi) {
      SampledTable t{lo, hi, 1, {}};
      for (std::uint32_t k = 0; k < n; ++k) t.values.push_back(at(rng));
      return std::make_shared<const SampledTable>(std::move(t));
    };
    const auto one = noise(count, -6, 6), other = noise(777, -5, 3);
    const auto value = [](const SampledTable& t, double x) {
      const double s = std::clamp((x - t.domain_min) / (t.domain_max - t.domain_min), 0.0, 1.0) * (t.count() - 1);
      const std::size_t k = std::min(std::size_t(s), std::size_t(t.count() - 2));
      return std::lerp(t.values[k], t.values[k + 1], s - double(k));
    };
    const Curve plain = sampled([&](E t) { return t.b->sampled(one, 0, t); }, -6, 6, kTolerance, CurveForm::Cubics);
    EXPECT_TRUE(plain.path.complete) << count << ": " << plain.path.loose.bound;
    EXPECT_LE(plain.path.verbs.size(), count);
    EXPECT_LT(strays(plain, [&](double t) { return value(*one, t); }, 100000), kTolerance) << count;

    const Curve back = sampled([&](E t) { return t.b->sampled(one, 0, 1.0 - t * 2.0); }, 3, -2, kTolerance, CurveForm::Cubics);
    EXPECT_TRUE(back.path.complete) << count << ": " << back.path.loose.bound;
    EXPECT_LE(back.path.verbs.size(), count);
    EXPECT_LT(strays(back, [&](double t) { return value(*one, 1 - 2 * t); }, 100000), kTolerance) << count;

    const Curve shaped = sampled([&](E t) { return t.b->sampled(one, 0, t) * sin(t * 3.0) + t.b->sampled(other, 1, t); }, -6, 6,
                                 kTolerance, CurveForm::Cubics);
    EXPECT_TRUE(shaped.path.complete) << count << ": " << shaped.path.loose.bound;
    EXPECT_LT(strays(shaped, [&](double t) { return value(*one, t) * std::sin(3 * t) + value(*other, t); }, 100000), 1.01 * kTolerance);
  }
}

TEST(LooseCurves, ASmoothTableTakesNoVertexForEachOfItsSamples) {
  SampledTable t{-6, 6, 1, {}};
  for (int k = 0; k <= 50000; ++k) t.values.push_back(std::sin(12.0 * k / 50000 - 6));
  const auto table = std::make_shared<const SampledTable>(std::move(t));
  const Curve c = sampled([&](E x) { return x.b->sampled(table, 0, x); }, -6, 6, kTolerance, CurveForm::Cubics);
  EXPECT_TRUE(c.path.complete);
  EXPECT_LT(c.path.verbs.size(), 2000u);
  EXPECT_LT(strays(c, [](double x) { return std::sin(x); }, 100000), 1.01 * kTolerance);
}

TEST(LooseCurves, ThousandsOfCornersAndAnOperationWithoutHigherOrdersAreResolved) {
  const auto corners = [](E t) { return abs(sin(t * 1000.0)); };
  const auto turns = [](E t) { return t.b->op(ExprOp::Atan2, sin(t * 300.0), cos(t * 300.0) + 1.5); };
  const Curve a = sampled(corners, -6, 6, kTolerance, CurveForm::Cubics), b = sampled(turns, -6, 6, kTolerance, CurveForm::Cubics);
  EXPECT_TRUE(a.path.complete) << a.path.loose.bound;
  EXPECT_LT(strays(a, [](double t) { return std::abs(std::sin(1000 * t)); }, 100000), 1.01 * kTolerance);
  EXPECT_TRUE(b.path.complete) << b.path.loose.bound;
  EXPECT_LT(strays(b, [](double t) { return std::atan2(std::sin(300 * t), 1.5 + std::cos(300 * t)); }, 100000), 1.01 * kTolerance);
}

TEST(LooseCurves, AShortRangeThatRunsFarIsSaid) {
  // Round a circle without end as t goes to 0: what is drawn of the last turns is chords across it, in a
  // range of parameters that is next to nothing.
  Builder b;
  const E t = b.param(0);
  std::string error;
  const std::uint32_t outputs[2] = {cos(1.0 / t).id, sin(1.0 / t).id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  ASSERT_TRUE(p) << error;
  for (const CurveForm form : {CurveForm::Lines, CurveForm::Cubics}) {
    const EvaluatedPath path = sample_curve(*p, 0, 1, 0, {}, kTolerance, nullptr, {}, form);
    EXPECT_FALSE(path.complete);
    EXPECT_GT(path.loose.bound, 0.5);
    EXPECT_GT(path.loose.seen, 0.5);
    EXPECT_LT(path.loose.t1, 0.02);
  }
}

TEST(LooseCurves, ALogarithmsPoleIsNothingToSay) {
  // It goes down without end at one parameter, beside which every frame would be said to be off by any
  // distance: as at any other pole, what is left out there is narrower than a break.
  for (const CurveForm form : {CurveForm::Lines, CurveForm::Cubics}) {
    const Curve curves[] = {sampled([](E t) { return log(abs(t)); }, -7, 7, kTolerance, form),
                            sampled([](E t) { return log(abs(t - 0.3)); }, -7, 7, kTolerance, form),
                            sampled([](E t) { return log(sqrt(t * t)); }, -3, 3, kTolerance, form),
                            sampled([](E t) { return log(t); }, 0, 7, kTolerance, form)};
    for (const Curve& c : curves) {
      EXPECT_TRUE(c.path.complete) << c.path.loose.bound << " over " << c.path.loose.t0 << " to " << c.path.loose.t1;
      EXPECT_LT(*std::ranges::min_element(c.path.points), -20);
    }
  }
}

TEST(LooseCurves, NoPoleIsEverDrawnAcross) {
  // From poles that stand 20 points of the sampling apart to 40 of them between two points.
  for (const double f : {2e4, 3e5, 1e7}) {
    const Curve c = sampled([&](E t) { return t.b->op(ExprOp::Tan, t * f); }, -1, 1);
    EXPECT_FALSE(c.path.complete) << f;  // at 2e4 for its poles' sides, which are left out where they are high
    std::size_t poles = 0;
    for (const auto& [a, b] : c.joined()) {
      const auto turns = [&](double t) { return std::floor(t * f / std::numbers::pi + 0.5); };
      poles += turns(c.params[a]) != turns(c.params[b]);
    }
    EXPECT_EQ(poles, 0u) << f;
    EXPECT_EQ(c.path.joined(), f < 1e7) << f;  // where every two points have one between them, no line is the graph
    EXPECT_TRUE(std::isinf(c.path.loose.bound)) << f;
  }
}

TEST(LooseCurves, AStaircaseOfAnyFinenessIsDrawn) {
  // More steps than the search for breaks tells apart to their last digit: each still stands on its own
  // while a gap between two is seen by nobody, and beyond that they are drawn as the slope they make.
  for (const double steps : {2048.0, 3000.0, 1e5, 1e7}) {
    const Curve c = sampled([&](E t) { return floor(t * steps) / steps; }, 0, 1);
    EXPECT_TRUE(c.path.drawable()) << steps;
    double worst = 0, from = 1, to = 0, gap = 0;
    for (std::size_t k = 0; k < c.params.size(); ++k) {
      worst = std::max(worst, std::abs(c.path.points[2 * k + 1] - std::floor(c.params[k] * steps) / steps));
      if (k > 0) gap = std::max(gap, c.params[k] - c.params[k - 1]);
      from = std::min(from, c.params[k]), to = std::max(to, c.params[k]);
    }
    EXPECT_EQ(worst, 0) << steps;
    EXPECT_LE(from, 0x1p-14) << steps;
    EXPECT_GE(to, 1 - 0x1p-14) << steps;
    EXPECT_LT(gap, 0x1p-10) << steps;
    if (!c.path.complete) EXPECT_LE(c.path.loose.bound, 2 / steps + 0x1p-13) << steps;
    EXPECT_LT(c.path.verbs.size(), 1u << 19) << steps;
  }
}

TEST(LooseCurves, ABreakLeftWiderThanTheToleranceIsSaid) {
  // 3000 steps: the search ends with each found but left out over 2^-16 or so of the range. At a
  // tolerance finer than that the gaps show, and the path says how wide they are.
  const auto steps = [](E t) { return floor(t * 3000.0) / 3000.0; };
  const Curve close = sampled(steps, 0, 1, 0x1p-24), far = sampled(steps, 0, 1, 0x1p-12);
  EXPECT_TRUE(far.path.complete);
  EXPECT_FALSE(close.path.complete);
  double gap = 0;
  for (std::size_t k = 1; k < close.params.size(); ++k)
    if (close.path.verbs[k] == std::uint8_t(V::MoveTo)) gap = std::max(gap, close.params[k] - close.params[k - 1]);
  EXPECT_GT(gap, 0x1p-24);
  EXPECT_GE(close.path.loose.bound, gap);
  EXPECT_LE(close.path.loose.bound, 2 * gap);
}

TEST(LooseCurves, ACurveWithNoFinitePointHasNothingToDraw) {
  // One overflows; the other has no value anywhere, which its intervals cannot tell.
  const auto undefined = [](E t) { return sqrt(t * 0x1p20 - t * 0x1p20 - 1e-3); };
  for (const Curve& c : {sampled([](E t) { return no_finite_point(t); }, 0, 1), sampled(undefined, 0, 1)}) {
    EXPECT_FALSE(c.path.complete);
    EXPECT_TRUE(c.path.verbs.empty());
  }
}

/// A scene of `frames` frames with one curve drawn as `make(s, t)` says, magnified from 1 to 40 times.
struct Shown {
  Package s;
  std::uint32_t plot = 0;
  std::unique_ptr<Built> built;
  template <class F>
  explicit Shown(F make, std::int64_t frames = 12) {
    const auto iv = s.frames(frames);
    s.t().root = s.seq({iv});
    plot = s.curve(0, s.b.param(0), make(s, s.b.param(0)), 0, 1);
    s.tween(plot, P::Scale, iv, constant({1, 1, 1}), constant({40, 40, 1}));
    s.tween(plot, P::TrimEnd, iv, constant({0.5}), constant({1}));
    built = build(s);
  }
};
E fast(Package& s, E t) { return sin(t * std::ldexp(std::numbers::pi, 20) + s.b.time()); }

TEST(LooseCurves, TheFrameIsDrawnAndSaysSoOnceWithTheCurveItsLineAndHowFar) {
  Shown x(fast);
  ASSERT_TRUE(x.built);
  auto e = evaluator(*x.built);
  ASSERT_TRUE(e);
  for (const std::uint32_t steps : {1u, 8u}) {
    ir::Diagnostics d;
    EXPECT_TRUE(e->snapshot(3, {steps}, d)) << messages(d);
    ASSERT_EQ(d.items().size(), 1u) << messages(d);
    const ir::Diagnostic& said = d.items()[0];
    EXPECT_EQ(said.code->code, "PLOT_APPROXIMATE");
    EXPECT_EQ(said.code->severity, ir::Severity::Warning);
    EXPECT_EQ(said.file, "scene.py");
    EXPECT_EQ(said.line, 10 + x.plot);
    EXPECT_NE(said.message.find("ParametricCurve"), std::string::npos) << said.message;
    EXPECT_NE(said.message.find("frame 3"), std::string::npos) << said.message;
    EXPECT_NE(said.message.find("in a picture of 1080 lines"), std::string::npos) << said.message;
    // At 8 units a frame and a magnification of 1 to 40, the oscillation is 270 px high or more.
    ASSERT_TRUE(said.measured);
    EXPECT_GT(*said.measured, 270);
    EXPECT_EQ(said.time_start, e->grid().frame_start(3));
    EXPECT_EQ(said.time_end, e->grid().frame_start(4));
  }
}

TEST(LooseCurves, AFrameAloneIsTheFilms) {
  // Every frame of a curve that no frame resolves, magnified across octaves and uncovered, from one
  // evaluator in order, from another backwards, and each from one of its own: the same bytes, and the same
  // is said.
  Shown x(fast);
  ASSERT_TRUE(x.built);
  auto forward = evaluator(*x.built), back = evaluator(*x.built);
  ASSERT_TRUE(forward && back);
  std::vector<std::vector<std::uint8_t>> bytes(12);
  std::vector<std::string> said(12);
  for (std::int64_t f = 0; f < 12; ++f) {
    ir::Diagnostics d;
    auto b = forward->snapshot(f, {2}, d);
    ASSERT_TRUE(b) << messages(d);
    bytes[f] = *b, said[f] = messages(d);
  }
  for (std::int64_t f = 11; f >= 0; --f) {
    ir::Diagnostics d, own;
    EXPECT_EQ(back->snapshot(f, {2}, d), bytes[f]) << f;
    EXPECT_EQ(messages(d), said[f]) << f;
    auto alone = evaluator(*x.built);
    EXPECT_EQ(alone->snapshot(f, {2}, own), bytes[f]) << f;
    EXPECT_EQ(messages(own), said[f]) << f;
  }
}

TEST(LooseCurves, OverManyFramesACurveIsSaidOnceWithItsRunsOfFrames) {
  // Drawn at frames 0 to 2 and 6 to 8, hidden between. The report over the film is one finding that names
  // both runs; over a part of it, that part's.
  Package s;
  const auto a = s.frames(3), hidden = s.frames(3), b = s.frames(3);
  s.t().root = s.seq({a, hidden, b});
  const auto plot = s.curve(0, s.b.param(0), fast(s, s.b.param(0)), 0, 1);
  s.tween(plot, P::Opacity, hidden, constant({0}), constant({0}));
  s.tween(plot, P::Opacity, b, constant({1}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  LooseCurves loose, backwards;
  for (std::int64_t f = 0; f < 9; ++f) {
    ir::Diagnostics d;
    EXPECT_TRUE(e->snapshot(f, {1}, d, &loose)) << messages(d);
    EXPECT_TRUE(e->snapshot(8 - f, {1}, d, &backwards));
    EXPECT_TRUE(d.items().empty()) << messages(d);  // the caller's to say
  }
  const auto& composition = *built->container->package()->composition();
  const auto report = [&](const LooseCurves& x, std::int64_t from, std::int64_t to) {
    ir::Diagnostics d;
    x.report(composition, e->grid(), d, from, to);
    return messages(d);
  };
  const std::string film = report(loose, 0, 9);
  EXPECT_EQ(std::count(film.begin(), film.end(), '\n'), 1) << film;
  EXPECT_NE(film.find("frames 0 to 2, 6 to 8"), std::string::npos) << film;
  EXPECT_EQ(film, report(backwards, 0, 9));
  EXPECT_NE(report(loose, 2, 5).find("frame 2"), std::string::npos) << report(loose, 2, 5);
  EXPECT_EQ(report(loose, 3, 6), "");
}

TEST(LooseCurves, WhatNobodyCanSeeIsNotSaid) {
  // An oscillation finer than its sampling and a twentieth of a pixel high.
  Package s;
  s.t().root = s.frames(1);
  s.curve(0, s.b.param(0), sin(s.b.param(0) * std::ldexp(std::numbers::pi, 23)) * 2e-4, 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_FALSE(e->evaluate(0).nodes[1].geometry.path->complete);
  ir::Diagnostics d;
  EXPECT_TRUE(e->snapshot(0, {1}, d));
  EXPECT_EQ(messages(d), "");
}

TEST(LooseCurves, NoneOfItShownIsNothingToSay) {
  // A reveal at its start, whole and dashed; and dashes once it has begun.
  for (const bool dashed : {false, true})
    for (const double shown : {0.0, 0.5}) {
      Package s;
      s.t().root = s.frames(1);
      const auto plot = s.curve(0, s.b.param(0), fast(s, s.b.param(0)), 0, 1);
      s.base(plot, P::TrimEnd, constant({shown}));
      if (dashed) {
        S::Path2DT& p = *s.pkg->composition->nodes[plot]->kind.AsPath2D();
        p.dash = std::make_unique<S::DashT>();
        p.dash->pattern = {0.5, 0.25};
      }
      auto built = build(s);
      ASSERT_TRUE(built);
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      ir::Diagnostics d;
      EXPECT_TRUE(e->snapshot(0, {1}, d)) << dashed << shown << messages(d);
      EXPECT_EQ(messages(d).empty(), shown == 0) << dashed << shown << messages(d);
    }
}

TEST(LooseCurves, ARefusedFrameSaysNothingOfItsLooseCurves) {
  Package s;
  s.t().root = s.frames(1);
  s.curve(0, s.b.param(0), fast(s, s.b.param(0)), 0, 1);
  const auto refused = s.curve(0, s.b.param(0), s.b.param(0), 0, 1);
  s.overdash(refused);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  ir::Diagnostics d;
  EXPECT_FALSE(e->snapshot(0, {1}, d));
  ASSERT_EQ(d.items().size(), 1u) << messages(d);  // the other curve's warning is for a frame that is drawn
  EXPECT_EQ(d.items()[0].code->code, "PLOT_UNRESOLVED");
  EXPECT_EQ(d.items()[0].line, 10 + refused);
  EXPECT_NE(d.items()[0].message.find("2^20 dashes"), std::string::npos) << messages(d);
}

/// The slope of a secant through sin(1) and a point h beside it, h(frame) = frame - `at`: at that frame
/// it is 0 / 0, so the line has no point there.
E secant(Package& s, E x, double at) {
  const E h = floor(s.b.time() * 60.0 + 0.5) - at;
  return (sin(h + 1.0) - std::sin(1.0)) / h * (x - 1.0) + std::sin(1.0);
}

TEST(LooseCurves, ACurveWithNoPointAtAnInstantIsNothingThereAndSaidOnce) {
  // A secant whose step passes 0 at frame 4; the logarithm of what is never positive, in every frame; and
  // both read by a node that stands at a corner of their boxes, under a trim, dashed, and under a warp.
  for (const int variant : {0, 1, 2, 3}) {
    Package s;
    const auto iv = s.frames(9);
    s.t().root = iv;
    const E x = s.b.param(0);
    const auto line = s.curve(0, x, secant(s, x, 4), 0, 1), none = s.curve(0, x, log(-1.0 - x * x), 0, 1);
    for (const auto n : {line, none}) {
      if (variant == 1) s.tween(n, P::TrimEnd, iv, constant({0.25}), constant({0.75}));
      if (variant == 2) {
        S::Path2DT& p = *s.pkg->composition->nodes[n]->kind.AsPath2D();
        p.dash = std::make_unique<S::DashT>();
        p.dash->pattern = {0.1, 0.05};
      }
      if (variant == 3) {
        S::WarpClipT w;
        w.map = std::make_unique<S::ExprRefT>();
        const E wx = s.b.param(1) + s.b.param(0) * s.b.param(2), wy = s.b.param(2);
        w.map->outputs = {wx.id, wy.id};
        S::ClipContentUnion u;
        u.Set(std::move(w));
        s.clip(n, P::Geometry, iv, std::move(u));
      }
    }
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    LooseCurves loose;
    ir::Diagnostics d;
    for (std::int64_t f = 0; f < 9; ++f) {
      EXPECT_TRUE(e->snapshot(f, {1}, d, &loose)) << variant << " frame " << f << ": " << messages(d);
      const EvaluatedScene at = e->evaluate(e->grid().frame_start(f));
      // A warp captures the line it starts from, as it is at the clip's start.
      EXPECT_EQ(at.nodes[line].geometry.path->joined(), f != 4 || variant == 3) << variant << " frame " << f;
      EXPECT_FALSE(at.nodes[none].geometry.path->joined()) << variant << " frame " << f;
    }
    EXPECT_EQ(messages(d), "");
    loose.report(*built->container->package()->composition(), e->grid(), d);
    ASSERT_EQ(d.items().size(), variant == 3 ? 1u : 2u) << variant << ": " << messages(d);
    if (variant != 3) {
      EXPECT_EQ(d.items()[0].code->code, "PLOT_EMPTY");
      EXPECT_EQ(d.items()[0].line, 10 + line);
      EXPECT_NE(d.items()[0].message.find("has no point at frame 4, so nothing of it is drawn there"), std::string::npos)
          << messages(d);
    }
    const ir::Diagnostic& film = d.items()[variant == 3 ? 0 : 1];
    EXPECT_EQ(film.code->code, "PLOT_EMPTY");
    EXPECT_EQ(film.code->severity, ir::Severity::Warning);
    EXPECT_EQ(film.line, 10 + none);
    EXPECT_NE(film.message.find("has no point at frames 0 to 8, so nothing of it is drawn there"), std::string::npos)
        << messages(d);
  }
}

TEST(LooseCurves, ARangeOfOneParameterIsNothingToSay) {
  Package s;
  s.t().root = s.frames(1);
  s.curve(0, s.b.param(0), s.b.param(0), 1, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  ir::Diagnostics d;
  EXPECT_TRUE(e->snapshot(0, {1}, d));
  EXPECT_EQ(messages(d), "");
}

TEST(LooseCurves, OneOfASwitchsCurvesIsSaidWhereItIsTheOnePicked) {
  // Three curves of one switch, picked in turn and one again: a resolved one, one that is not, and one with
  // no point. Each is said for its frames alone, and drawn as it is by itself.
  const std::vector<double> picks = {2, 1, 1, 2, 3, 3, 0, 2, 1};
  const auto source = [](Package& s, int k) {
    const E x = s.b.param(0), drift = s.b.time() * 0.5;
    S::ParametricCurveT c;
    const E y = k == 1 ? sin(x * 3.0 + drift) : k == 2 ? fast(s, x) : log(-1.0 - x * x + drift * 0.0);
    c.x = x.id, c.y = y.id, c.t_min = 0, c.t_max = 1;
    S::PathSourceUnion u;
    u.Set(std::move(c));
    return u;
  };
  const auto film = [&](int alone) {  // the switch, or one of its curves by itself
    Package s;
    if (alone) {
      s.t().root = s.frames(9);
      s.path2d(0, source(s, alone), "ParametricCurve");
      return build(s);
    }
    std::vector<S::PathSourceUnion> k;
    for (int i = 1; i <= 3; ++i) k.push_back(source(s, i));
    const auto n = s.path_switch(0, std::move(k));
    std::vector<std::uint32_t> parts;
    for (const double pick : picks) {
      parts.push_back(s.frames(0));
      s.tween(n, P::Choice, parts.back(), from_current(), constant({pick}));
      parts.push_back(s.frames(1));
    }
    s.t().root = s.seq(parts);
    return build(s);
  };
  const auto together = film(0);
  ASSERT_TRUE(together);
  auto e = evaluator(*together);
  ASSERT_TRUE(e);
  std::vector<std::unique_ptr<Built>> own;
  std::vector<SceneEvaluator> by;
  for (int k = 1; k <= 3; ++k) {
    own.push_back(film(k));
    ASSERT_TRUE(own.back());
    auto one = evaluator(*own.back());
    ASSERT_TRUE(one);
    by.push_back(std::move(*one));
  }
  LooseCurves loose;
  ir::Diagnostics d;
  for (std::int64_t f = 0; f < 9; ++f) {
    EXPECT_TRUE(e->snapshot(f, {1}, d, &loose)) << f << ": " << messages(d);
    const std::int64_t t = e->grid().frame_start(f);
    const EvaluatedScene at = e->evaluate(t);
    if (picks[std::size_t(f)] == 0) continue;
    const EvaluatedScene want = by[std::size_t(picks[std::size_t(f)]) - 1].evaluate(t);
    EXPECT_EQ(at.nodes[1].geometry.path->points, want.nodes[1].geometry.path->points) << f;
    EXPECT_EQ(at.nodes[1].geometry.path->loose, want.nodes[1].geometry.path->loose) << f;
  }
  EXPECT_EQ(messages(d), "");
  loose.report(*together->container->package()->composition(), e->grid(), d);
  ASSERT_EQ(d.items().size(), 2u) << messages(d);
  EXPECT_EQ(d.items()[0].code->code, "PLOT_EMPTY");
  EXPECT_NE(d.items()[0].message.find("frames 4 to 5,"), std::string::npos) << messages(d);
  EXPECT_EQ(d.items()[1].code->code, "PLOT_APPROXIMATE");
  EXPECT_NE(d.items()[1].message.find("frames 0, 3, 7"), std::string::npos) << messages(d);
}

}  // namespace
}  // namespace palladion::eval::test
