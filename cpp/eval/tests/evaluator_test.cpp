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

#include "palladion/eval/expr_program.h"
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
  auto p = Program::compile(e.graph, e.outputs, e.params, 0, error);
  EXPECT_TRUE(p) << e.id << ": " << error;
  return std::move(*p);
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
/// 1e-6 * max(1, |d|).
void check_derivative(const Program& p, std::span<const double> at, int axis, double time, const std::string& what,
                      FdStats& stats) {
  const std::size_t n = p.output_count();
  std::vector<double> params(at.begin(), at.end());
  Decisions taken;
  taken.near_margin = INFINITY;
  std::vector<Dual> d(n);
  p.evaluate(Point{time, {}, params}, d, &taken);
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
    p.evaluate(Box{Interval::point(time), {}, box}, iv);
    bool clean = true;
    for (const Interval& v : iv) clean &= !v.may_jump && !v.may_be_nan && !v.empty();
    if (clean) break;
  }
  std::vector<double> q = params;
  std::vector<Dual> tmp(n);
  for (std::size_t o = 0; o < n; ++o) {
    if (!std::isfinite(d[o].d[axis]) || !std::isfinite(d[o].v)) continue;
    auto f = [&](double s) {
      q[axis] = s;
      Decisions fd = forced;
      p.evaluate(Point{time, {}, q}, tmp, &fd);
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
    EXPECT_LE(std::fabs(fd - want), 1e-6 * std::max(1.0, std::fabs(want)))
        << what << " output " << o << " d/dp" << axis << " at (" << at[0] << (at.size() > 1 ? ", " + std::to_string(at[1]) : "")
        << "): forward mode " << want << ", finite differences " << fd << " (+-" << err << ")";
  }
}

TEST(Derivatives, S5ExpressionsAgreeWithFiniteDifferences) {
  for (const ReferenceExpr& e : testing::reference_expressions()) {
    const Program p = compile(e);
    FdStats stats;
    for (const auto& s : testing::grid_points(e)) {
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
    if (row.flags & (kLeaf | kLoop)) continue;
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
    auto p = Program::compile(b.graph, outputs, 2, 0, error);
    ASSERT_TRUE(p) << row.name << ": " << error;
    // Domains where each op is defined and smooth.
    double lo = -3, hi = 3;
    if (row.op == ExprOp::Asin || row.op == ExprOp::Acos) lo = -0.95, hi = 0.95;
    if (row.op == ExprOp::Log || row.op == ExprOp::Sqrt || row.op == ExprOp::Pow) lo = 0.1, hi = 3;
    std::uniform_real_distribution<double> dist(lo, hi);
    FdStats stats;
    for (int i = 0; i < 400; ++i) {
      const std::vector<double> at{dist(rng), dist(rng)};
      for (int axis = 0; axis < 2; ++axis) check_derivative(*p, at, axis, 0, std::string(row.name), stats);
    }
    EXPECT_GT(stats.checked, 600) << row.name;
    EXPECT_LE(stats.unresolved, 8) << row.name;
  }
}

TEST(Evaluators, AgreeOnValuesBitForBit) {
  for (const ReferenceExpr& e : testing::reference_expressions()) {
    const Program p = compile(e);
    std::vector<double> v(3);
    std::vector<Dual> d(3), bv(3);
    std::vector<Err> be(3);
    for (const auto& s : testing::sample_points(e)) {
      const Point pt{e.time, {}, std::span<const double>(s.data(), e.params)};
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
  auto p = Program::compile(b.graph, out, 1, 0, error);
  ASSERT_TRUE(p) << error;
  const double at[1] = {std::nextafter(2.0, 0.0)};
  Decisions d;
  d.near_margin = 1.0 / 65536;
  std::vector<Dual> r(1);
  p->evaluate(Point{0, {}, at}, r, &d);
  ASSERT_EQ(d.near.size(), 2u);  // floor near 2, abs near 0
  EXPECT_EQ(r[0].v, 1.0 + (2.0 - at[0]));
  // Forcing floor to its upper side gives the right-hand limit's branch.
  Decisions f;
  for (const NearDecision& n : d.near)
    if (n.at.node == b.graph.nodes[y.id].a) f.forced.push_back({n.at, 1});
  ASSERT_EQ(f.forced.size(), 1u);
  p->evaluate(Point{0, {}, at}, r, &f);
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
    facts_ = validate(g, 0, error);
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
      case ExprOp::Abs: un(std::fabs(A.v), A.v < 0 ? -1.0f : 1.0f); break;
      case ExprOp::Floor: o.v = std::floor(A.v); break;
      case ExprOp::Min: o = A.v < B.v ? A : B; break;
      case ExprOp::Max: o = B.v < A.v ? A : B; break;
      case ExprOp::Lt: o.v = A.v < B.v; break;
      case ExprOp::Eq: o.v = A.v == B.v; break;
      case ExprOp::Select: o = A.v != 0 ? B : C; break;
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

TEST(F32Bound, HoldsForAnF32EvaluationOnTheCpu) {
  std::vector<ReferenceExpr> exprs = testing::reference_expressions();
  exprs.push_back(testing::epicycles(200));
  for (const ReferenceExpr& e : exprs) {
    const Program p = compile(e);
    std::vector<Dual> v(3);
    std::vector<Err> err(3);
    int checked = 0;
    for (const auto& s : testing::sample_points(e)) {
      const std::span<const double> at(s.data(), e.params);
      Decisions near;
      near.near_margin = 1.0 / 65536;  // S5's NEAR_REL: a decision at its threshold may flip in f32
      p.bound(Point{e.time, {}, at}, v, err, &near);
      if (!near.near.empty()) continue;
      const F32Eval f(e.graph, e.time, at);
      for (int k = 0; k < 3; ++k) {
        const F32& g = f[e.outputs[k]];
        if (!std::isfinite(v[k].v) || !std::isfinite(g.v)) continue;
        ++checked;
        // A first-order bound for the loosest GPU paths holds for a correctly
        // rounded f32 evaluation (S5's check then widens its tolerance to 2x it).
        EXPECT_LE(std::fabs(double(g.v) - v[k].v), err[k].v)
            << e.id << " output " << k << " at " << s[0] << ", " << s[1];
        for (std::uint32_t t = 0; t < e.params; ++t) {
          if (!std::isfinite(v[k].d[t]) || !std::isfinite(g.d[t]) || !std::isfinite(err[k].d[t])) continue;
          EXPECT_LE(std::fabs(double(g.d[t]) - v[k].d[t]), err[k].d[t])
              << e.id << " output " << k << " d/dp" << t << " at " << s[0] << ", " << s[1];
        }
      }
    }
    EXPECT_GT(checked, 0) << e.id;
  }
}

}  // namespace
}  // namespace palladion::eval
