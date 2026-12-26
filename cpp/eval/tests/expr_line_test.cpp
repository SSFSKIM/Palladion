// A program on a line (src/expr_line.h) gives the program's own numbers: the values bit for bit,
// the enclosures end for end and mark for mark (a zero end may differ in sign), over the
// reference expressions, a sum whose terms a tracker switches on, and random graphs of every op.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <random>

#include "../src/expr_line.h"
#include "palladion/eval/testing/reference_exprs.h"

namespace palladion::eval {
namespace {

bool same(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b) || (std::isnan(a) && std::isnan(b));
}
bool same(const Interval& a, const Interval& b) {
  auto end = [](double p, double q) { return p == q || (std::isnan(p) && std::isnan(q)); };
  return end(a.lo, b.lo) && end(a.hi, b.hi) && a.may_jump == b.may_jump && a.may_be_nan == b.may_be_nan;
}

/// `program` and its line over [lo, hi], at 150 points and over 150 neighbouring, nested and wide
/// boxes: more than one batch. The boxes are of all reads within `wide` of `reads`, where that isn't 0.
::testing::AssertionResult agrees(const Program& program, double seconds, std::vector<double> reads, double lo, double hi,
                                  std::size_t* ops = nullptr, double wide = 0) {
  std::vector<Interval> read_box;
  for (double v : reads) read_box.push_back(Interval::of(v - wide, v + wide));
  auto line = LineProgram::make(program, seconds, reads, lo, hi, wide > 0 ? read_box : std::span<const Interval>{});
  if (!line) return ::testing::AssertionFailure() << "too long to write out";
  if (ops) *ops = line->op_count();
  const std::size_t n = 150, m = program.output_count();
  std::vector<double> t(n), from(n), to(n), got(n * m), want(m);
  for (std::size_t i = 0; i < n; ++i) {
    t[i] = i + 1 == n ? hi : lo + (hi - lo) * double(i) / double(n - 1);
    from[i] = i < 100 ? lo + (hi - lo) * double(i) / 100 : i < 140 ? lo : t[i];
    to[i] = i < 100 ? lo + (hi - lo) * double(i + 1) / 100 : i < 140 ? lo + (hi - lo) * std::ldexp(1.0, -int(i - 100)) : t[i];
  }
  line->points(t, got.data());
  std::vector<IntervalDual> got_box(n * m), want_box(m);
  line->enclose(from, to, got_box.data());
  for (std::size_t i = 0; i < n; ++i) {
    program.evaluate(Point{seconds, std::span<const double>(&t[i], 1), reads}, want);
    const Interval range[1] = {Interval::of(from[i], to[i])};
    program.evaluate(Box{Interval::point(seconds), range, read_box}, want_box);
    for (std::size_t k = 0; k < m; ++k) {
      if (!same(got[k * n + i], want[k]))
        return ::testing::AssertionFailure() << "output " << k << " at " << t[i] << ": " << got[k * n + i] << ", not " << want[k];
      const IntervalDual &g = got_box[k * n + i], &w = want_box[k];
      if (!same(g.v, w.v) || !same(g.d, w.d))
        return ::testing::AssertionFailure()
               << "output " << k << " over [" << from[i] << ", " << to[i] << "]: [" << g.v.lo << ", " << g.v.hi << "] '["
               << g.d.lo << ", " << g.d.hi << "], not [" << w.v.lo << ", " << w.v.hi << "] '[" << w.d.lo << ", " << w.d.hi
               << "]; marks " << g.v.may_jump << g.v.may_be_nan << g.d.may_jump << g.d.may_be_nan << ", not " << w.v.may_jump
               << w.v.may_be_nan << w.d.may_jump << w.d.may_be_nan;
    }
  }
  return ::testing::AssertionSuccess();
}

/// `program`'s line in binary32 lies as near the program's numbers as the table's own bound on such an evaluation says, in value
/// and in slope, at 500 parameters. Points without a bound (a threshold's or a pole's reach) are left out.
constexpr double kFlushed = 0x1p-100;  // what a step's own parts may lose as denormals, which the bound doesn't count
struct Off {
  int judged = 0;
  double most = 0;  // the largest error met, in value
  std::string wrong;
};
Off off_f32(const Program& program, double seconds, const std::vector<double>& reads, double lo, double hi) {
  Off out;
  auto line = LineProgram::make(program, seconds, reads, lo, hi);
  const std::size_t n = 500, m = program.output_count();
  std::vector<float> t(n), got(2 * n * m);
  for (std::size_t i = 0; i < n; ++i) t[i] = float(lo + (hi - lo) * double(i) / double(n - 1));
  if (!line || !line->knots_f32(t, got.data())) return out.wrong = "no such line", out;
  std::vector<Dual> want(m);
  std::vector<Err> bound(m);
  for (std::size_t i = 0; i < n; ++i) {
    const double at = t[i];
    program.bound(Point{seconds, std::span<const double>(&at, 1), reads}, want, bound);
    for (std::size_t k = 0; k < m; ++k) {
      if (bound[k].unbounded || !std::isfinite(want[k].v)) continue;
      const double v = got[k * n + i], d = got[(m + k) * n + i], ev = std::fabs(v - want[k].v), ed = std::fabs(d - want[k].d[0]);
      ++out.judged;
      if (!(ev <= bound[k].v + kFlushed) || !(ed <= bound[k].d[0] + kFlushed)) {
        char text[300];
        std::snprintf(text, sizeof text, "output %zu at %.9g: %.9g for %.17g (%.3g), slope %.9g for %.17g (%.3g)", k, at, v, want[k].v, bound[k].v, d,
                      want[k].d[0], bound[k].d[0]);
        return out.wrong = text, out;
      }
      out.most = std::max(out.most, ev);
    }
  }
  return out;
}

Program compiled(const Graph& g, std::span<const std::uint32_t> outputs) {
  std::string error;
  auto p = Program::compile(g, outputs, 1, error);
  EXPECT_TRUE(p) << error;
  return std::move(*p);
}

TEST(LineProgram, TheReferenceCurvesAreTheProgramsOwn) {
  int compared = 0;
  auto exprs = testing::reference_expressions();
  exprs.push_back(testing::epicycles(200));
  for (const auto& e : exprs) {
    if (e.params != 1) continue;
    EXPECT_TRUE(agrees(compiled(e.graph, e.outputs), e.time, {}, e.u0, e.u1)) << e.id;
    ++compared;
  }
  EXPECT_GE(compared, 12);
}

/// sum over i < most of clip(count - i, 0, 1) sin((2 i + 1) t) / (2 i + 1), count a read.
std::uint32_t partial_sum(Graph& g, std::uint32_t t, std::uint32_t most) {
  auto put = [&](ExprNode n) {
    g.nodes.push_back(std::move(n));
    return static_cast<std::uint32_t>(g.nodes.size() - 1);
  };
  auto op = [&](ExprOp o, std::uint32_t a, std::uint32_t b = kNone) { return put({o, ExprType::F64, a, b}); };
  auto number = [&](double v) { return put({ExprOp::Const, ExprType::F64, kNone, kNone, kNone, v}); };
  const auto count = put({ExprOp::Read}), zero = number(0), one = number(1), two = number(2);
  const auto i = put({ExprOp::LoopIndex}), so_far = put({ExprOp::LoopState});
  const auto part = op(ExprOp::Min, op(ExprOp::Max, op(ExprOp::Sub, count, i), zero), one);
  const auto n = op(ExprOp::Add, op(ExprOp::Mul, two, i), one);
  const auto term = op(ExprOp::Div, op(ExprOp::Mul, part, op(ExprOp::Sin, op(ExprOp::Mul, n, t))), n);
  const auto next = op(ExprOp::Add, so_far, term);
  const auto loop = put({ExprOp::Loop, ExprType::Tuple, kNone, kNone, kNone, 0, most, {zero, next}});
  return put({ExprOp::LoopResult, ExprType::F64, loop});
}

TEST(LineProgram, InBinary32LiesWithinTheTablesBound) {
  auto exprs = testing::reference_expressions();
  exprs.push_back(testing::epicycles(200));
  for (const auto& e : exprs) {
    if (e.params != 1) continue;
    const Off o = off_f32(compiled(e.graph, e.outputs), e.time, {}, e.u0, e.u1);
    EXPECT_EQ(o.wrong, "") << e.id << ", " << e.formula;
    EXPECT_GT(o.judged, 700) << e.id;
    if (e.id != "E04" && e.id != "E05") EXPECT_LT(o.most, 3e-6) << e.id << ", " << e.formula;  // but tan's and 1/x's poles
  }
}

// A share of two bells, e^-(t-1)^2 / (e^-(t-1)^2 + e^-(t+1)^2): far out both are tiny, and their quotient isn't.
TEST(LineProgram, InBinary32TinyNumbersAreKept) {
  Graph g;
  const auto put = [&](ExprNode n) {
    g.nodes.push_back(std::move(n));
    return static_cast<std::uint32_t>(g.nodes.size() - 1);
  };
  const auto t = put({ExprOp::Param}), one = put({ExprOp::Const, ExprType::F64, kNone, kNone, kNone, 1});
  const auto bell = [&](ExprOp side) {
    const auto x = put({side, ExprType::F64, t, one}), square = put({ExprOp::Mul, ExprType::F64, x, x});
    return put({ExprOp::Exp, ExprType::F64, put({ExprOp::Neg, ExprType::F64, square})});
  };
  const auto p = bell(ExprOp::Sub), q = bell(ExprOp::Add), sum = put({ExprOp::Add, ExprType::F64, p, q});
  const std::uint32_t out[1] = {put({ExprOp::Div, ExprType::F64, p, sum})};
  const Off o = off_f32(compiled(g, out), 0, {}, -12, 12);
  EXPECT_EQ(o.wrong, "");
  EXPECT_GT(o.judged, 420);  // but where both leave binary32's range
}

TEST(LineProgram, TermsThatAreZeroAtTheInstantCostNothing) {
  Graph g;
  g.nodes.push_back({ExprOp::Param});
  const std::uint32_t out[2] = {0, partial_sum(g, 0, 160)};
  const Program p = compiled(g, out);
  std::size_t ops = 0;
  EXPECT_TRUE(agrees(p, 0, {10.5}, -0.6, 7, &ops));
  EXPECT_LE(ops, 11u * 5);
  EXPECT_TRUE(agrees(p, 0, {160}, -0.6, 7, &ops));
  EXPECT_LE(ops, 160u * 5);
  EXPECT_GE(ops, 160u * 4);
  // A term is not 0 where what it multiplies may be infinite.
  EXPECT_TRUE(agrees(p, 0, {10}, -INFINITY, INFINITY));
}

TEST(LineProgram, AnEnclosureThatOverflowsKeepsItsMarks) {
  // Over the wide boxes a part is unmarked and infinite at one end: 0 times it, and its sine, may be NaN.
  Graph g;
  auto put = [&](ExprNode n) {
    g.nodes.push_back(std::move(n));
    return static_cast<std::uint32_t>(g.nodes.size() - 1);
  };
  const auto t = put({ExprOp::Param});
  auto number = [&](double v) { return put({ExprOp::Const, ExprType::F64, kNone, kNone, kNone, v}); };
  const auto grown = put({ExprOp::Exp, ExprType::F64, t}), far = put({ExprOp::Mul, ExprType::F64, number(1e308), t});
  const auto none = put({ExprOp::Sub, ExprType::F64, t, t});  // [0, 0] at a point, and not a constant
  const std::uint32_t out[] = {put({ExprOp::Mul, ExprType::F64, number(0), grown}), put({ExprOp::Sin, ExprType::F64, far}),
                               put({ExprOp::Cos, ExprType::F64, far}), put({ExprOp::Mul, ExprType::F64, none, far}),
                               put({ExprOp::Div, ExprType::F64, far, number(1e10)}), put({ExprOp::Neg, ExprType::F64, far})};
  const Program p = compiled(g, out);
  // Only the last box of its batch overflows, at one end: any other would send the batch to the rules.
  EXPECT_TRUE(agrees(p, 0, {}, 0, 709.9)) << "exp";
  EXPECT_TRUE(agrees(p, 0, {}, 0, 1.8)) << "1e308 t";
  EXPECT_TRUE(agrees(p, 0, {}, 0, 1000));
}

TEST(LineProgram, RandomGraphsOfEveryOperation) {
  std::mt19937 random(5);
  auto below = [&](std::size_t n) { return std::uniform_int_distribution<std::size_t>(0, n - 1)(random); };
  std::vector<int> used(op_table().size(), 0);
  const auto table = std::make_shared<const SampledTable>(SampledTable{-1, 2, 1, {0.5, -1, 3, 3, 0.25}});
  long judged = 0;
  for (int round = 0; round < 4000; ++round) {
    Graph g;
    g.tables[0] = table;
    std::vector<std::uint32_t> numbers, truths;
    auto put = [&](ExprNode n) {
      (n.type == ExprType::Bool ? truths : numbers).push_back(static_cast<std::uint32_t>(g.nodes.size()));
      g.nodes.push_back(std::move(n));
    };
    put({ExprOp::Param});
    put({ExprOp::Time});
    put({ExprOp::Read});
    constexpr double kConstants[] = {0, -0.0, 1, 2, -1, 0.5, 3, 1e-8, 1e300, 1e308, -2.5, 1e-19, -1e-30, 3e-38};
    for (int k = 0; k < 4; ++k) put({ExprOp::Const, ExprType::F64, kNone, kNone, kNone, kConstants[below(std::size(kConstants))]});
    put({ExprOp::Const, ExprType::Bool, kNone, kNone, kNone, double(below(2))});
    for (int k = 0; k < 14; ++k) {
      const OpRow& row = op_table()[below(op_table().size())];
      if (row.flags & (kLeaf | kLoop | kOfGrid)) continue;  // Field: field_leaf_test's own
      ExprNode n{row.op};
      std::uint32_t* const in[3] = {&n.a, &n.b, &n.c};
      for (int j = 0; j < row.arity; ++j) {
        const auto& from = row.operands[j] == Operand::Bool ? truths : numbers;
        // Near the end more often, so that graphs are deep.
        *in[j] = from[below(2) ? from.size() - 1 - below(std::min<std::size_t>(from.size(), 4)) : below(from.size())];
      }
      n.type = row.result == Operand::Bool ? ExprType::Bool : ExprType::F64;
      if (row.op == ExprOp::Sampled) n.resource = 0;
      ++used[static_cast<std::size_t>(row.op)];
      put(std::move(n));
    }
    const std::uint32_t out[2] = {numbers.back(), truths.back()};
    const double at = double(int(below(9)) - 4) / 2, width = std::ldexp(1.0, int(below(17)) - 6);
    const Program p = compiled(g, out);
    const double seconds = double(below(5)) / 2, read = double(int(below(7)) - 3);
    ASSERT_TRUE(agrees(p, seconds, {read}, at, at + width)) << "round " << round;
    ASSERT_TRUE(agrees(p, seconds, {read}, at, at + width, nullptr, std::ldexp(1.0, int(below(8)) - 6))) << "round " << round << ", over reads";
    const Off o = off_f32(p, seconds, {read}, at, at + width);
    ASSERT_EQ(o.wrong, "") << "round " << round;
    judged += o.judged;
  }
  EXPECT_GT(judged, 2'000'000);
  for (const OpRow& row : op_table())
    if (!(row.flags & (kLeaf | kLoop | kOfGrid))) EXPECT_GT(used[static_cast<std::size_t>(row.op)], 100) << row.name;
}

}  // namespace
}  // namespace palladion::eval
