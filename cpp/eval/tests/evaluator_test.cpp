// The value, derivative and f32-bound evaluators (K1.b): derivatives within FD15's
// tolerance of finite differences on S5's 20 expressions and on each operation,
// the evaluators agreeing on values bit for bit, decisions reported and forced,
// and the f32 bound holding for an f32 evaluation on the CPU.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <algorithm>
#include <functional>
#include <map>
#include <random>
#include <thread>

#include "../src/node_marks.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/testing/reference_exprs.h"

namespace palladion::eval {
namespace {

using testing::Kind;
using testing::ReferenceExpr;

bool same(double a, double b) {
  return (std::isnan(a) && std::isnan(b)) || std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b);
}

Program compile(const ReferenceExpr& e) {
  std::string error;
  auto p = Program::compile(e.graph, e.outputs, e.params, error);
  EXPECT_TRUE(p) << e.id << ": " << error;
  return std::move(*p);
}

/// A caller with the graph's facts gets the program that one without them gets, or its refusal.
TEST(Program, WithTheGraphsFactsIsTheSameProgram) {
  for (const ReferenceExpr& e : testing::reference_expressions()) {
    std::string error, again;
    const std::vector<NodeFacts> facts = validate(e.graph, error);
    ASSERT_EQ(facts.size(), e.graph.nodes.size()) << e.id << ": " << error;
    const auto p = Program::compile(e.graph, e.outputs, e.params, error);
    const auto q = Program::compile(e.graph, e.outputs, e.params, again, facts);
    ASSERT_TRUE(p && q) << e.id << ": " << error << again;
    const std::vector<double> params(std::max<std::size_t>(e.params, 1), 0.375);
    std::vector<double> a(p->output_count()), b(q->output_count());
    p->evaluate(Point{0.7, params}, a);
    q->evaluate(Point{0.7, params}, b);
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t k = 0; k < a.size(); ++k) EXPECT_TRUE(same(a[k], b[k])) << e.id;
    if (e.params) {
      EXPECT_FALSE(Program::compile(e.graph, e.outputs, 0, error)) << e.id;
      EXPECT_FALSE(Program::compile(e.graph, e.outputs, 0, again, facts)) << e.id;
      EXPECT_EQ(error, again);
    }
  }
}

/// Ridders' extrapolation of central differences (Numerical Recipes' dfridr):
/// the derivative of `f` at `x` from steps h, h/1.4, ..., and an error estimate.
double ridders(const std::function<double(double)>& f, double x, double h, double& err) {
  constexpr int kTab = 10;
  constexpr double kCon = 1.4, kCon2 = kCon * kCon, kSafe = 2.0;
  double a[kTab][kTab];
  double hh = h, ans = 0;
  err = INFINITY;
  a[0][0] = (f(x + hh) - f(x - hh)) / (2 * hh);
  ans = a[0][0];
  for (int i = 1; i < kTab; ++i) {
    hh /= kCon;
    a[0][i] = (f(x + hh) - f(x - hh)) / (2 * hh);
    double fac = kCon2;
    for (int j = 1; j <= i; ++j) {
      a[j][i] = (a[j - 1][i] * fac - a[j - 1][i - 1]) / (fac - 1);
      fac *= kCon2;
      const double errt = std::max(std::fabs(a[j][i] - a[j - 1][i]), std::fabs(a[j][i] - a[j - 1][i - 1]));
      if (errt <= err) {
        err = errt;
        ans = a[j][i];
      }
    }
    if (std::fabs(a[i][i] - a[i - 1][i - 1]) >= kSafe * err) break;
  }
  return ans;
}

struct FdStats {
  int checked = 0, unresolved = 0, at_discontinuity = 0;
};

/// Checks d(output)/d(param `axis`) at `at` against Ridders' finite differences of
/// the branch the point takes (every decision forced to its side at `at`), with a
/// step that the interval evaluator shows to cross no discontinuity. FD15: within
/// 1e-6 * max(1, |d|). A point is left out only for the reference's sake: no step
/// clear of a discontinuity, or differences that do not converge (a non-finite
/// value nearby included). Where the reference resolves, forward mode must give a
/// finite derivative that agrees.
void check_derivative(const Program& p, std::span<const double> at, int axis, double time, const std::string& what,
                      FdStats& stats) {
  const std::size_t n = p.output_count();
  std::vector<double> params(at.begin(), at.end());
  Decisions taken;
  taken.near_margin = INFINITY;
  std::vector<Dual> d(n);
  p.evaluate(Point{time, params}, d, &taken);
  Decisions forced;
  for (const NearDecision& nd : taken.near) forced.forced.push_back({nd.at, nd.side});

  const double x = at[axis];
  double h = 1e-3 * std::max(1.0, std::fabs(x));
  std::vector<Interval> box(params.size()), iv(n);
  for (;; h *= 0.5) {
    if (h < 1e-9 * std::max(1.0, std::fabs(x))) {
      ++stats.at_discontinuity;
      return;
    }
    for (std::size_t k = 0; k < params.size(); ++k) box[k] = Interval::point(params[k]);
    box[axis] = Interval::of(x - h, x + h);
    p.evaluate(Box{Interval::point(time), box}, iv);
    bool clean = true;
    for (const Interval& v : iv) clean &= !v.may_jump && !v.may_be_nan && !v.empty();
    if (clean) break;
  }
  std::vector<double> q = params;
  std::vector<Dual> tmp(n);
  for (std::size_t o = 0; o < n; ++o) {
    auto f = [&](double s) {
      q[axis] = s;
      Decisions fd = forced;
      p.evaluate(Point{time, q}, tmp, &fd);
      return tmp[o].v;
    };
    double err = 0;
    const double fd = ridders(f, x, h, err);
    const double want = d[o].d[axis];
    if (!(err <= 1e-8 * std::max(1.0, std::fabs(fd)))) {
      ++stats.unresolved;
      continue;
    }
    ++stats.checked;
    // The reference resolved: forward mode is finite, and within FD15's tolerance
    // scaled by the reference's magnitude.
    EXPECT_TRUE(std::isfinite(want)) << what << " output " << o << " d/dp" << axis << " at " << at[0]
                                     << ": forward mode " << want << ", finite differences " << fd;
    EXPECT_LE(std::fabs(fd - want), 1e-6 * std::max(1.0, std::fabs(fd)))
        << what << " output " << o << " d/dp" << axis << " at (" << at[0] << (at.size() > 1 ? ", " + std::to_string(at[1]) : "")
        << "): forward mode " << want << ", finite differences " << fd << " (+-" << err << ")";
  }
}

