// A curve drawn in cubics (plot.h CurveForm) is within its tolerance of the curve and the curve of it,
// over curves as they are plotted and over random graphs, by the program's own values between the
// vertices; and what certifies it, a Jet's bounds (expr_line.h), is held against divided differences.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>

#include "../src/expr_line.h"
#include "palladion/eval/plot.h"
#include "palladion/eval/testing/reference_exprs.h"

namespace palladion::eval {
namespace {

using V = schema::PathVerb;
using Pt = std::array<double, 2>;

double to_segment(Pt q, Pt a, Pt b) {
  const double dx = b[0] - a[0], dy = b[1] - a[1], l2 = dx * dx + dy * dy;
  const double s = l2 > 0 ? std::clamp(((q[0] - a[0]) * dx + (q[1] - a[1]) * dy) / l2, 0.0, 1.0) : 0;
  return std::hypot(q[0] - a[0] - s * dx, q[1] - a[1] - s * dy);
}
double to_line(Pt q, const std::vector<Pt>& line) {
  double least = std::numeric_limits<double>::infinity();
  for (std::size_t k = 1; k < line.size(); ++k) least = std::min(least, to_segment(q, line[k - 1], line[k]));
  return least;
}

struct Drawn {
  std::size_t chords = 0, cubics = 0;
  double farthest = 0;  // in tolerances: the curve from what is drawn, and what is drawn from the curve
};
/// `path`, of `p` over [t0, t1] at `reads` with its vertices' `params`: each chord and cubic held against 65 of the
/// curve's points between its parameters.
Drawn held(const Program& p, double t0, double t1, double tolerance, const EvaluatedPath& path, const std::vector<double>& params,
           const std::vector<double>& reads) {
  Drawn d;
  EXPECT_EQ(params.size(), path.verbs.size());
  const double* q = path.points.data();
  for (std::size_t k = 0; k < path.verbs.size(); ++k) {
    const auto verb = V(path.verbs[k]);
    const double* const start = q - 2;
    q += verb == V::CubicTo ? 6 : 2;
    if (verb == V::MoveTo) continue;
    ++(verb == V::CubicTo ? d.cubics : d.chords);
    if (!path.complete || k % (1 + path.verbs.size() / 500) != 0) continue;  // of a long one, some
    if (std::abs(params[k] - params[k - 1]) <= 0x1p-32 * std::abs(t1 - t0)) continue;  // as narrow as a break
    constexpr int kSteps = 64;
    std::vector<Pt> piece, curve;
    for (int i = 0; i <= kSteps; ++i) {
      const double s = double(i) / kSteps, u = 1 - s, t[1] = {i == kSteps ? params[k] : params[k - 1] + (params[k] - params[k - 1]) * s};
      double xy[2];
      p.evaluate(Point{0, t, reads}, std::span<double>(xy));
      curve.push_back({xy[0], xy[1]});
      if (verb == V::CubicTo)
        piece.push_back({u * u * u * start[0] + 3 * u * u * s * start[2] + 3 * u * s * s * start[4] + s * s * s * start[6],
                         u * u * u * start[1] + 3 * u * u * s * start[3] + 3 * u * s * s * start[5] + s * s * s * start[7]});
      else if (i == 0 || i == kSteps)
        piece.push_back({i == 0 ? start[0] : q[-2], i == 0 ? start[1] : q[-1]});
    }
    // The chords between a curve's own points stand for it, and stray from it by about a third of what
    // every other one of them does.
    double coarse = 0x1p-46 * (std::abs(start[0]) + std::abs(start[1]) + std::abs(q[-2]) + std::abs(q[-1]));  // rounding
    for (int i = 2; i <= kSteps; i += 2) coarse = std::max(coarse, to_segment(curve[i - 1], curve[i - 2], curve[i]) / 3);
    for (const Pt& c : curve) d.farthest = std::max(d.farthest, (to_line(c, piece) - coarse) / tolerance);
    // Of more jumps than the break search tells apart, a chord may cross one (plot.h, PlotBreaks).
    double leap = 0;
    for (int i = 1; i <= kSteps; ++i) leap = std::max(leap, std::hypot(curve[i][0] - curve[i - 1][0], curve[i][1] - curve[i - 1][1]));
    if (verb == V::CubicTo || leap < 0.5 * std::hypot(q[-2] - start[0], q[-1] - start[1]))
      for (const Pt& c : piece) d.farthest = std::max(d.farthest, (to_line(c, curve) - coarse) / tolerance);
  }
  return d;
}
/// The same of its sampling in cubics.
Drawn drawn(const Program& p, double t0, double t1, double tolerance, EvaluatedPath* out = nullptr, std::vector<double> reads = {}) {
  std::vector<double> params;
  EvaluatedPath path = sample_curve(p, t0, t1, 0, reads, tolerance, &params, {}, CurveForm::Cubics);
  const Drawn d = held(p, t0, t1, tolerance, path, params, reads);
  if (out) *out = std::move(path);
  return d;
}

Program compiled(const std::function<std::pair<E, E>(Builder&, E)>& f) {
  Builder b;
  const auto [x, y] = f(b, b.param(0));
  std::string error;
  const std::uint32_t outputs[2] = {x.id, y.id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  EXPECT_TRUE(p) << error;
  return std::move(*p);
}

constexpr double kTolerance = 0x1p-13;  // of a frame 8 units high

struct Plot {
  const char* name;
  double t0, t1;
  std::function<std::pair<E, E>(Builder&, E)> f;
  std::size_t most;  // vertices
};
const Plot kPlots[] = {
    {"a line", -7, 7, [](Builder&, E t) { return std::pair(t, 2 * t + 1); }, 4},
    {"a parabola", -3, 3, [](Builder&, E t) { return std::pair(t, t * t); }, 8},
    {"sin", -7, 7, [](Builder&, E t) { return std::pair(t, sin(t)); }, 40},
    {"a circle", 0, 6.283185307179586, [](Builder&, E t) { return std::pair(3 * cos(t), 3 * sin(t)); }, 24},
    {"tan", -3, 3, [](Builder&, E t) { return std::pair(t, tan(t)); }, 400},
    {"x tan x", -7, 7, [](Builder&, E t) { return std::pair(t, t * tan(t)); }, 1000},
    {"1/x", -3, 3, [](Builder&, E t) { return std::pair(t, 1 / t); }, 200},
    {"sin(x)/x", -9, 9.5, [](Builder&, E t) { return std::pair(t, sin(t) / t); }, 400},
    {"a square root", 0, 4, [](Builder&, E t) { return std::pair(t, sqrt(t)); }, 60},
    {"a cube root of its size", -2, 2, [](Builder& b, E t) { return std::pair(t, pow(abs(t), b.constant(1.0 / 3))); }, 200},
    {"|x|", -2, 2, [](Builder&, E t) { return std::pair(t, abs(t)); }, 60},
    {"|sin 3x|", -5, 5, [](Builder&, E t) { return std::pair(t, abs(sin(3 * t))); }, 600},
    {"a bell", -4, 4, [](Builder&, E t) { return std::pair(t, 3 * exp(-(t * t))); }, 60},
    {"a wave packet", -6, 6, [](Builder&, E t) { return std::pair(t, 3 * exp(-0.1 * (t * t)) * cos(9 * t)); }, 320},
    {"a rose", 0, 6.283185307179586, [](Builder&, E t) { return std::pair(3 * cos(5 * t) * cos(t), 3 * cos(5 * t) * sin(t)); }, 120},
    {"a spiral", 0, 60, [](Builder&, E t) { return std::pair(0.05 * t * cos(t), 0.05 * t * sin(t)); }, 200},
    {"14 sines", 0, 1, [](Builder&, E t) {
       E y = 0 * t;
       for (int k = 1; k <= 14; ++k) y = y + (1.5 / k) * sin((k * 3.141592653589793) * t);
       return std::pair(10.3 * t - 4.75, y);
     }, 90},
    {"a polynomial by powers", -2, 2, [](Builder& b, E t) { return std::pair(t, pow(t, b.constant(5)) - 3 * pow(t, b.constant(3)) + t); }, 40},
    {"logistic", -8, 8, [](Builder&, E t) { return std::pair(t, 3 / (1 + exp(-(2 * t)))); }, 80},
    {"log", 0, 5, [](Builder&, E t) { return std::pair(t, log(t)); }, 260},
    {"a floor", -3.5, 3.5, [](Builder&, E t) { return std::pair(t, floor(t)); }, 60},
    {"the lesser of two", -3, 3, [](Builder&, E t) { return std::pair(t, min(sin(t), 0.5 * t)); }, 200},
};

TEST(CurveCubics, PlotsAreWithinTheirToleranceOnFewVertices) {
  for (const Plot& plot : kPlots) {
    const Program p = compiled(plot.f);
    EvaluatedPath path;
    const Drawn d = drawn(p, plot.t0, plot.t1, kTolerance, &path);
    EXPECT_TRUE(path.complete) << plot.name;
    EXPECT_LE(d.farthest, 1.0001) << plot.name;
    EXPECT_LE(d.chords + d.cubics, plot.most) << plot.name;
    if (std::getenv("PALLADION_CURVE_COST")) {
      const auto time = [&](CurveForm form) {
        double least = 1e9;
        for (int k = 0; k < 30; ++k) {
          const auto from = std::chrono::steady_clock::now();
          sample_curve(p, plot.t0, plot.t1, 0, {}, kTolerance, nullptr, {}, form);
          least = std::min(least, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - from).count());
        }
        return least;
      };
      std::printf("%-26s %6zu chords %6zu cubics, %6zu in lines; off %.3f; %8.1f us, %8.1f in lines\n", plot.name, d.chords,
                  d.cubics, sample_curve(p, plot.t0, plot.t1, 0, {}, kTolerance).verbs.size(), d.farthest, time(CurveForm::Cubics),
                  time(CurveForm::Lines));
    }
  }
}

/// A random expression of `t` and the read, as deep as `depth`, of every operation that has a rule in
/// expr_jets.cpp and one that has none (atan2).
E random_expression(Builder& b, E t, std::mt19937& random, int depth) {
  const auto below = [&](int n) { return std::uniform_int_distribution<int>(0, n - 1)(random); };
  const auto constant = [&] { return b.constant((below(41) - 20) / 8.0); };
  if (depth == 0) return below(5) ? t : below(2) ? constant() : b.read(0);
  const auto next = [&] { return random_expression(b, t, random, depth - 1 - below(2) * (depth > 1)); };
  static const auto table = std::make_shared<const SampledTable>(SampledTable{-3, 3, 1, {0.5, -1, 2, 1.5, 0.25, 1}});
  switch (below(24)) {
    case 0: case 1: return next() + next();
    case 2: return next() - next();
    case 3: case 4: return next() * next();
    case 5: return next() / next();
    case 6: return next() / b.constant(below(2) ? 3 : -0.75);
    case 7: return -next();
    case 8: return pow(next(), b.constant(below(2) ? below(6) - 2 : (below(13) - 4) / 3.0));
    case 9: return pow(b.constant(below(2) ? 2 : 0.4), next());
    case 10: case 11: return sin(next() * constant());
    case 12: return cos(next() * constant());
    case 13: return exp(next() * b.constant(0.5));
    case 14: return log(next());
    case 15: return sqrt(next());
    case 16: return abs(next());
    case 17: return below(2) ? min(next(), next()) : max(next(), next());
    case 18: return select(lt(next(), next()), next(), next());
    case 19: return b.op(below(2) ? ExprOp::Atan : ExprOp::Tanh, next());
    case 20: return b.op(below(2) ? ExprOp::Asin : ExprOp::Acos, next());
    case 21: return b.op(below(2) ? ExprOp::Sinh : ExprOp::Cosh, next());
    case 22: return below(2) ? tan(next()) : b.sampled(table, 0, next());
    default: return below(3) ? b.op(ExprOp::Mod, next(), b.constant(1.5)) : b.op(ExprOp::Atan2, next(), next());
  }
}
std::string shown(const Graph& g, std::uint32_t i) {
  const ExprNode& n = g.nodes[i];
  if (n.op == ExprOp::Const) return std::to_string(n.value);
  std::string out(op_row(n.op).name);
  const char* before = "(";
  for (std::uint32_t o : n.operands()) out += before + shown(g, o), before = ", ";
  return out + (before[0] == ',' ? ")" : "");
}
std::string last_shown;
Program random_curve(std::mt19937& random, bool plot) {
  Builder b;
  const E t = b.param(0), y = random_expression(b, t, random, 4);
  const std::uint32_t outputs[2] = {plot ? t.id : random_expression(b, t, random, 3).id, y.id};
  std::string error;
  auto p = Program::compile(b.graph, outputs, 1, error);
  EXPECT_TRUE(p) << error;
  last_shown = shown(b.graph, outputs[0]) + " ; " + shown(b.graph, outputs[1]);
  return std::move(*p);
}

TEST(CurveCubics, AJetBoundsWhatTheValuesOfTheCurveShow) {
  // Between five points of an interval the second divided difference is f''/2 somewhere in it, and the
  // fourth f''''/24: neither can pass the largest there. Both times the interval's length to that power.
  std::mt19937 random(11);
  int smooth = 0, curved = 0;
  for (int round = 0; round < 4000; ++round) {
    const Program p = random_curve(random, true);
    const std::vector<double> reads{(int(random() % 9) - 4) / 2.0};
    auto line = LineProgram::make(p, 0, reads, -3, 3);
    ASSERT_TRUE(line);
    std::vector<double> lo, hi;
    for (int k = 0; k < 40; ++k) {
      const double width = std::ldexp(6.0, -int(random() % 7)), at = -3 + (6 - width) * (double(random()) / 4294967296.0);
      lo.push_back(at), hi.push_back(at + width);
    }
    std::vector<Jet> jets(2 * lo.size());
    std::vector<IntervalDual> boxes(2 * lo.size());
    line->jets(lo, hi, jets.data());
    line->enclose(lo, hi, boxes.data());
    for (std::size_t i = 0; i < lo.size(); ++i) {
      const Jet& jet = jets[lo.size() + i];
      const IntervalDual& box = boxes[lo.size() + i];
      ASSERT_TRUE((jet.e.v.lo == box.v.lo || box.v.empty()) && (jet.e.d.hi == box.d.hi || std::abs(jet.e.d.hi - box.d.hi) < 1e-300 || box.d.empty()))
          << "[" << jet.e.v.lo << ", " << jet.e.d.hi << "] for [" << box.v.lo << ", " << box.d.hi << "] of " << last_shown;
      if (!std::isfinite(jet.twist)) continue;
      ++smooth;
      double t[5], f[5], most = 0;
      const double h = (hi[i] - lo[i]) / 4;  // the differences' step, which the length's powers cancel
      for (int k = 0; k < 5; ++k) {
        const double u[1] = {t[k] = k == 4 ? hi[i] : lo[i] + k * h};
        double xy[2];
        p.evaluate(Point{0, u, reads}, std::span<double>(xy));
        f[k] = xy[1], most = std::max(most, std::abs(f[k]));
      }
      // The values' rounding, of a size with their largest and with what it is made of.
      const double noise = 4096 * 0x1p-52 * (most + 1e3);
      const double second = std::abs(f[0] - 2 * f[1] + f[2]) / 2 * 16;
      const double fourth = std::abs(f[0] - 4 * f[1] + 6 * f[2] - 4 * f[3] + f[4]) / 24 * 256;
      EXPECT_LE(second, jet.bend * (1 + 1e-9) + noise) << "round " << round << " over " << lo[i] << " " << hi[i];
      EXPECT_LE(fourth, jet.twist * (1 + 1e-9) + noise) << "round " << round << " over " << lo[i] << " " << hi[i];
      curved += jet.twist > 0 && fourth > jet.twist / 4;
    }
  }
  EXPECT_GT(smooth, 40000);
  EXPECT_GT(curved, 4000);  // the bound is met, not only kept
}

TEST(CurveCubics, RandomCurvesAreWithinTheirTolerance) {
  std::mt19937 random(12);
  std::size_t cubics = 0, chords = 0, complete = 0;
  for (int round = 0; round < 500; ++round) {
    const Program p = random_curve(random, round % 3 != 0);
    const std::vector<double> reads{(int(random() % 9) - 4) / 2.0};
    const double t0 = (int(random() % 25) - 12) / 4.0, t1 = t0 + (random() % 2 ? 1 : -1) * std::ldexp(3.0, -int(random() % 4));
    EvaluatedPath path;
    const Drawn d = drawn(p, t0, t1, kTolerance, &path, reads);
    if (!path.complete) continue;  // it says so
    ++complete, cubics += d.cubics, chords += d.chords;
    EXPECT_LE(d.farthest, 1.001) << "round " << round << " over " << t0 << " " << t1 << " of " << last_shown << " at " << reads[0];
  }
  EXPECT_GT(complete, 450u);
  EXPECT_GT(cubics, 5000u);
  EXPECT_GT(chords, 5000u);
}

/// A curve through a sum of tables read at one place, each times a wave of the read: as a flow or a signal is drawn from what a
/// script worked out. `cells` is how many of a table's cells it runs through.
struct SumOfTables {
  Program p;
  double t0, t1, cells;
  bool plain;  // the sum alone, at its own parameter
};
SumOfTables sum_of_tables(std::mt19937& random) {
  const auto below = [&](int n) { return int(random() % std::uint32_t(n)); };
  Builder b;
  const E t = b.param(0), r = b.read(0);
  const int cells = 24 << below(4), terms = 4 + below(50), kind = below(5), rough = below(4);
  const double from = -3 + 0.1 * below(3), step = (3 - from) / cells;
  const E place = kind == 1 ? 0.8 * t - 0.3 : t;
  E sum = 0.1 * r;
  for (int k = 0; k < terms; ++k) {
    SampledTable table{from, 3, 1, {}};
    const double bend = 1 + below(5), turn = below(7), size = 1.5 / terms;
    for (int i = 0; i <= cells; ++i) {
      const double x = from + i * step;
      table.values.push_back(size * (std::cos(bend * x + turn) + (rough == 0 ? (below(101) - 50) / 50.0 : 0)));
    }
    sum = sum + b.sampled(std::make_shared<const SampledTable>(std::move(table)), std::uint32_t(k), place) * cos((0.5 + 0.25 * k) * r + turn);
  }
  E x = t, y = sum;
  if (kind == 2) y = sum * max(min(2 * (t + r), b.constant(1)), b.constant(0));  // it comes in from one side
  if (kind == 3) y = sum * exp(-0.3 * (t * t)) + 0.2 * sin(2 * t - r);
  if (kind == 4) {  // seen by a camera
    const E w = 1 + 0.1 * t + 0.15 * sum;
    x = t / w, y = sum / w;
  }
  std::string error;
  const std::uint32_t outputs[2] = {x.id, y.id};
  auto p = Program::compile(b.graph, outputs, 1, error);
  EXPECT_TRUE(p) << error;
  const double t0 = -3.5 + 0.5 * below(4), t1 = t0 + std::ldexp(5.0, -below(4));
  const double passed = (std::min(t1, 3.0) - std::max(t0, from)) / step;
  if (below(3) == 0) return {std::move(*p), t1, t0, passed, kind == 0};
  return {std::move(*p), t0, t1, passed, kind == 0};
}

TEST(CurveCubics, ASumOfTablesTakesAPieceFromSampleToSample) {
  std::mt19937 random(31);
  for (int round = 0; round < 300; ++round) {
    const SumOfTables c = sum_of_tables(random);
    const std::vector<double> reads{double(random() % 200) / 16};
    EvaluatedPath path;
    const Drawn d = drawn(c.p, c.t0, c.t1, kTolerance, &path, reads);
    ASSERT_TRUE(path.complete) << round;
    EXPECT_LE(d.farthest, 1.001) << "round " << round;
    if (c.plain) EXPECT_LE(d.chords + d.cubics, 1.1 * c.cells + 12) << "round " << round;
    // And cut for a box of what it reads.
    const double wide = std::ldexp(1.0, -int(random() % 8));
    const Interval around[1] = {Interval::of(reads[0], reads[0] + wide)};
    const auto cuts = cut_curve(c.p, c.t0, c.t1, around, kTolerance);
    if (!cuts) continue;
    for (const double share : {0.0, 0.41, 1.0}) {
      const std::vector<double> at{share == 1 ? reads[0] + wide : reads[0] + wide * share};
      std::vector<double> params;
      const auto of_box = draw_cuts(c.p, c.t0, c.t1, *cuts, at, &params);
      ASSERT_TRUE(of_box) << round;
      EXPECT_LE(held(c.p, c.t0, c.t1, kTolerance, *of_box, params, at).farthest, 1.001) << "round " << round << " at " << at[0];
    }
  }
}

std::ptrdiff_t runs(const EvaluatedPath& path) { return std::ranges::count(path.verbs, std::uint8_t(V::MoveTo)); }

TEST(CurveCuts, OfABoxOfReadsHoldAtEachOfThem) {
  std::mt19937 random(13);
  std::size_t cut = 0, cubics = 0, chords = 0, vertices = 0, alone = 0;
  for (int round = 0; round < 900; ++round) {
    const Program p = random_curve(random, round % 3 != 0);
    const double lo = (int(random() % 9) - 4) / 2.0, wide = std::ldexp(1.0, -int(random() % 7));
    const double t0 = (int(random() % 25) - 12) / 4.0, t1 = t0 + (random() % 2 ? 1 : -1) * std::ldexp(3.0, -int(random() % 4));
    const Interval around[1] = {Interval::of(lo, lo + wide)};
    const auto cuts = cut_curve(p, t0, t1, around, kTolerance);
    if (!cuts) continue;
    ++cut;
    ASSERT_EQ(cuts->t.size(), cuts->reached.size());
    for (const double share : {0.0, 0.37, 1.0}) {
      const std::vector<double> reads{share == 1 ? lo + wide : lo + wide * share};
      std::vector<double> params;
      const auto path = draw_cuts(p, t0, t1, *cuts, reads, &params);
      if (!path) {  // this value has not one of the box's jumps
        ASSERT_FALSE(cuts->gaps.empty()) << "round " << round << " of " << last_shown << " at " << reads[0];
        const EvaluatedPath instant = sample_curve(p, t0, t1, 0, reads, kTolerance, nullptr, {}, CurveForm::Cubics);
        EXPECT_LT(runs(instant), std::ranges::count(cuts->reached, CurveCuts::Reached::Starts)) << "round " << round << " of " << last_shown << " at " << reads[0];
        continue;
      }
      const Drawn d = held(p, t0, t1, kTolerance, *path, params, reads);
      cubics += d.cubics, chords += d.chords;
      EXPECT_LE(d.farthest, 1.001) << "round " << round << " over " << t0 << " " << t1 << " of " << last_shown << " at " << reads[0];
      // The same stretches of the parameter are drawn as an instant draws: no jump is crossed that it doesn't cross.
      std::vector<double> own;
      const EvaluatedPath instant = sample_curve(p, t0, t1, 0, reads, kTolerance, &own, {}, CurveForm::Cubics);
      if (!instant.complete) continue;
      ASSERT_EQ(params.empty(), own.empty()) << last_shown;
      if (own.empty()) continue;
      EXPECT_EQ(params.front(), own.front()) << "round " << round << " of " << last_shown << " at " << reads[0];
      EXPECT_EQ(params.back(), own.back()) << "round " << round << " of " << last_shown << " at " << reads[0];
      vertices += params.size(), alone += own.size();
    }
  }
  EXPECT_GT(cut, 450u);
  EXPECT_GT(cubics, 10000u);
  EXPECT_GT(chords, 2000u);
  EXPECT_LT(vertices, 2 * alone);  // of boxes as wide as what a curve does in them
}

TEST(CurveCuts, APoleThatStandsIsCutAndOneThatMovesIsEachInstants) {
  Builder b;
  const E t = b.param(0), r = b.read(0);
  const auto program = [&](E y) {
    std::string error;
    const std::uint32_t outputs[2] = {t.id, y.id};
    auto p = Program::compile(b.graph, outputs, 1, error);
    EXPECT_TRUE(p) << error;
    return std::move(*p);
  };
  const Interval around[1] = {Interval::of(1, 1.25)};
  const Program stands = program(r * tan(t)), moves = program(tan(t + r));
  const auto cuts = cut_curve(stands, -3, 3, around, kTolerance);
  ASSERT_TRUE(cuts);
  EXPECT_EQ(std::count(cuts->reached.begin(), cuts->reached.end(), CurveCuts::Reached::Starts), 3);
  for (const double at : {1.0, 1.125, 1.25}) {
    std::vector<double> params;
    const auto path = draw_cuts(stands, -3, 3, *cuts, std::vector<double>{at}, &params);
    ASSERT_TRUE(path);
    EXPECT_LE(held(stands, -3, 3, kTolerance, *path, params, {at}).farthest, 1.0001) << at;
  }
  EXPECT_FALSE(cut_curve(moves, -3, 3, around, kTolerance));
}

TEST(CurveCuts, ACornerAndARootsEndThatStandAreCut) {
  Builder b;
  const E t = b.param(0), r = b.read(0);
  const Interval around[1] = {Interval::of(1, 1.03)};
  for (const E y : {r * abs(t - 1), r * sqrt(t), r * abs(sin(3 * t))}) {
    std::string error;
    const std::uint32_t outputs[2] = {t.id, y.id};
    const auto p = Program::compile(b.graph, outputs, 1, error);
    ASSERT_TRUE(p) << error;
    const auto cuts = cut_curve(*p, 0, 3, around, kTolerance);
    ASSERT_TRUE(cuts);
    for (const double at : {1.0, 1.01, 1.03}) {
      std::vector<double> params;
      const auto path = draw_cuts(*p, 0, 3, *cuts, std::vector<double>{at}, &params);
      ASSERT_TRUE(path);
      EXPECT_LE(held(*p, 0, 3, kTolerance, *path, params, {at}).farthest, 1.0001) << at;
      std::vector<double> own;
      sample_curve(*p, 0, 3, 0, std::vector<double>{at}, kTolerance, &own, {}, CurveForm::Cubics);
      EXPECT_LT(params.size(), 2 * own.size()) << at;
    }
  }
}

TEST(CurveCuts, AJumpThatIsNotThereYetIsDrawnThrough) {
  // Steps that rise from nothing as the read passes 1: before it the curve goes on through where they will be, so a fill
  // is of the whole of it.
  Builder b;
  const E t = b.param(0), r = b.read(0), rise = min(max(r - 1, b.constant(0)), b.constant(1));
  std::string error;
  const E y = sin(t + r) + rise * floor(t);
  const std::uint32_t outputs[2] = {t.id, y.id};
  const auto p = Program::compile(b.graph, outputs, 1, error);
  ASSERT_TRUE(p) << error;
  const Interval around[1] = {Interval::of(0.75, 1.25)};
  const auto cuts = cut_curve(*p, 0.5, 3.5, around, kTolerance);
  ASSERT_TRUE(cuts);
  EXPECT_EQ(std::count(cuts->reached.begin(), cuts->reached.end(), CurveCuts::Reached::Starts), 4);
  for (const double at : {0.75, 0.875, 1.0, 1.0625, 1.25}) {
    const std::vector<double> reads{at};
    const auto path = draw_cuts(*p, 0.5, 3.5, *cuts, reads);
    EXPECT_EQ(path.has_value(), at > 1) << at;
    if (path) EXPECT_EQ(runs(*path), runs(sample_curve(*p, 0.5, 3.5, 0, reads, kTolerance, nullptr, {}, CurveForm::Cubics))) << at;
  }
}

}  // namespace
}  // namespace palladion::eval
