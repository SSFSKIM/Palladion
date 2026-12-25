// The plot-break helper (K1.b): tan x, 1/x and floor x come apart at their
// discontinuities and nowhere else; a continuous function is one piece; a function
// undefined on part of its range is drawn where it is defined.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "palladion/eval/plot.h"

namespace palladion::eval {
namespace {

constexpr double kPi = std::numbers::pi;

PlotBreaks breaks(const std::function<E(Builder&, E)>& f, double t0, double t1) {
  Builder b;
  const E x = b.param(0);
  const E y = f(b, x);
  std::string error;
  const std::uint32_t outputs[2] = {x.id, y.id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  EXPECT_TRUE(p) << error;
  const Interval params[1] = {};
  return plot_breaks(*p, t0, t1, Box{Interval::point(0), params});
}

/// The pieces' inner ends sit within `tolerance` of the discontinuities `at`, in
/// order, so none lies inside a piece; the function is finite all along each piece.
void expect_breaks_at(const PlotBreaks& r, double t0, double t1, const std::vector<double>& at,
                      const std::function<double(double)>& f, double tolerance) {
  ASSERT_FALSE(r.truncated);
  ASSERT_EQ(r.pieces.size(), at.size() + 1);
  EXPECT_EQ(r.pieces.front().t0, t0);
  EXPECT_EQ(r.pieces.back().t1, t1);
  for (std::size_t i = 0; i < at.size(); ++i) {
    EXPECT_LE(r.pieces[i].t1, at[i]);
    EXPECT_GE(r.pieces[i + 1].t0, at[i]);
    EXPECT_LT(at[i] - r.pieces[i].t1, tolerance);
    EXPECT_LT(r.pieces[i + 1].t0 - at[i], tolerance);
  }
  for (const PlotPiece& p : r.pieces) {
    const int n = 4096;
    for (int i = 0; i <= n; ++i) {
      const double x = p.t0 + (p.t1 - p.t0) * i / n;
      EXPECT_TRUE(std::isfinite(f(x))) << x;
    }
  }
}

TEST(PlotBreaks, TanBreaksAtItsPoles) {
  const auto r = breaks([](Builder&, E x) { return tan(x); }, -kPi, kPi);
  expect_breaks_at(r, -kPi, kPi, {-kPi / 2, kPi / 2}, [](double x) { return std::tan(x); }, 1e-6);
}

TEST(PlotBreaks, ReciprocalBreaksAtZero) {
  const auto r = breaks([](Builder&, E x) { return 1.0 / x; }, -3, 3);
  expect_breaks_at(r, -3, 3, {0.0}, [](double x) { return 1.0 / x; }, 1e-6);
}

TEST(PlotBreaks, FloorBreaksAtEveryInteger) {
  const auto r = breaks([](Builder&, E x) { return floor(x); }, -3.5, 3.5);
  expect_breaks_at(r, -3.5, 3.5, {-3, -2, -1, 0, 1, 2, 3}, [](double x) { return std::floor(x); }, 1e-6);
}

TEST(PlotBreaks, ModBreaksAtEveryMultiple) {
  const auto mod = [](Builder& b, E a, E d) { return b.op(ExprOp::Mod, a, d); };
  // Python's x % 0.75 over [-1.6, 1.6]: breaks at the multiples of 0.75, either sign of x.
  auto r = breaks([&](Builder& b, E x) { return mod(b, x, b.constant(0.75)); }, -1.6, 1.6);
  expect_breaks_at(r, -1.6, 1.6, {-1.5, -0.75, 0.0, 0.75, 1.5}, [](double x) { return x; }, 1e-6);
  r = breaks([&](Builder& b, E x) { return mod(b, x, b.constant(-0.75)); }, -1.6, 1.6);
  expect_breaks_at(r, -1.6, 1.6, {-1.5, -0.75, 0.0, 0.75, 1.5}, [](double x) { return x; }, 1e-6);
  // Constant over the range: a zero dividend, and an infinite divisor of a positive x.
  for (auto f : std::vector<std::function<E(Builder&, E)>>{
           [&](Builder& b, E x) { return mod(b, b.constant(0), x + 1.0); },
           [&](Builder& b, E x) { return mod(b, x, b.constant(INFINITY)); }}) {
    r = breaks(f, 1, 2);
    ASSERT_EQ(r.pieces.size(), 1u);
    EXPECT_EQ(r.pieces[0].t0, 1);
    EXPECT_EQ(r.pieces[0].t1, 2);
  }
}

/// x // 3 as python/palladion/expr's floor_divide builds it from Mod (its near form,
/// under the select that picks it where |a / b| < 2^49 and b is finite): a step at every
/// multiple of 3, no other break, and a finite f32 bound away from the steps.
E floor_divide_near(Builder& b, E x, E d) {
  const E q = x / d, q0 = floor(q);
  const E m = b.op(ExprOp::Mod, x, d);
  const E up = b.op(ExprOp::And, eq(q, q0), lt(abs(d), 2.0 * abs(m)));
  E near = select(up, q0 - 1.0, q0);
  near = select(eq(near, b.constant(0)), select(lt(1.0 / q, b.constant(0)), b.constant(-0.0), b.constant(0)), near);
  const E finite = eq(0.0 * d, b.constant(0));
  return select(b.op(ExprOp::And, lt(abs(q), b.constant(0x1p49)), finite), near, b.constant(NAN));
}

TEST(PlotBreaks, FloorDivisionFromModBreaksAtEveryMultiple) {
  const auto r = breaks([](Builder& b, E x) { return floor_divide_near(b, x, b.constant(3)); }, -7, 7);
  expect_breaks_at(r, -7, 7, {-6, -3, 0, 3, 6}, [](double x) { return std::floor(x / 3); }, 1e-6);
  // A varying divisor: 7 // x is 2 all over [3, 3.1].
  const auto c = breaks([](Builder& b, E x) { return floor_divide_near(b, b.constant(7), x); }, 3, 3.1);
  ASSERT_EQ(c.pieces.size(), 1u);
  EXPECT_EQ(c.pieces[0].t1, 3.1);
  Builder b;
  const E x = b.param(0);
  const E y = floor_divide_near(b, x, b.constant(3));
  std::string error;
  const std::uint32_t out[1] = {y.id};
  auto p = Program::compile(b.graph, out, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<Dual> v(1);
  std::vector<Err> err(1);
  const double at[1] = {7};
  p->bound(Point{0, at}, v, err);
  EXPECT_EQ(v[0].v, 2);
  EXPECT_FALSE(err[0].unbounded);
}

TEST(PlotBreaks, ContinuousFunctionsAreOnePiece) {
  for (auto f : std::vector<std::function<E(Builder&, E)>>{
           [](Builder&, E x) { return sin(x) * exp(-(x * x) / 4.0); },
           [](Builder&, E x) { return abs(x) + x * x * x; },
           [](Builder& b, E x) { return min(max(x, b.constant(-1)), b.constant(1)); }}) {
    const auto r = breaks(f, -6, 6);
    ASSERT_EQ(r.pieces.size(), 1u);
    EXPECT_EQ(r.pieces[0].t0, -6);
    EXPECT_EQ(r.pieces[0].t1, 6);
  }
}

TEST(PlotBreaks, UndefinedRangesAreLeftOut) {
  const auto r = breaks([](Builder&, E x) { return sqrt(x); }, -1, 1);
  ASSERT_EQ(r.pieces.size(), 1u);
  EXPECT_GE(r.pieces[0].t0, 0.0);
  EXPECT_LT(r.pieces[0].t0, 1e-6);
  EXPECT_EQ(r.pieces[0].t1, 1);
}

TEST(PlotBreaks, DenseDiscontinuitiesExhaustTheBudget) {
  // floor(1/x) jumps 1000 times from 0.001 on, most of them near it: the budget ends the search.
  // Where the jumps stand apart each is still left out; where they are too many to tell apart the
  // range is one piece, up to where they do, and the search says that it ended.
  Builder b;
  const E x = b.param(0);
  const E y = floor(1.0 / x);
  std::string error;
  const std::uint32_t outputs[1] = {y.id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  ASSERT_TRUE(p) << error;
  const Interval params[1] = {};
  const auto r = plot_breaks(*p, 0.001, 1, Box{Interval::point(0), params}, {.budget = 4096});
  EXPECT_TRUE(r.truncated);
  ASSERT_GT(r.pieces.size(), 10u);
  EXPECT_EQ(r.pieces.front().t0, 0.001);  // nothing of the range is lost at its dense end
  EXPECT_EQ(r.pieces.back().t1, 1);
  std::size_t joined = 0;
  for (const PlotPiece& piece : r.pieces) {
    if (std::floor(1 / piece.t0) == std::floor(1 / piece.t1)) continue;
    ++joined;
    EXPECT_LT(piece.t0, 0.05);
  }
  EXPECT_GT(joined, 0u);
  EXPECT_LT(joined, r.pieces.size() / 2);
}

/// The budget bounds the levels of the search, and what it leaves is looked at once more: a break
/// that one or two ranges in a row hold is one, and work left over is reported as truncation.
TEST(PlotBreaks, WhatTheBudgetLeavesIsLookedAtOnceMore) {
  Builder b;
  const E x = b.param(0);
  std::string error;
  const std::uint32_t smooth[1] = {sin(x).id}, jumpy[1] = {tan(x).id};
  auto ps = Program::compile(b.graph, smooth, 1, error);
  auto pj = Program::compile(b.graph, jumpy, 1, error);
  ASSERT_TRUE(ps && pj) << error;
  const Interval params[1] = {};
  const Box box{Interval::point(0), params};
  const auto none = plot_breaks(*ps, 0, 1, box, {.budget = 0});
  EXPECT_TRUE(none.truncated);
  EXPECT_TRUE(none.pieces.empty());
  const auto one = plot_breaks(*ps, 0, 1, box, {.budget = 1});  // resolved by its one evaluation
  EXPECT_FALSE(one.truncated);
  ASSERT_EQ(one.pieces.size(), 1u);
  const auto cut = plot_breaks(*pj, 0, 3, box, {.budget = 1});  // the pole at pi/2 needs more
  EXPECT_TRUE(cut.truncated);
  ASSERT_EQ(cut.pieces.size(), 1u);  // the half with no pole
  EXPECT_EQ(cut.pieces[0].t0, 0);
  EXPECT_EQ(cut.pieces[0].t1, 1.5);
}

/// A curve whose weights are read from a table at the frame's time, drawn at a frame that lies on a
/// sample and at its neighbours in time: as many chords, and resolved.
TEST(SampledCurves, AFrameOnASampleDrawsNoMoreThanTheFrameBeside) {
  constexpr std::uint32_t kWaves = 14, kSamples = 241;  // 120 a second over 2 seconds
  auto t = std::make_shared<SampledTable>();
  t->domain_min = 0, t->domain_max = 2, t->dims = kWaves;
  for (std::uint32_t k = 0; k < kSamples; ++k)
    for (std::uint32_t w = 0; w < kWaves; ++w) t->values.push_back(std::sin(k * 0.05 + w) * 1.5 / (w + 1));
  Builder b;
  const E u = b.param(0);
  E y = u * 0.5;
  for (std::uint32_t w = 0; w < kWaves; ++w) y = y + b.sampled(t, 0, b.time(), w) * sin(u * ((w + 1) * kPi));
  std::string error;
  const std::uint32_t outputs[2] = {u.id, y.id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  ASSERT_TRUE(p) << error;
  auto drawn = [&](double seconds) {
    const EvaluatedPath path = sample_curve(*p, 0, 1, seconds, {}, 0x1p-14);
    EXPECT_TRUE(path.complete) << seconds;
    return path.verbs.size();
  };
  for (int frame : {15, 30, 60, 75, 90}) {  // of 60 a second: each a sample, exactly
    const double at = frame / 60.0;
    ASSERT_EQ(at * 120, frame * 2);
    const std::size_t beside = drawn(at + 0.25 / 120);
    EXPECT_LT(beside, 2000u);
    EXPECT_LT(drawn(at), beside * 5 / 4) << frame;
  }
}

/// An angle read at an instant where its point lies exactly behind: the arc to it is a half turn, drawn as
/// any other. (An interval does not hold a zero's sign, and atan2 turns over on it: what the instant fixes is
/// a number of the program's `instant`, and never enclosed.)
TEST(SampledCurves, AnArcToAnAngleReadAtAZeroIsAnyArc) {
  Builder b;
  const E angle = b.param(0) * b.op(ExprOp::Atan2, b.time() - 1.0, b.constant(-1));
  const std::uint32_t outputs[2] = {cos(angle).id, sin(angle).id};
  std::string error;
  auto p = Program::compile(b.graph, outputs, 1, error);
  ASSERT_TRUE(p) << error;
  const Program::Split split = p->split();
  const auto arc = [&](double time, CurveForm form) {
    std::vector<double> at(split.instant.output_count());
    split.instant.evaluate(Point{time, {}, {}}, at);
    return sample_curve(split.line, 0, 1, 0, at, 0x1p-16, nullptr, {}, form);
  };
  for (const CurveForm form : {CurveForm::Lines, CurveForm::Cubics}) {
    EXPECT_TRUE(arc(1, form).complete);
    EXPECT_EQ(arc(1, form).verbs.size(), arc(1.0001, form).verbs.size());
  }
}

/// A value computed from NaN operands that is a number everywhere is plotted whole.
TEST(PlotBreaks, ANumberFromNaNOperandsIsDrawn) {
  Builder b;
  const E x = b.param(0);
  const E y = pow(sqrt(b.constant(-1)), b.constant(0)) * x;  // 1 * x
  std::string error;
  const std::uint32_t outputs[1] = {y.id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  ASSERT_TRUE(p) << error;
  const Interval params[1] = {};
  const auto r = plot_breaks(*p, -1, 1, Box{Interval::point(0), params});
  ASSERT_EQ(r.pieces.size(), 1u);
  EXPECT_EQ(r.pieces[0].t0, -1);
  EXPECT_EQ(r.pieces[0].t1, 1);
}

}  // namespace
}  // namespace palladion::eval