TEST(Derivatives, S5ExpressionsAgreeWithFiniteDifferences) {
  for (const ReferenceExpr& e : testing::reference_expressions()) {
    const Program p = compile(e);
    FdStats stats;
    for (const auto& s : testing::sample_points(e)) {  // the grid, and each special point with neighbours
      const std::vector<double> at(s.begin(), s.begin() + e.params);
      for (std::uint32_t axis = 0; axis < e.params; ++axis) check_derivative(p, at, axis, e.time, e.id, stats);
    }
    // Every expression is checked at nearly all of its registered points; the rest
    // sit at a discontinuity or where differences cannot resolve the derivative.
    const int total = stats.checked + stats.unresolved + stats.at_discontinuity;
    EXPECT_GT(stats.checked, 0) << e.id;
    EXPECT_LE(stats.unresolved, total / 100 + 1) << e.id << ": " << stats.unresolved << " of " << total << " unresolved";
  }
}

/// One op of Param 0 (and Param 1), on random points of its domain.
TEST(Derivatives, EachOperationAgreesWithFiniteDifferences) {
  std::mt19937_64 rng(7);
  for (const OpRow& row : op_table()) {
    if (row.flags & (kLeaf | kLoop | kResource | kOfKernel)) continue;  // Sampled: sampled_test's own
    if (row.op == ExprOp::Random) continue;  // steps where nothing says so: scales_test's own
    if (row.operands[0] == Operand::Bool && row.op != ExprOp::Select) continue;  // logic: no derivative
    Builder b;
    const E u = b.param(0), v = b.param(1);
    E out;
    switch (row.arity) {
      case 1: out = b.op(row.op, u); break;
      case 2: out = row.result == Operand::Bool ? select(b.op(row.op, u, v), u * v, u - v) : b.op(row.op, u, v); break;
      default: out = select(lt(u, v), sin(u) * v, u / (1.0 + v * v)); break;  // Select
    }
    std::string error;
    const std::uint32_t outputs[1] = {out.id};
    auto p = Program::compile(b.graph, outputs, 2, error);
    ASSERT_TRUE(p) << row.name << ": " << error;
    // Domains where each op is defined and smooth.
    double lo = -3, hi = 3;
    if (row.op == ExprOp::Asin || row.op == ExprOp::Acos) lo = -0.95, hi = 0.95;
    if (row.op == ExprOp::Log || row.op == ExprOp::Sqrt || row.op == ExprOp::Pow) lo = 0.1, hi = 3;
    std::uniform_real_distribution<double> dist(lo, hi);
    FdStats stats;
    for (int i = 0; i < 400; ++i) {
      std::vector<double> at{dist(rng), dist(rng)};
      // Mod's forced side, like Floor's, flips half a period away; a divisor of at
      // least 0.5 keeps that beyond the differences' steps.
      while (row.op == ExprOp::Mod && std::fabs(at[1]) < 0.5) at[1] = dist(rng);
      for (int axis = 0; axis < 2; ++axis) check_derivative(*p, at, axis, 0, std::string(row.name), stats);
    }
    EXPECT_GT(stats.checked, 600) << row.name;
    EXPECT_LE(stats.unresolved, 8) << row.name;
  }
}

/// Where a factor of a derivative rule is infinite but its function is constant
/// (x^0 at x = 0, 0^y for y > 0), the derivative is 0, not 0 * inf.
TEST(Derivatives, PowWhereTheFunctionIsConstant) {
  Builder b;
  const E x = b.param(0), y = b.param(1);
  const E p = pow(x, y);
  std::string error;
  const std::uint32_t out[1] = {p.id};
  auto prog = Program::compile(b.graph, out, 2, error);
  ASSERT_TRUE(prog) << error;
  std::vector<Dual> d(1);
  const double at0[2] = {0.0, 0.0};
  prog->evaluate(Point{0, at0}, d);
  EXPECT_EQ(d[0].v, 1.0);
  EXPECT_EQ(d[0].d[0], 0.0);  // x^0 = 1 for every x
  const double at1[2] = {0.0, 2.5};
  prog->evaluate(Point{0, at1}, d);
  EXPECT_EQ(d[0].d[0], 0.0);  // d/dx x^2.5 = 2.5 x^1.5 = 0 at 0
  EXPECT_EQ(d[0].d[1], 0.0);  // 0^y = 0 for every y > 0
  const double at2[2] = {0.0, 1.0};
  prog->evaluate(Point{0, at2}, d);
  EXPECT_EQ(d[0].d[0], 1.0);
}

