// The interval evaluator (K1.b): enclosures contain every value the f64 evaluator
// produces on random boxes, for each operation and for S5's 20 expressions, and the
// "may be discontinuous" mark sits where FD's notes put it (floor, tan, division,
// comparisons) and nowhere a function is continuous over the box; the derivative's
// enclosure holds every forward-mode derivative and every difference quotient where
// the value is marked continuous.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <random>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/plot.h"
#include "palladion/eval/testing/reference_exprs.h"

namespace palladion::eval {
namespace {

using testing::ReferenceExpr;

/// Values at the corners, edges and random interior points of a box.
std::vector<std::vector<double>> points_in(std::span<const Interval> box, std::mt19937_64& rng, int count) {
  std::vector<std::vector<double>> out;
  const std::size_t n = box.size();
  for (std::size_t corner = 0; corner < (std::size_t(1) << n); ++corner) {
    std::vector<double> p(n);
    for (std::size_t k = 0; k < n; ++k) p[k] = (corner >> k) & 1 ? box[k].hi : box[k].lo;
    out.push_back(p);
  }
  for (int i = 0; i < count; ++i) {
    std::vector<double> p(n);
    for (std::size_t k = 0; k < n; ++k) {
      const double lo = std::isfinite(box[k].lo) ? box[k].lo : std::min(box[k].hi, 0.0) - 1e6;
      const double hi = std::isfinite(box[k].hi) ? box[k].hi : std::max(lo, 0.0) + 1e6;
      std::uniform_real_distribution<double> d(lo, hi);
      p[k] = box[k].is_point() ? box[k].lo : d(rng);
      if (i % 17 == 0 && box[k].lo <= 0 && 0 <= box[k].hi) p[k] = i % 34 == 0 ? 0.0 : -0.0;
      if (i % 23 == 0 && box[k].contains(std::nearbyint(p[k]))) p[k] = std::nearbyint(p[k]);  // floor's and pow's edges
    }
    out.push_back(p);
  }
  return out;
}

/// Asserts that the program's enclosure over `box` holds every sampled value.
int check_box(const Program& p, std::span<const Interval> params, double time, std::mt19937_64& rng,
              const std::string& what) {
  std::vector<Interval> iv(p.output_count());
  p.evaluate(Box{Interval::point(time), params}, iv);
  std::vector<double> v(p.output_count());
  int failures = 0;
  for (const auto& pt : points_in(params, rng, 64)) {
    p.evaluate(Point{time, pt}, v);
    for (std::size_t k = 0; k < v.size(); ++k) {
      if (iv[k].contains(v[k])) continue;
      if (++failures <= 3)
        ADD_FAILURE() << what << " output " << k << ": " << v[k] << " at (" << pt[0] << (pt.size() > 1 ? ", " + std::to_string(pt[1]) : "")
                      << ") is outside [" << iv[k].lo << ", " << iv[k].hi << "]" << (iv[k].may_be_nan ? " (may be NaN)" : "")
                      << " over [" << params[0].lo << ", " << params[0].hi << "]";
    }
  }
  return failures;
}

Interval random_box(std::mt19937_64& rng, double lo, double hi) {
  std::uniform_real_distribution<double> d(lo, hi);
  std::uniform_real_distribution<double> w(0, 1);
  const double a = d(rng);
  const double width = std::pow(10.0, -6 + 7 * w(rng)) * (hi - lo) / 10;
  switch (rng() % 8) {
    case 0: return Interval::point(a);
    case 1: return Interval::of(-width, width);                // straddles 0
    case 2: return Interval::of(std::min(a, a + width), a + width);
    default: return Interval::of(a, std::min(hi, a + width));
  }
}

TEST(Intervals, EachOperationContainsItsSampledValues) {
  std::mt19937_64 rng(20261206);
  for (const OpRow& row : op_table()) {
    if (row.flags & (kLeaf | kLoop | kResource)) continue;  // Sampled: sampled_test's own
    Builder b;
    const E u = b.param(0), v = b.param(1), w = b.param(2);
    E out;
    if (row.op == ExprOp::Select) {
      out = select(lt(u, v), sin(w), w * w);
    } else if (row.operands[0] == Operand::Bool) {
      // Logic over comparisons, so the operands' Bool intervals vary with the box.
      const E c1 = lt(u, v), c2 = lt(v, w);
      out = row.arity == 1 ? b.op(row.op, c1) : b.op(row.op, c1, c2);
      out = select(out, u, w);
    } else if (row.result == Operand::Bool) {
      out = select(b.op(row.op, u, v), u, w);
    } else {
      out = row.arity == 1 ? b.op(row.op, u) : b.op(row.op, u, v);
    }
    std::string error;
    const std::uint32_t outputs[1] = {out.id};
    auto p = Program::compile(b.graph, outputs, 3, error);
    ASSERT_TRUE(p) << row.name << ": " << error;
    int failures = 0;
    for (int trial = 0; trial < 3000; ++trial) {
      const double range = trial % 5 == 0 ? 1e3 : 6;
      std::vector<Interval> box{random_box(rng, -range, range), random_box(rng, -range, range),
                                random_box(rng, -range, range)};
      if (trial % 50 == 0) box[0] = Interval::of(-INFINITY, box[0].hi);
      if (trial % 70 == 0) box[1] = Interval::of(box[1].lo, INFINITY);
      failures += check_box(*p, box, 0, rng, std::string(row.name));
    }
    EXPECT_EQ(failures, 0) << row.name;
  }
}

/// What an instant fixes (its time, a tracker's value, and all that is computed from them) is one
/// number, and does not widen the curve drawn at it. On whole numbers too, where a floor or a period
/// steps, and at a zero of either sign, across which an angle turns over.
TEST(Intervals, WhatAnInstantFixesIsItsValue) {
  std::mt19937_64 rng(20261223);
  std::uniform_real_distribution<double> u(-6, 6);
  for (const OpRow& row : op_table()) {
    if (row.flags & (kLeaf | kLoop | kResource) || row.op == ExprOp::Select || row.operands[0] == Operand::Bool ||
        row.result == Operand::Bool)
      continue;  // Sampled: sampled_expr_test's own
    Builder b;
    const E now = b.time(), read = b.read(0);
    const E out = row.arity == 1 ? b.op(row.op, now) : b.op(row.op, now, read);
    std::string error;
    const std::uint32_t outputs[2] = {out.id, (out * b.param(0)).id};
    auto p = Program::compile(b.graph, outputs, 1, error);
    ASSERT_TRUE(p) << row.name << ": " << error;
    for (int trial = 0; trial < 4000; ++trial) {
      const double time = trial % 2 ? std::round(u(rng)) : u(rng), at[1] = {trial % 3 ? std::round(u(rng)) : u(rng)};
      const double t[1] = {1};
      const Interval over[1] = {Interval::of(0, 1)}, reads[1] = {Interval::point(at[0])};
      double v[2];
      IntervalDual iv[2];
      p->evaluate(Point{time, t, at}, v);
      p->evaluate(Box{Interval::point(time), over, reads}, iv);
      if (!std::isfinite(v[0])) continue;
      ASSERT_TRUE(iv[0].v.lo == v[0] && iv[0].v.hi == v[0] && !iv[0].v.may_jump && !iv[0].v.may_be_nan)
          << row.name << " at (" << time << ", " << at[0] << "): " << v[0] << " in [" << iv[0].v.lo << ", " << iv[0].v.hi << "]";
      ASSERT_TRUE(iv[1].d.lo == v[0] && iv[1].d.hi == v[0]) << row.name;  // the slope of that times the parameter
    }
  }
}

TEST(Intervals, S5ExpressionsContainTheirSampledValues) {
  std::mt19937_64 rng(5);
  for (const ReferenceExpr& e : testing::reference_expressions()) {
    std::string error;
    auto p = Program::compile(e.graph, e.outputs, e.params, error);
    ASSERT_TRUE(p) << e.id << ": " << error;
    int failures = 0;
    for (int trial = 0; trial < 400; ++trial) {
      std::uniform_real_distribution<double> du(e.u0, e.u1), dv(e.v0, e.v1), w(0, 1);
      std::vector<Interval> box;
      const double a = du(rng), wu = (e.u1 - e.u0) * std::pow(10.0, -5 + 5 * w(rng));
      box.push_back(Interval::of(a, a + wu));
      if (e.params == 2) {
        const double c = dv(rng), wv = (e.v1 - e.v0) * std::pow(10.0, -5 + 5 * w(rng));
        box.push_back(Interval::of(c, c + wv));
      }
      failures += check_box(*p, box, e.time, rng, e.id);
    }
    EXPECT_EQ(failures, 0) << e.id;
  }
}

Interval over(E y, double lo, double hi);

// ---------------------------------------------------------------- composed expressions

constexpr double kSpecials[] = {0.0, -0.0, 1.0, -1.0, 0.5, 2.0, -3.0, 1.5707963267948966, 1e300, -1e-300,
                                INFINITY, -INFINITY, NAN};

/// Random scalar expressions over Params 0 and 1 and special constants, every op
/// that takes and gives numbers composed with every other, conditions included.
class RandomExprs {
 public:
  RandomExprs(Builder& b, std::mt19937_64& rng) : b_(b), rng_(rng) {}

