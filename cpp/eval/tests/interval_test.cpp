// The interval evaluator (K1.b): enclosures contain every value the f64 evaluator
// produces on random boxes, for each operation and for S5's 20 expressions, and the
// "may be discontinuous" mark sits where FD's notes put it (floor, tan, division,
// comparisons) and nowhere a function is continuous over the box.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "palladion/eval/expr_program.h"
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
  p.evaluate(Box{Interval::point(time), {}, params}, iv);
  std::vector<double> v(p.output_count());
  int failures = 0;
  for (const auto& pt : points_in(params, rng, 64)) {
    p.evaluate(Point{time, {}, pt}, v);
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
    if (row.flags & (kLeaf | kLoop)) continue;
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
    auto p = Program::compile(b.graph, outputs, 3, 0, error);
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

TEST(Intervals, S5ExpressionsContainTheirSampledValues) {
  std::mt19937_64 rng(5);
  for (const ReferenceExpr& e : testing::reference_expressions()) {
    std::string error;
    auto p = Program::compile(e.graph, e.outputs, e.params, 0, error);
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

Interval over(E y, double lo, double hi) {
  std::string error;
  const std::uint32_t out[1] = {y.id};
  auto p = Program::compile(y.b->graph, out, 1, 0, error);
  EXPECT_TRUE(p) << error;
  std::vector<Interval> iv(1);
  const Interval box[1] = {Interval::of(lo, hi)};
  p->evaluate(Box{Interval::point(0), {}, box}, iv);
  return iv[0];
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

TEST(Intervals, TimeAndRuntimeInputsAreRanges) {
  Builder b;
  const E y = b.time() * b.runtime_input(0) + b.param(0);
  std::string error;
  const std::uint32_t out[1] = {y.id};
  auto p = Program::compile(b.graph, out, 1, 1, error);
  ASSERT_TRUE(p) << error;
  const Interval inputs[1] = {Interval::of(0, 2)}, params[1] = {Interval::of(-1, 1)};
  std::vector<Interval> iv(1);
  p->evaluate(Box{Interval::of(1, 3), inputs, params}, iv);
  EXPECT_EQ(iv[0].lo, -1);
  EXPECT_EQ(iv[0].hi, 7);
}

}  // namespace
}  // namespace palladion::eval
