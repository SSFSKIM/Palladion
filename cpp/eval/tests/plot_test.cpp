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
  auto p = Program::compile(b.graph, outputs, 1, 0, error);
  EXPECT_TRUE(p) << error;
  const Interval params[1] = {};
  return plot_breaks(*p, t0, t1, Box{Interval::point(0), {}, params});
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
  // floor(1/x) jumps infinitely often near 0: the budget ends the search, and what
  // is unresolved is left out, never drawn across.
  Builder b;
  const E x = b.param(0);
  const E y = floor(1.0 / x);
  std::string error;
  const std::uint32_t outputs[1] = {y.id};
  auto p = Program::compile(b.graph, outputs, 1, 0, error);
  ASSERT_TRUE(p) << error;
  const Interval params[1] = {};
  const auto r = plot_breaks(*p, 0.001, 1, Box{Interval::point(0), {}, params}, {.budget = 4096});
  EXPECT_TRUE(r.truncated);
  for (const PlotPiece& piece : r.pieces) EXPECT_EQ(std::floor(1 / piece.t0), std::floor(1 / piece.t1));
}

/// The budget is checked before each evaluation: none runs past it, and work left
/// over is reported as truncation.
TEST(PlotBreaks, TheBudgetIsCheckedBeforeEvaluating) {
  Builder b;
  const E x = b.param(0);
  std::string error;
  const std::uint32_t smooth[1] = {sin(x).id}, jumpy[1] = {tan(x).id};
  auto ps = Program::compile(b.graph, smooth, 1, 0, error);
  auto pj = Program::compile(b.graph, jumpy, 1, 0, error);
  ASSERT_TRUE(ps && pj) << error;
  const Interval params[1] = {};
  const Box box{Interval::point(0), {}, params};
  const auto none = plot_breaks(*ps, 0, 1, box, {.budget = 0});
  EXPECT_TRUE(none.truncated);
  EXPECT_TRUE(none.pieces.empty());
  const auto one = plot_breaks(*ps, 0, 1, box, {.budget = 1});  // resolved by its one evaluation
  EXPECT_FALSE(one.truncated);
  ASSERT_EQ(one.pieces.size(), 1u);
  const auto cut = plot_breaks(*pj, 0, 3, box, {.budget = 1});  // the pole at pi/2 needs more
  EXPECT_TRUE(cut.truncated);
  EXPECT_TRUE(cut.pieces.empty());
}

/// A value computed from NaN operands that is a number everywhere is plotted whole.
TEST(PlotBreaks, ANumberFromNaNOperandsIsDrawn) {
  Builder b;
  const E x = b.param(0);
  const E y = pow(sqrt(b.constant(-1)), b.constant(0)) * x;  // 1 * x
  std::string error;
  const std::uint32_t outputs[1] = {y.id};
  auto p = Program::compile(b.graph, outputs, 1, 0, error);
  ASSERT_TRUE(p) << error;
  const Interval params[1] = {};
  const auto r = plot_breaks(*p, -1, 1, Box{Interval::point(0), {}, params});
  ASSERT_EQ(r.pieces.size(), 1u);
  EXPECT_EQ(r.pieces[0].t0, -1);
  EXPECT_EQ(r.pieces[0].t1, 1);
}

}  // namespace
}  // namespace palladion::eval