  E number(int depth) {
    if (depth == 0 || rng_() % 5 == 0) return leaf();
    static constexpr ExprOp kUnary[] = {ExprOp::Neg,  ExprOp::Sin,  ExprOp::Cos,  ExprOp::Tan,  ExprOp::Asin,
                                        ExprOp::Acos, ExprOp::Atan, ExprOp::Sinh, ExprOp::Cosh, ExprOp::Tanh,
                                        ExprOp::Exp,  ExprOp::Log,  ExprOp::Sqrt, ExprOp::Abs,  ExprOp::Floor,
                                        ExprOp::Ceil};
    static constexpr ExprOp kBinary[] = {ExprOp::Add, ExprOp::Sub,   ExprOp::Mul, ExprOp::Div, ExprOp::Pow,
                                         ExprOp::Atan2, ExprOp::Min, ExprOp::Max, ExprOp::Mod};
    switch (rng_() % 9) {
      case 0: return select(condition(depth - 1), number(depth - 1), number(depth - 1));
      case 1:
      case 2:
      case 3: return b_.op(kUnary[rng_() % std::size(kUnary)], number(depth - 1));
      default: return b_.op(kBinary[rng_() % std::size(kBinary)], number(depth - 1), number(depth - 1));
    }
  }

  E condition(int depth) {
    static constexpr ExprOp kCompare[] = {ExprOp::Lt, ExprOp::Le, ExprOp::Eq};
    switch (depth > 0 ? rng_() % 6 : 5) {
      case 0: return b_.op(ExprOp::Not, condition(depth - 1));
      case 1: return b_.op(ExprOp::And, condition(depth - 1), condition(depth - 1));
      case 2: return b_.op(ExprOp::Or, condition(depth - 1), condition(depth - 1));
      default: return b_.op(kCompare[rng_() % std::size(kCompare)], number(depth), number(depth));
    }
  }