TEST(Evaluators, AgreeOnValuesBitForBit) {
  for (const ReferenceExpr& e : testing::reference_expressions()) {
    const Program p = compile(e);
    std::vector<double> v(3);
    std::vector<Dual> d(3), bv(3);
    std::vector<Err> be(3);
    for (const auto& s : testing::sample_points(e)) {
      const Point pt{e.time, std::span<const double>(s.data(), e.params)};
      p.evaluate(pt, v);
      p.evaluate(pt, d);
      p.bound(pt, bv, be);
      for (int k = 0; k < 3; ++k) {
        EXPECT_TRUE(same(v[k], d[k].v)) << e.id << " at " << s[0];
        EXPECT_TRUE(same(v[k], bv[k].v)) << e.id << " at " << s[0];
        for (int t = 0; t < kTangents; ++t) EXPECT_TRUE(same(d[k].d[t], bv[k].d[t])) << e.id;
      }
    }
  }
}

TEST(Evaluators, DecisionsAreReportedAndForced) {
  Builder b;
  const E x = b.param(0);
  const E y = floor(x) + abs(x - 2.0);
  std::string error;
  const std::uint32_t out[1] = {y.id};
  auto p = Program::compile(b.graph, out, 1, error);
  ASSERT_TRUE(p) << error;
  const double at[1] = {std::nextafter(2.0, 0.0)};
  Decisions d;
  d.near_margin = 1.0 / 65536;
  std::vector<Dual> r(1);
  p->evaluate(Point{0, at}, r, &d);
  ASSERT_EQ(d.near.size(), 2u);  // floor near 2, abs near 0
  EXPECT_EQ(r[0].v, 1.0 + (2.0 - at[0]));
  // Forcing floor to its upper side gives the right-hand limit's branch.
  Decisions f;
  for (const NearDecision& n : d.near)
    if (n.at.node == b.graph.nodes[y.id].a) f.forced.push_back({n.at, 1});
  ASSERT_EQ(f.forced.size(), 1u);
  p->evaluate(Point{0, at}, r, &f);
  EXPECT_EQ(r[0].v, 2.0 + (2.0 - at[0]));
}

// ---------------------------------------------------------------- the f32 bound

struct F32 {
  float v = 0;
  float d[2] = {0, 0};
};

/// An f32 evaluation on the CPU (C's float math), with forward-mode tangents and
/// loops: what a GPU evaluator computes, more accurately than its fast paths.
class F32Eval {
 public:
  F32Eval(const Graph& g, double time, std::span<const double> params) : g_(g), time_(time), params_(params) {
    std::string error;
    facts_ = validate(g, error);
    EXPECT_FALSE(facts_.empty()) << error;
    main_.resize(g.nodes.size());
    for (std::uint32_t i = 0; i < g.nodes.size(); ++i)
      if (!facts_[i].free) step(i, main_, 0, nullptr);
  }
  const F32& operator[](std::uint32_t i) const { return main_[i]; }