 private:
  E leaf() {
    switch (rng_() % 4) {
      case 0: return b_.param(0);
      case 1: return b_.param(1);
      default: return b_.constant(kSpecials[rng_() % std::size(kSpecials)]);
    }
  }

  Builder& b_;
  std::mt19937_64& rng_;
};

std::string describe(const Graph& g, std::uint32_t i) {
  const ExprNode& n = g.nodes[i];
  if (n.op == ExprOp::Const) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", n.value);
    return buf;
  }
  if (n.op == ExprOp::Param) return n.index == 0 ? "x" : "y";
  std::string s = std::string(schema::EnumNameExprOp(n.op)) + "(";
  const auto ops = n.operands();
  for (std::size_t k = 0; k < ops.size(); ++k) s += (k ? ", " : "") + describe(g, ops[k]);
  return s + ")";
}

/// A parameter's box: a point (special or not), a range between specials, a narrow
/// or wide range, one straddling or ending at zero, or an unbounded one.
Interval composed_box(std::mt19937_64& rng) {
  std::uniform_real_distribution<double> d(-4, 4);
  const double a = d(rng), c = d(rng);
  auto special = [&] {
    double v;
    do v = kSpecials[rng() % std::size(kSpecials)];
    while (std::isnan(v));
    return v;
  };
  switch (rng() % 8) {
    case 0: return Interval::point(special());
    case 1: return Interval::point(a);
    case 2: {
      const double p = special(), q = special();
      return Interval::of(std::min(p, q), std::max(p, q));
    }
    case 3: return Interval::of(-std::fabs(a) * 1e-3, std::fabs(c) * 1e-3);
    case 4: return Interval::of(rng() % 2 ? -0.0 : 0.0, std::fabs(a));
    case 5: return Interval::of(-std::fabs(a), rng() % 2 ? -0.0 : 0.0);
    case 6: return rng() % 2 ? Interval::of(a, INFINITY) : Interval::of(-INFINITY, a);
    default: return Interval::of(std::min(a, c), std::max(a, c));
  }
}

/// Every node of random composed expressions, over random boxes: each value the
/// value rule computes at a point of the box (signed zeros, infinities and NaN
/// operands from inner nodes included) lies in the node's enclosure.
TEST(Intervals, ComposedExpressionsContainTheirSampledValues) {
  std::mt19937_64 rng(20261207);
  int failures = 0, checked = 0;
  for (int trial = 0; trial < 10000 && failures < 10; ++trial) {
    Builder b;
    RandomExprs gen(b, rng);
    gen.number(1 + static_cast<int>(rng() % 6));
    std::vector<std::uint32_t> outputs;
    for (std::uint32_t i = 0; i < b.graph.nodes.size(); ++i) outputs.push_back(i);
    std::string error;
    auto p = Program::compile(b.graph, outputs, 2, error);
    ASSERT_TRUE(p) << error;
    for (int box_trial = 0; box_trial < 4; ++box_trial) {
      const std::vector<Interval> box{composed_box(rng), composed_box(rng)};
      std::vector<Interval> iv(outputs.size());
      p->evaluate(Box{Interval::point(0), box}, iv);
      std::vector<double> v(outputs.size());
      for (const auto& pt : points_in(box, rng, 24)) {
        p->evaluate(Point{0, pt}, v);
        for (std::size_t k = 0; k < v.size(); ++k) {
          ++checked;
          if (iv[k].contains(v[k])) continue;
          if (++failures <= 10)
            ADD_FAILURE() << describe(b.graph, outputs[k]) << " = " << v[k] << " at (" << pt[0] << ", " << pt[1]
                          << ") is outside [" << iv[k].lo << ", " << iv[k].hi << "]"
                          << (iv[k].may_be_nan ? " (may be NaN)" : "") << " over x in [" << box[0].lo << ", "
                          << box[0].hi << "], y in [" << box[1].lo << ", " << box[1].hi << "]";
        }
      }
    }
  }
  EXPECT_EQ(failures, 0);
  EXPECT_GT(checked, 100000);
}

/// The derivative's enclosure (with respect to Param 0, Param 1 held at a point):
/// at each sampled point the forward-mode derivative lies in it, and where the
/// value is marked continuous and defined, so does the difference quotient between
/// any two points (the mean value theorem, corners included), up to the rounding of
/// the two values.
TEST(Intervals, DerivativeEnclosuresHoldDerivativesAndDifferenceQuotients) {
  std::mt19937_64 rng(20261208);
  int failures = 0, derivatives = 0, quotients = 0;
  auto fail = [&](const Graph& g, std::uint32_t node, const std::string& what, const Interval& d,
                  const std::vector<Interval>& box) {
    if (++failures <= 10)
      ADD_FAILURE() << describe(g, node) << ": " << what << " is outside [" << d.lo << ", " << d.hi << "] over x in ["
                    << box[0].lo << ", " << box[0].hi << "], y = " << box[1].lo;
  };
  for (int trial = 0; trial < 10000 && failures < 10; ++trial) {
    Builder b;
    RandomExprs gen(b, rng);
    gen.number(1 + static_cast<int>(rng() % 6));
    std::vector<std::uint32_t> outputs;
    for (std::uint32_t i = 0; i < b.graph.nodes.size(); ++i) outputs.push_back(i);
    std::string error;
    auto p = Program::compile(b.graph, outputs, 2, error);
    ASSERT_TRUE(p) << error;
    for (int box_trial = 0; box_trial < 4; ++box_trial) {
      Interval y = composed_box(rng);
      y = Interval::point(std::isfinite(y.lo) ? y.lo : y.hi);
      const std::vector<Interval> box{composed_box(rng), y};
      std::vector<IntervalDual> iv(outputs.size());
      p->evaluate(Box{Interval::point(0), box}, iv);
      std::vector<Dual> dv(outputs.size());
      std::vector<std::pair<double, std::vector<double>>> values;
      for (auto pt : points_in(box, rng, 24)) {
        pt[1] = y.lo;  // held, its zero's sign included
        p->evaluate(Point{0, pt}, dv);
        std::vector<double> v(outputs.size());
        for (std::size_t k = 0; k < v.size(); ++k) {
          v[k] = dv[k].v;
          const Interval& d = iv[k].d;
          if (std::isnan(dv[k].d[0]) || d.may_be_nan || iv[k].v.may_be_nan) continue;
          ++derivatives;
          if (!d.contains(dv[k].d[0]))
            fail(b.graph, outputs[k], "the derivative " + std::to_string(dv[k].d[0]) + " at x = " + std::to_string(pt[0]),
                 d, box);
        }
        values.emplace_back(pt[0], std::move(v));
      }
      // The largest finite magnitude among the program's values over the box: the
      // f64 values round at that scale (1e300 - x is flat in f64 near x = 0).
      double scale = 1;
      for (const IntervalDual& e : iv)
        for (double m : {e.v.lo, e.v.hi})
          if (std::isfinite(m)) scale = std::max(scale, std::fabs(m));
      for (std::size_t i = 0; i + 1 < values.size(); ++i) {
        const auto& [x0, v0] = values[i];
        const auto& [x1, v1] = values[i + 1];
        // Points far enough apart that the values' rounding (in their
        // intermediate results too) is small beside the quotient, and no zero
        // changing sign between them: an interval does not track a zero's sign, so
        // a zero whose sign varies (x * 0) may flip a later result (atan2's cut)
        // unmarked.
        const double dx = std::fabs(x1 - x0);
        if (!std::isfinite(dx) || dx < 1e-3 * std::max({1.0, std::fabs(x0), std::fabs(x1)})) continue;
        bool flips = false;
        for (std::size_t j = 0; j < outputs.size(); ++j)
          flips |= v0[j] == 0 && v1[j] == 0 && std::signbit(v0[j]) != std::signbit(v1[j]);
        if (flips) continue;
        for (std::size_t k = 0; k < outputs.size(); ++k) {
          const IntervalDual& e = iv[k];
          if (e.v.empty() || e.v.may_jump || e.v.may_be_nan || e.d.empty() || e.d.may_be_nan) continue;
          if (!std::isfinite(v0[k]) || !std::isfinite(v1[k])) continue;
          const double q = (v1[k] - v0[k]) / (x1 - x0);
          const double slack = 1e-9 * std::max({1.0, std::fabs(q), scale / dx});
          if (!std::isfinite(q)) continue;
          ++quotients;
          if (!(e.d.lo - slack <= q && q <= e.d.hi + slack))
            fail(b.graph, outputs[k],
                 "the difference quotient " + std::to_string(q) + " over [" + std::to_string(x0) + ", " + std::to_string(x1) + "]",
                 e.d, box);
        }
      }
    }
  }
  EXPECT_EQ(failures, 0);
  EXPECT_GT(derivatives, 100000);
  EXPECT_GT(quotients, 10000);
}

/// The two reported escapes: a signed zero consumed by division, and a NaN operand
/// that pow maps to a number.
TEST(Intervals, SignedZerosAndNumbersFromNaN) {
  Builder b;
  const E x = b.param(0);
  // abs(-0.0) is +0, so 1 / abs(-0.0) is +inf.
  const E inv = 1.0 / abs(b.constant(-0.0));
  const Interval r = over(inv, 0, 0);
  EXPECT_TRUE(r.contains(INFINITY)) << r.lo << ", " << r.hi;
  // A zero point stands for both zeros: 1 / x over x = [0, 0] holds both infinities.
  const Interval z = over(1.0 / x, -0.0, -0.0);
  EXPECT_TRUE(z.contains(INFINITY) && z.contains(-INFINITY));
  // pow(NaN, 0) = 1 and pow(1, NaN) = 1.
  const E nan = sqrt(b.constant(-1));
  const Interval one = over(pow(nan, b.constant(0)), 0, 1);
  EXPECT_TRUE(one.is_point() && one.lo == 1 && !one.may_be_nan);
  EXPECT_TRUE(over(pow(b.constant(1), nan), 0, 1).contains(1.0));
  const Interval mixed = over(pow(nan, x), -1, 1);  // 1 at x = 0, NaN elsewhere
  EXPECT_TRUE(mixed.contains(1.0) && mixed.may_be_nan);
}

Interval over(E y, double lo, double hi) {
  std::string error;
  const std::uint32_t out[1] = {y.id};
  auto p = Program::compile(y.b->graph, out, 1, error);
  EXPECT_TRUE(p) << error;
  std::vector<Interval> iv(1);
  const Interval box[1] = {Interval::of(lo, hi)};
  p->evaluate(Box{Interval::point(0), box}, iv);
  return iv[0];
}

TEST(Intervals, AConstantNonIntegerPowerOfNegativeBasesIsUndefined) {
  Builder b;
  const E x = b.param(0);
  // No real value: an empty (undefined) interval, not the whole line.
  const Interval neg = over(pow(x, b.constant(0.5)), -2, -1);
  EXPECT_TRUE(neg.empty() && neg.may_be_nan && !neg.may_jump);
  // Straddling zero: the defined part's values, and NaN below zero.
  const Interval mixed = over(pow(x, b.constant(0.5)), -1, 4);
  EXPECT_TRUE(mixed.lo <= 0 && mixed.lo > -1e-300);  // rounded outward
  EXPECT_NEAR(mixed.hi, 2, 1e-15);
  EXPECT_TRUE(mixed.may_be_nan && !mixed.may_jump);
  // A varying exponent stays conservative.
  const Interval varying = over(pow(x, x), -2, -1);
  EXPECT_FALSE(varying.empty());
  // A plot of t ** 0.5 over [-1, 1] draws its defined half, as sqrt(t) does.
  const auto out = std::array<std::uint32_t, 2>{x.id, pow(x, b.constant(0.5)).id};
  std::string error;
  auto prog = Program::compile(b.graph, out, 1, error);
  ASSERT_TRUE(prog) << error;
  const Interval none[1] = {};
  const PlotBreaks breaks = plot_breaks(*prog, -1, 1, Box{Interval::point(0), none});
  EXPECT_FALSE(breaks.truncated);
  ASSERT_EQ(breaks.pieces.size(), 1u);
  EXPECT_LE(breaks.pieces[0].t0, 1e-6);
  EXPECT_EQ(breaks.pieces[0].t1, 1);
}

TEST(Intervals, DiscontinuityMarks) {
  Builder b;
  const E x = b.param(0);
  EXPECT_TRUE(over(floor(x), 0.5, 1.5).may_jump);
  EXPECT_FALSE(over(floor(x), 0.25, 0.75).may_jump);
  EXPECT_TRUE(over(b.op(ExprOp::Ceil, x), -0.5, 0.5).may_jump);
  EXPECT_TRUE(over(tan(x), 1.5, 1.6).may_jump);
  EXPECT_FALSE(over(tan(x), -1.5, 1.5).may_jump);
  EXPECT_TRUE(over(1.0 / x, -0.1, 0.1).may_jump);
  EXPECT_FALSE(over(1.0 / x, 0.1, 0.2).may_jump);
  EXPECT_TRUE(over(select(lt(x, b.constant(0)), x, x + 1.0), -1, 1).may_jump);
  EXPECT_FALSE(over(select(lt(x, b.constant(0)), x, x + 1.0), 1, 2).may_jump);
  EXPECT_FALSE(over(sin(x) * x + exp(x), -3, 3).may_jump);
  EXPECT_FALSE(over(abs(x), -1, 1).may_jump);  // a kink, not a jump
  EXPECT_FALSE(over(floor(x) * 0.0, -3, 3).may_jump);  // constant over the box
  // The atan2 cut along the negative x axis.
  EXPECT_TRUE(over(b.op(ExprOp::Atan2, x, b.constant(-1)), -0.1, 0.1).may_jump);
  EXPECT_FALSE(over(b.op(ExprOp::Atan2, x, b.constant(1)), -0.1, 0.1).may_jump);
  // Outside a domain: may be NaN; wholly outside: no value at all.
  EXPECT_TRUE(over(sqrt(x), -1, 1).may_be_nan);
  EXPECT_TRUE(over(sqrt(x), -2, -1).empty());
  EXPECT_FALSE(over(sqrt(x), 0, 1).may_be_nan);
}

/// Mod's enclosure is exact (the end values) where the box holds no multiple of the
/// divisor, and the period's hull, marked may_jump, where it may cross one.
TEST(Intervals, ModIsExactBetweenMultiples) {
  Builder b;
  const E x = b.param(0);
  auto mod = [&](E a, E d) { return b.op(ExprOp::Mod, a, d); };
  auto exact = [](const Interval& r, double lo, double hi) {
    return r.lo == lo && r.hi == hi && !r.may_jump && !r.may_be_nan;
  };
  EXPECT_TRUE(exact(over(mod(x, b.constant(0.7)), 0.1, 0.6), 0.1, 0.6));
  const Interval across = over(mod(x, b.constant(0.7)), 0.6, 0.8);
  EXPECT_TRUE(across.may_jump && across.lo == 0 && across.hi == 0.7);
  EXPECT_TRUE(exact(over(mod(x, b.constant(-1)), 1.25, 1.75), -0.75, -0.25));  // a negative divisor
  EXPECT_TRUE(over(mod(x, b.constant(-1)), 0.75, 1.25).may_jump);
  EXPECT_TRUE(exact(over(mod(x, b.constant(1)), -0.0, 0.5), 0, 0.5));   // ends at a multiple, from its side
  EXPECT_TRUE(over(mod(x, b.constant(1)), -0.5, -0.0).may_jump);         // reaches zero from below: 0.5 .. 1, then 0
  EXPECT_TRUE(exact(over(mod(x, b.constant(-1)), -0.5, 0.0), -0.5, 0));  // the other side, for b < 0
  EXPECT_TRUE(exact(over(mod(x, b.constant(1)), 0x1p48 + 0.25, 0x1p48 + 0.5), 0.25, 0.5));  // a large quotient
  EXPECT_TRUE(exact(over(mod(x, b.constant(3)), 0x3p51 + 1, 0x3p51 + 2), 1, 2));  // near 2^53, exact
  EXPECT_TRUE(over(mod(x, b.constant(0.5)), 0x1p52, 0x1p52 + 4).may_jump);  // past 2^53: a period
  // Opposite signs: fmod + b rounds to b itself, which the enclosure holds.
  EXPECT_TRUE(over(mod(x, b.constant(1)), -1e-20, -1e-21).contains(1.0));
  EXPECT_TRUE(over(mod(x, b.constant(1)), -1e-20, 0.5).contains(1.0));
  EXPECT_TRUE(over(mod(x, b.constant(-1)), 1e-21, 1e-20).contains(-1.0));
  // Across a multiple that ends the box on the dividend's negative side: Python's
  // remainder jumps from near b to 0 at -2 (fmod's -0.25 .. -0 does not).
  const Interval wrap = over(mod(x, b.constant(2)), -2.25, -2);
  EXPECT_TRUE(wrap.may_jump && wrap.contains(1.75) && wrap.contains(0));
  // An infinite divisor: the dividend where the signs agree, the divisor where not.
  EXPECT_TRUE(exact(over(mod(x, b.constant(INFINITY)), 1, 2), 1, 2));
  EXPECT_TRUE(over(mod(x, b.constant(INFINITY)), -2, -1).is_point());
  EXPECT_TRUE(over(mod(x, b.constant(INFINITY)), -1, 1).may_jump);
  // A zero dividend over a divisor that keeps one sign is zero.
  EXPECT_TRUE(exact(over(mod(b.constant(0), x + 1.0), 1, 2), 0, 0));
  // A varying divisor: 3 mod x = 3 - x while x is in (1.5, 3].
  EXPECT_TRUE(exact(over(mod(b.constant(3), x), 1.6, 2.9), 3 - 2.9, 3 - 1.6));
  EXPECT_TRUE(over(mod(b.constant(3), x), 1.4, 1.6).may_jump);
  const Interval zero = over(mod(b.constant(1), x), -0.1, 0.1);  // the divisor reaches zero
  EXPECT_TRUE(zero.may_jump && zero.may_be_nan && zero.lo == -0.1 && zero.hi == 0.1);
  // The derivative: the dividend's, and -k for a varying divisor (3 - x has slope -1).
  std::string error;
  const E y = mod(b.constant(3), x), z = mod(3.0 * x, b.constant(0.7));
  const std::uint32_t out[2] = {y.id, z.id};
  auto p = Program::compile(b.graph, out, 1, error);
  ASSERT_TRUE(p) << error;
  std::vector<IntervalDual> iv(2);
  const Interval box[1] = {Interval::of(1.55, 1.6)};  // 3x in [4.65, 4.8], between 6 and 7 periods
  p->evaluate(Box{Interval::point(0), box}, iv);
  EXPECT_EQ(iv[0].d.lo, -1);
  EXPECT_EQ(iv[0].d.hi, -1);
  EXPECT_EQ(iv[1].d.lo, 3);
  EXPECT_EQ(iv[1].d.hi, 3);
}

TEST(Intervals, TimeAndReadsAreRanges) {
  Builder b;
  const E y = b.time() * b.read(0) + b.param(0);
  std::string error;
  const std::uint32_t out[1] = {y.id};
  auto p = Program::compile(b.graph, out, 1, error);
  ASSERT_TRUE(p) << error;
  const Interval reads[1] = {Interval::of(0, 2)}, params[1] = {Interval::of(-1, 1)};
  std::vector<Interval> iv(1);
  p->evaluate(Box{Interval::of(1, 3), params, reads}, iv);
  EXPECT_EQ(iv[0].lo, -1);
  EXPECT_EQ(iv[0].hi, 7);
}

}  // namespace
}  // namespace palladion::eval