 private:
  void step(std::uint32_t i, std::vector<F32>& slots, float k, const std::vector<F32>* states) {
    const ExprNode& n = g_.nodes[i];
    auto get = [&](std::uint32_t o) { return facts_[o].free ? slots[o] : main_[o]; };
    const F32 A = n.a != kNone ? get(n.a) : F32{}, B = n.b != kNone ? get(n.b) : F32{},
              C = n.c != kNone ? get(n.c) : F32{};
    F32 o;
    auto un = [&](float v, float f) {
      o.v = v;
      for (int t = 0; t < 2; ++t) o.d[t] = A.d[t] == 0 ? 0 : f * A.d[t];
    };
    switch (n.op) {
      case ExprOp::Const: o.v = float(n.value); break;
      case ExprOp::Time: o.v = float(time_); break;
      case ExprOp::Param:
        o.v = float(params_[n.index]);
        o.d[n.index] = 1;
        break;
      case ExprOp::LoopIndex: o.v = k; break;
      case ExprOp::LoopState: o = (*states)[n.index]; break;
      case ExprOp::LoopResult: o = results_[n.a][n.index]; break;
      case ExprOp::Loop: {
        const std::uint32_t m = facts_[i].states;
        std::vector<F32> st(m), next(m), scratch(g_.nodes.size());
        for (std::uint32_t j = 0; j < m; ++j) st[j] = get(n.args[j]);
        const std::vector<std::uint32_t> body = body_of(i);
        for (std::uint32_t it = 0; it < n.index; ++it) {
          for (std::uint32_t x : body) step(x, scratch, float(it), &st);
          for (std::uint32_t j = 0; j < m; ++j)
            next[j] = facts_[n.args[m + j]].free ? scratch[n.args[m + j]] : main_[n.args[m + j]];
          st.swap(next);
        }
        results_[i] = st;
        return;
      }
      case ExprOp::Add: o.v = A.v + B.v; for (int t = 0; t < 2; ++t) o.d[t] = A.d[t] + B.d[t]; break;
      case ExprOp::Sub: o.v = A.v - B.v; for (int t = 0; t < 2; ++t) o.d[t] = A.d[t] - B.d[t]; break;
      case ExprOp::Mul: o.v = A.v * B.v; for (int t = 0; t < 2; ++t) o.d[t] = A.d[t] * B.v + A.v * B.d[t]; break;
      case ExprOp::Div:
        o.v = A.v / B.v;
        for (int t = 0; t < 2; ++t) o.d[t] = (A.d[t] - o.v * B.d[t]) / B.v;
        break;
      case ExprOp::Neg: o.v = -A.v; for (int t = 0; t < 2; ++t) o.d[t] = -A.d[t]; break;
      case ExprOp::Sin: un(std::sin(A.v), std::cos(A.v)); break;
      case ExprOp::Cos: un(std::cos(A.v), -std::sin(A.v)); break;
      case ExprOp::Tan: { const float t = std::tan(A.v); un(t, 1 + t * t); } break;
      case ExprOp::Exp: { const float e = std::exp(A.v); un(e, e); } break;
      case ExprOp::Log: un(std::log(A.v), 1 / A.v); break;
      case ExprOp::Sqrt: { const float r = std::sqrt(A.v); un(r, 0.5f / r); } break;
      case ExprOp::Asin: un(std::asin(A.v), 1 / std::sqrt(1 - A.v * A.v)); break;
      case ExprOp::Acos: un(std::acos(A.v), -1 / std::sqrt(1 - A.v * A.v)); break;
      case ExprOp::Atan: un(std::atan(A.v), 1 / (1 + A.v * A.v)); break;
      case ExprOp::Sinh: un(std::sinh(A.v), std::cosh(A.v)); break;
      case ExprOp::Cosh: un(std::cosh(A.v), std::sinh(A.v)); break;
      case ExprOp::Tanh: { const float t = std::tanh(A.v); un(t, 1 - t * t); } break;
      case ExprOp::Pow:  // r' = r (b a' / a + b' ln a)
        o.v = std::pow(A.v, B.v);
        for (int t = 0; t < 2; ++t)
          o.d[t] = o.v * ((A.d[t] == 0 ? 0 : B.v * A.d[t] / A.v) + (B.d[t] == 0 ? 0 : B.d[t] * std::log(A.v)));
        break;
      case ExprOp::Atan2: {  // r' = (x y' - y x') / (x^2 + y^2)
        o.v = std::atan2(A.v, B.v);
        const float q = B.v * B.v + A.v * A.v;
        for (int t = 0; t < 2; ++t) o.d[t] = (B.v * A.d[t] - A.v * B.d[t]) / q;
      } break;
      case ExprOp::Abs: un(std::fabs(A.v), A.v < 0 ? -1.0f : 1.0f); break;
      case ExprOp::Floor: o.v = std::floor(A.v); break;
      case ExprOp::Ceil: o.v = std::ceil(A.v); break;
      case ExprOp::Le: o.v = A.v <= B.v; break;
      case ExprOp::Not: o.v = A.v == 0; break;
      case ExprOp::And: o.v = A.v != 0 && B.v != 0; break;
      case ExprOp::Or: o.v = A.v != 0 || B.v != 0; break;
      case ExprOp::Min: o = A.v < B.v ? A : B; break;
      case ExprOp::Max: o = B.v < A.v ? A : B; break;
      case ExprOp::Lt: o.v = A.v < B.v; break;
      case ExprOp::Eq: o.v = A.v == B.v; break;
      case ExprOp::Select: o = A.v != 0 ? B : C; break;
      case ExprOp::Mod: {  // K8's kernel form (codegen.cpp's mod_value)
        const float q = std::floor(A.v / B.v);
        const float p = std::isinf(B.v) ? (std::isinf(A.v) ? NAN : A.v) : A.v - B.v * q;
        const bool step = p != 0 && ((p < 0) != (B.v < 0));
        const float k = step ? q - 1 : q;
        o.v = step ? p + B.v : p;
        if (o.v == 0) o.v = std::signbit(B.v) ? -0.0f : 0.0f;
        for (int t = 0; t < 2; ++t) o.d[t] = A.d[t] - (B.d[t] == 0 ? 0 : k * B.d[t]);
      } break;
      default: ADD_FAILURE() << "F32Eval: " << schema::EnumNameExprOp(n.op); break;
    }
    slots[i] = o;
  }

  /// The loop's body, as Program computes it: free nodes its updates reach.
  std::vector<std::uint32_t> body_of(std::uint32_t l) const {
    const ExprNode& loop = g_.nodes[l];
    const std::uint32_t m = facts_[l].states;
    std::vector<char> seen(g_.nodes.size(), 0);
    std::vector<std::uint32_t> stack(loop.args.begin() + m, loop.args.end()), body;
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (!facts_[x].free || seen[x]) continue;
      seen[x] = 1;
      body.push_back(x);
      const ExprNode& n = g_.nodes[x];
      if (n.op == ExprOp::Loop)
        stack.insert(stack.end(), n.args.begin(), n.args.begin() + facts_[x].states);
      else
        for (std::uint32_t o : n.operands()) stack.push_back(o);
    }
    std::sort(body.begin(), body.end());
    return body;
  }

  const Graph& g_;
  double time_;
  std::span<const double> params_;
  std::vector<NodeFacts> facts_;
  std::vector<F32> main_;
  std::map<std::uint32_t, std::vector<F32>> results_;
};

/// The f32 evaluation at a point against the bound: where the bound is finite, the
/// value and each tangent lie within it; where it is not, the point is the CPU's.
/// Returns the outputs checked, and counts those with no finite bound.
int check_bound(const Graph& g, std::span<const std::uint32_t> outputs, const Program& p, double time,
                std::span<const double> at, std::uint32_t params, int& unbounded, const std::string& what) {
  std::vector<Dual> v(outputs.size());
  std::vector<Err> err(outputs.size());
  p.bound(Point{time, at}, v, err);
  const F32Eval f(g, time, at);
  int checked = 0;
  for (std::size_t k = 0; k < outputs.size(); ++k) {
    if (err[k].unbounded) {
      ++unbounded;
      continue;
    }
    ++checked;
    const F32& r = f[outputs[k]];
    auto within = [&](double got, double want, double bound) {
      return same(got, want) || std::fabs(got - want) <= bound;
    };
    // A first-order bound for the loosest GPU paths holds for a correctly rounded
    // f32 evaluation (S5's check then widens its tolerance to 2x it).
    EXPECT_TRUE(within(r.v, v[k].v, err[k].v))
        << what << " output " << k << " at " << at[0] << ": f32 " << r.v << ", f64 " << v[k].v << ", bound " << err[k].v;
    for (std::uint32_t t = 0; t < params; ++t)
      EXPECT_TRUE(within(r.d[t], v[k].d[t], err[k].d[t]))
          << what << " output " << k << " d/dp" << t << " at " << at[0] << ": f32 " << r.d[t] << ", f64 " << v[k].d[t]
          << ", bound " << err[k].d[t];
  }
  return checked;
}

/// The two reported misses, pinned: (c - x)^2 at x = 1 is 0 in f64 and 1 in f32,
/// which only the joint term bounds; (x 1e20) 1e20 at x = 0 has the finite f64
/// tangent 1e40, an f32 overflow, so no finite bound.
TEST(F32Bound, JointErrorsAndTangentOverflow) {
  Builder b;
  const E x = b.param(0);
  const E c = (b.constant(1e8) + x) - 1e8 - x;
  const E sq = c * c, big = (x * 1e20) * 1e20;
  std::string error;
  const std::uint32_t outs[2] = {sq.id, big.id};
  auto p = Program::compile(b.graph, outs, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<Dual> v(2);
  std::vector<Err> err(2);
  const double one[1] = {1.0}, zero[1] = {0.0};
  p->bound(Point{0, one}, v, err);
  const F32Eval f(b.graph, 0, one);
  EXPECT_EQ(v[0].v, 0.0);
  EXPECT_EQ(f[sq.id].v, 1.0f);
  EXPECT_FALSE(err[0].unbounded);
  EXPECT_GE(err[0].v, 1.0);
  p->bound(Point{0, zero}, v, err);
  EXPECT_EQ(v[1].d[0], 1e40);
  EXPECT_TRUE(err[1].unbounded);
}

/// Underflow: 2^-100 * 2^-50 is 2^-150 in f64 and 0 in f32 (half the smallest
/// subnormal rounds to even), an absolute error no relative bound covers; and
/// atan2(y, 2^-90) at y = 0 has the finite tangent 2^90, while f32's x^2 + y^2
/// underflows to 0, so no finite bound.
TEST(F32Bound, UnderflowHasAnAbsoluteAllowance) {
  Builder b;
  const E x = b.param(0);
  const E tiny = (x + 0x1p-100) * 0x1p-50;
  const E angle = b.op(ExprOp::Atan2, x, b.constant(0x1p-90));
  std::string error;
  const std::uint32_t outs[2] = {tiny.id, angle.id};
  auto p = Program::compile(b.graph, outs, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<Dual> v(2);
  std::vector<Err> err(2);
  const double zero[1] = {0.0};
  p->bound(Point{0, zero}, v, err);
  const F32Eval f(b.graph, 0, zero);
  EXPECT_EQ(v[0].v, 0x1p-150);
  EXPECT_EQ(f[tiny.id].v, 0.0f);
  EXPECT_FALSE(err[0].unbounded);
  EXPECT_GE(err[0].v, 0x1p-150);
  EXPECT_EQ(v[1].d[0], 0x1p90);
  EXPECT_TRUE(err[1].unbounded);
}

/// A constant f32 holds only as a subnormal may be flushed to zero (K8's shaders may
/// flush): 0 < 2^-140 is true in f64 and may be false in f32.
TEST(F32Bound, ASubnormalConstantMayFlushToZero) {
  Builder b;
  const E tiny = b.constant(0x1p-140);
  const E positive = lt(b.constant(0), tiny);
  std::string error;
  const std::uint32_t outs[2] = {tiny.id, positive.id};
  auto p = Program::compile(b.graph, outs, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<Dual> v(2);
  std::vector<Err> err(2);
  const double zero[1] = {0.0};
  p->bound(Point{0, zero}, v, err);
  EXPECT_EQ(v[0].v, 0x1p-140);
  EXPECT_GE(err[0].v, 0x1p-140);
  EXPECT_EQ(v[1].v, 1.0);
  EXPECT_GE(err[1].v, 1.0);  // the comparison may come out false
}

/// atan2's tangent divides by x^2 + y^2, which f32 forms from two squares: at
/// x = y = 1.5 * 2^-64 each square is below FLT_MIN (each may flush to zero) while
/// their sum is not, so the f32 denominator may be zero: no finite bound.
TEST(F32Bound, AtanTwoBoundsEachSquareOfItsDenominator) {
  Builder b;
  const E x = b.param(0);
  const E angle = b.op(ExprOp::Atan2, x + 0x1.8p-64, b.constant(0x1.8p-64));
  std::string error;
  const std::uint32_t outs[1] = {angle.id};
  auto p = Program::compile(b.graph, outs, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<Dual> v(1);
  std::vector<Err> err(1);
  const double zero[1] = {0.0};
  p->bound(Point{0, zero}, v, err);
  EXPECT_TRUE(std::isfinite(v[0].d[0]));
  EXPECT_TRUE(err[0].unbounded);
}

/// The underflow allowance is for results f32 may hold as a subnormal; it leaves
/// exact results exact: an integer from floor, a loop's index, an exact constant
/// and a structurally zero tangent. (-2) ** floor(t) at t = 1.5 is -2 with a
/// finite bound (a negative base under an exact integer exponent).
TEST(F32Bound, TheUnderflowAllowanceLeavesExactResultsExact) {
  Builder b;
  const E t = b.param(0);
  const E power = pow(b.constant(-2), floor(t));
  const E whole = floor(t);
  // (-1) ** k summed over a loop's index k = 0..3: 0, exactly, in f32 too.
  const E signs = b.loop(4, {b.constant(0)}, [&](E k, std::span<const E> s) -> std::vector<E> {
    return {s[0] + pow(b.constant(-1), k)};
  })[0];
  std::string error;
  const std::uint32_t outs[3] = {power.id, whole.id, signs.id};
  auto p = Program::compile(b.graph, outs, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<Dual> v(3);
  std::vector<Err> err(3);
  const double at[1] = {1.5};
  p->bound(Point{0, at}, v, err);
  EXPECT_EQ(v[0].v, -2.0);
  EXPECT_FALSE(err[0].unbounded);
  EXPECT_EQ(err[1].v, 0.0);
  EXPECT_EQ(err[1].d[0], 0.0);
  EXPECT_EQ(v[2].v, 0.0);
  EXPECT_FALSE(err[2].unbounded);
  EXPECT_EQ(err[2].d[0], 0.0);
}

/// Cancellation can leave an f32 tangent where f64's is zero: a = 2 + c with
/// c = (1e8 x + x) - 1e8 x - x has f64 tangent 0 and f32 tangent -1 at x = 0. Every
/// nonlinear op after it must bound the f32 tangent (no zero-tangent shortcut while
/// the tangent's error is nonzero).
TEST(F32Bound, ACancelledTangentThroughEachNonlinearOp) {
  Builder b;
  const E x = b.param(0);
  const E a = 2.0 + ((b.constant(1e8) * x + x) - b.constant(1e8) * x - x);
  const E one = b.constant(1);
  struct Case {
    const char* what;
    E e;
  };
  const Case cases[] = {
      {"pow(a, 2)", pow(a, b.constant(2))},
      {"pow(2, a)", pow(b.constant(2), a)},
      {"atan2(a, 1)", b.op(ExprOp::Atan2, a, one)},
      {"atan2(1, a)", b.op(ExprOp::Atan2, one, a)},
      {"a * a", a * a},
      {"1 / a", 1.0 / a},
      {"sin", sin(a)},
      {"cos", cos(a)},
      {"tan", tan(a * 0.5)},
      {"asin", b.op(ExprOp::Asin, a * 0.3)},
      {"acos", b.op(ExprOp::Acos, a * 0.3)},
      {"atan", b.op(ExprOp::Atan, a)},
      {"sinh", b.op(ExprOp::Sinh, a)},
      {"cosh", b.op(ExprOp::Cosh, a)},
      {"tanh", b.op(ExprOp::Tanh, a)},
      {"exp", exp(a)},
      {"log", log(a)},
      {"sqrt", sqrt(a)},
      {"abs", abs(a - 2.0)},
      {"min", min(a, b.constant(2))},
      {"max", max(a, b.constant(2))},
  };
  for (const Case& k : cases) {
    std::string error;
    const std::uint32_t out[1] = {k.e.id};
    auto p = Program::compile(b.graph, out, 1, error);
    ASSERT_TRUE(p) << k.what << ": " << error;
    const double at[1] = {0.0};
    std::vector<Dual> v(1);
    std::vector<Err> err(1);
    p->bound(Point{0, at}, v, err);
    const F32Eval f(b.graph, 0, at);
    EXPECT_FALSE(err[0].unbounded) << k.what;
    EXPECT_GT(err[0].d[0], 0.0) << k.what << ": f32 tangent " << f[k.e.id].d[0] << ", f64 " << v[0].d[0];
    int unbounded = 0, checked = 0;
    for (int i = -50; i <= 50; ++i) {
      const double pt[1] = {i / 1000.0};
      checked += check_bound(b.graph, out, *p, 0, pt, 1, unbounded, k.what);
    }
    EXPECT_GT(checked, 0) << k.what;
  }
}

TEST(F32Bound, HoldsForAnF32EvaluationOnTheCpu) {
  std::vector<ReferenceExpr> exprs = testing::reference_expressions();
  exprs.push_back(testing::epicycles(200));
  for (const ReferenceExpr& e : exprs) {
    const Program p = compile(e);
    int checked = 0, unbounded = 0;
    // Every registered point, thresholds and their neighbours included: where a
    // decision may flip in f32 the bound covers the other side.
    for (const auto& s : testing::sample_points(e))
      checked += check_bound(e.graph, e.outputs, p, e.time, std::span<const double>(s.data(), e.params), e.params,
                             unbounded, e.id);
    EXPECT_GT(checked, 0) << e.id;
    EXPECT_LE(unbounded, checked / 100 + 3) << e.id << ": " << unbounded << " outputs with no finite bound";
  }
}

/// Cancellation, and thresholds and poles an operand's f32 error can reach: in f32,
/// (1e8 + x) - 1e8 is 0 at x = 1.25 (1e8's ulp is 8), in f64 1.25.
TEST(F32Bound, CoversCancellationThresholdsAndPoles) {
  Builder b;
  const E x = b.param(0);
  const E c = (b.constant(1e8) + x) - 1e8;  // x, cancelled
  struct Case {
    const char* what;
    E e;
    bool unbounded_at_125;  // at x = 1.25
  };
  const Case cases[] = {
      {"cancelled * 3", c * 3.0, false},
      {"floor", floor(c), false},
      {"ceil", b.op(ExprOp::Ceil, c), false},
      {"select on c < 1", select(lt(c, b.constant(1)), b.constant(10), x * 20.0), false},
      {"not, and, or", select(b.op(ExprOp::Or, b.op(ExprOp::Not, lt(c, b.constant(1))), eq(c, b.constant(0))),
                              x, -x), false},
      {"abs", abs(c - 1.25) * x, false},
      {"min", min(x, c), false},
      {"max", max(x * 0.5, c), false},
      {"division by c - 1.25", 1.0 / (c - 1.25), true},
      {"sqrt of c - 1.25", sqrt(c - 1.25), true},
      {"log of c - 1.25", log(c - 1.25), true},
      {"tan near its pole", tan(c * 1.2566370614359172), true},  // 1.25 * that is pi/2
      {"(c - x)^2: the joint error", (c - x) * (c - x), false},     // f64 0, f32 x^2
      {"x 1e20 1e20: the tangent overflows f32", (x * 1e20) * 1e20, true},
  };
  for (const Case& k : cases) {
    std::string error;
    const std::uint32_t out[1] = {k.e.id};
    auto p = Program::compile(b.graph, out, 1, error);
    ASSERT_TRUE(p) << k.what << ": " << error;
    int unbounded = 0, checked = 0;
    for (int i = -300; i <= 300; ++i) {
      const double at[1] = {i / 100.0 + (i % 7) * 1e-3};
      checked += check_bound(b.graph, out, *p, 0, at, 1, unbounded, k.what);
    }
    const double at[1] = {1.25};
    std::vector<Dual> v(1);
    std::vector<Err> err(1);
    p->bound(Point{0, at}, v, err);
    EXPECT_EQ(err[0].unbounded, k.unbounded_at_125) << k.what;
    for (double extra : {0.0, 1.0}) {  // the reported points: (c - x)^2 at 1, the overflow at 0
      const double pt[1] = {extra};
      checked += check_bound(b.graph, out, *p, 0, pt, 1, unbounded, k.what);
    }
    // A pole within reach at every point of the sweep leaves the whole sweep to the
    // CPU; a threshold never does.
    if (k.unbounded_at_125)
      EXPECT_GT(checked + unbounded, 600) << k.what;
    else
      EXPECT_EQ(checked, 603) << k.what;
  }
}

/// Mod's bound holds for its kernel form (K8's: the quotient's floor, then the sign step)
/// away from and at multiples of the divisor, for either sign of it, a divisor that
/// varies (its tangent jumps with the side), an operand whose f32 error reaches a
/// multiple, and quotients up to where the bound gives up (2^22).
TEST(F32Bound, ModCoversItsKernelForm) {
  Builder b;
  const E x = b.param(0);
  auto mod = [&](E a, E d) { return b.op(ExprOp::Mod, a, d); };
  const E c = (b.constant(1e8) + x) - 1e8;  // x, cancelled in f32
  struct Case {
    const char* what;
    E e;
    double multiple;  // the dividend's period in x, for points at and next to multiples
    bool may_be_unbounded;
  };
  const Case cases[] = {
      {"3x mod 0.7", mod(3.0 * x, b.constant(0.7)), 0.7 / 3, false},
      {"(2x + 0.1) mod -0.45", mod(2.0 * x + 0.1, b.constant(-0.45)), 0.45 / 2, false},
      {"1000.3 x mod 0.37", mod(1000.3 * x, b.constant(0.37)), 0.37 / 1000.3, false},
      {"(x + 2) mod (0.6 + 0.3 sin 2x)", mod(x + 2.0, 0.6 + 0.3 * sin(2.0 * x)), 0.3, false},
      {"-x mod x^2 + 0.5", mod(-x, x * x + 0.5), 0.25, false},
      {"cancelled mod 0.25", mod(c, b.constant(0.25)), 0.25, false},
      {"1e6 x mod 0.1: quotients past 2^22", mod(1e6 * x, b.constant(0.1)), 1e-7, true},
      // In f32 the dividend cancels to 0 at x = 7 (7 in f64): the quotient moves by 7
      // periods, the tangent by 7 b'; the divisor reaches zero at 6.
      {"((2^27 + x) - 2^27) mod (x - 6)", mod((b.constant(0x1p27) + x) - 0x1p27, x - 6.0), 1.0, true},
  };
  for (const Case& k : cases) {
    std::string error;
    const std::uint32_t out[1] = {k.e.id};
    auto p = Program::compile(b.graph, out, 1, error);
    ASSERT_TRUE(p) << k.what << ": " << error;
    int unbounded = 0, checked = 0;
    for (int i = -600; i <= 600; ++i) {
      const double at[1] = {i / 200.0 + (i % 7) * 1e-4};
      checked += check_bound(b.graph, out, *p, 0, at, 1, unbounded, k.what);
    }
    for (int j = -12; j <= 12; ++j)
      for (double nudge : {-1e-9, 0.0, 1e-9}) {
        const double at[1] = {j * k.multiple * (1 + nudge)};
        checked += check_bound(b.graph, out, *p, 0, at, 1, unbounded, k.what);
      }
    for (double extra : {7.0, 7.5, 9.0}) {
      const double at[1] = {extra};
      checked += check_bound(b.graph, out, *p, 0, at, 1, unbounded, k.what);
    }
    if (k.may_be_unbounded) {
      EXPECT_GT(unbounded, 0) << k.what;
    } else {
      EXPECT_EQ(unbounded, 0) << k.what;
    }
    EXPECT_GT(checked, 0) << k.what;
  }
  // Operands f32 holds whose product b q does not: -3 2^126 mod 2^127 is 2^126, while
  // the kernel's b floor(a / b) is -2^128, an f32 overflow. No finite bound.
  const E big = mod(b.constant(-0x3p126) + 0.0 * x, b.constant(0x1p127));
  std::string error;
  const std::uint32_t out[1] = {big.id};
  auto p = Program::compile(b.graph, out, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<Dual> v(1);
  std::vector<Err> err(1);
  const double at[1] = {0.5};
  p->bound(Point{0, at}, v, err);
  EXPECT_EQ(v[0].v, 0x1p126);
  EXPECT_TRUE(err[0].unbounded);
}

TEST(Program, CompilingEveryExpressionOfAGraphCostsTheGraphOnce) {
  // An evaluator compiles each of a package's expressions from the package's one graph, so what a
  // compile costs beyond the nodes it reaches must not grow with the graph (a table of the graph's
  // length per compile made opening a package quadratic in its length). The slots cleared over all
  // compiles and all read walks: the graph's length, once.
  Builder b;
  const E x = b.param(0);  // shared by every expression
  std::vector<std::uint32_t> outs;
  for (int i = 0; i < 2000; ++i) outs.push_back((x * double(i + 2) + b.read(std::uint32_t(i))).id);
  std::vector<double> reads(outs.size());
  for (std::size_t i = 0; i < reads.size(); ++i) reads[i] = double(i) / 8;
  // On a thread of its own, whose table starts empty: exactly the graph's length, so an operation
  // that walks past the counted table shows as 0.
  const auto cleared = [](const std::function<void()>& run) {
    std::uint64_t slots = 0;
    std::thread([&] {
      run();
      slots = NodeMarks::slots_cleared();
    }).join();
    return slots;
  };
  const auto compile_all = [&] {
    for (std::uint32_t i = 0; i < outs.size(); ++i) {
      const std::uint32_t out[1] = {outs[i]};
      std::string error;
      const auto p = Program::compile(b.graph, out, 1, error);
      ASSERT_TRUE(p) << error;
      const double at[1] = {3};
      double v = 0;
      p->evaluate(Point{0, at, reads}, std::span<double>(&v, 1));
      ASSERT_EQ(v, 3.0 * (i + 2) + reads[i]) << i;
    }
  };
  const auto read_all = [&] {
    for (std::uint32_t i = 0; i < outs.size(); ++i) {
      const std::uint32_t out[1] = {outs[i]};
      ASSERT_EQ(reads_of(b.graph, out), std::vector<std::uint32_t>{i});
    }
  };
  EXPECT_EQ(cleared(compile_all), b.graph.nodes.size());
  EXPECT_EQ(cleared(read_all), b.graph.nodes.size());
}

TEST(NodeMarks, AWalkSeesNoMarkOfAnother) {
  // Walks one after another, and one inside another, over graphs of different lengths.
  for (int k = 0; k < 3; ++k) {
    NodeMarks outer(8);
    EXPECT_TRUE(outer.mark(7));
    outer.value(7) = 70;
    {
      NodeMarks inner(20);
      EXPECT_TRUE(inner.mark(7));
      EXPECT_FALSE(inner.mark(7));
      EXPECT_TRUE(inner.mark(19));
      inner.value(7) = 1;
    }
    EXPECT_FALSE(outer.mark(7));
    EXPECT_EQ(outer.value(7), 70u);
    EXPECT_TRUE(outer.mark(0));
  }
}

}  // namespace
}  // namespace palladion::eval
