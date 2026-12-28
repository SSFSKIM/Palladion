// A program on a line (src/expr_line.h) gives the program's own numbers: the values bit for bit,
// the enclosures end for end and mark for mark (a zero end may differ in sign), over the
// reference expressions, a sum whose terms a tracker switches on, and random graphs of every op. What
// differs in the last bits is left out there and held by itself: the enclosures of sine and cosine,
// and sums of tables read at one place against the sum of the reads.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <random>
#include <string>

#include "../src/expr_line.h"
#include "../src/line_lanes.h"
#include "palladion/eval/scales.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/formula/steps.h"

namespace palladion::eval {
namespace {

bool same(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b) || (std::isnan(a) && std::isnan(b));
}
bool same(const Interval& a, const Interval& b) {
  auto end = [](double p, double q) { return p == q || (std::isnan(p) && std::isnan(q)); };
  return end(a.lo, b.lo) && end(a.hi, b.hi) && a.may_jump == b.may_jump && a.may_be_nan == b.may_be_nan;
}

/// With the table's scalar rules for sine, cosine and their enclosures.
line::Kernels by_the_rules(const line::Kernels& kernels = line::kernels()) {
  line::Kernels k = kernels;
  k.sine = nullptr, k.sine_points = nullptr;
  return k;
}

/// `program` and its line over [lo, hi], at 150 points and over 150 neighbouring, nested and wide
/// boxes: more than one batch. The boxes are of all reads within `wide` of `reads`, where that isn't 0.
::testing::AssertionResult agrees(const Program& program, double seconds, std::vector<double> reads, double lo, double hi,
                                  std::size_t* ops = nullptr, double wide = 0) {
  const line::Kernels rules = by_the_rules();
  const line::Instead exact(rules);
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
  bool refused = false;  // an operation has no form in binary32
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
  if (!line) return out.wrong = "no such line", out;
  if (!line->knots_f32(t, got.data())) return out.refused = true, out;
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

// A zero has no sign there, and the angle of (-1, -0) is -pi: the bound says that it may be a turn away.
TEST(LineProgram, InBinary32AnAngleOnItsCutIsATurnAway) {
  Builder b;
  const E t = b.param(0), y = b.constant(0) * t;  // -0 before 0
  const std::uint32_t out[1] = {b.op(ExprOp::Atan2, y, b.constant(-1)).id};
  const Off o = off_f32(compiled(b.graph, out), 0, {}, -1, 1);
  EXPECT_EQ(o.wrong, "");
  EXPECT_GT(o.most, 6);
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
  const auto scale = std::make_shared<const ScaleReading>(ScaleReading{
      std::make_shared<const ColourScale>(std::vector<ColourScale::Stop>{{0, {0, 0, 1}}, {.5, {1, 1, 0}}, {.5, {0, 1, 0}}, {1, {1, 0, 0}}},
                                          schema::Interpolation::OkLab, schema::ScaleSpacing::Even, std::nullopt), 1});
  for (int round = 0; round < 4000; ++round) {
    Graph g;
    g.tables[0] = table;
    g.scales[0] = scale;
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
      if (row.flags & (kLeaf | kLoop | kOfGrid | kOfKernel)) continue;  // Field: field_leaf_test's own
      ExprNode n{row.op};
      std::uint32_t* const in[3] = {&n.a, &n.b, &n.c};
      for (int j = 0; j < row.arity; ++j) {
        const auto& from = row.operands[j] == Operand::Bool ? truths : numbers;
        // Near the end more often, so that graphs are deep.
        *in[j] = from[below(2) ? from.size() - 1 - below(std::min<std::size_t>(from.size(), 4)) : below(from.size())];
      }
      n.type = row.result == Operand::Bool ? ExprType::Bool : ExprType::F64;
      if (row.op == ExprOp::Sampled) n.resource = 0;
      if (row.op == ExprOp::Random && below(2)) n.b = numbers[below(numbers.size())];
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
    if (o.refused) {
      EXPECT_TRUE(std::ranges::any_of(g.nodes, [](const ExprNode& n) { return !(op_row(n.op).flags & kLeaf) && n.op != ExprOp::Sampled && !formula::f32_has_step(std::uint32_t(n.op)); }))
          << "round " << round << ": every operation has a step";
    }
    judged += o.judged;
  }
  EXPECT_GT(judged, 1'000'000);
  for (const OpRow& row : op_table())
    if (!(row.flags & (kLeaf | kLoop | kOfGrid | kOfKernel))) EXPECT_GT(used[static_cast<std::size_t>(row.op)], 100) << row.name;
}

TEST(LineLanes, EveryBuildOfTheKernelsGivesTheSameBits) {
  const line::Kernels* const base = line::kernels_named("base");
  ASSERT_TRUE(base);
  std::mt19937_64 random(9);
  const auto table = std::make_shared<const SampledTable>(SampledTable{-3, 3, 2, {0.5, 1, -1, 3, 2, 3, 1.5, 0.25, 0.25, 1, 1, 2}});
  const auto below = [&](int n) { return int(random() % std::uint64_t(n)); };
  int builds = 0;
  for (const char* name : {"avx2", "avx512"}) {
    const line::Kernels* const build = line::kernels_named(name);
    if (!build) continue;
    ++builds;
    for (int round = 0; round < 400; ++round) {
      Builder b;
      std::vector<E> made{b.param(0), b.read(0), b.constant(0.75), b.constant(-3)};
      for (int k = 0; k < 16; ++k) {
        const E x = made[std::size_t(below(int(made.size())))], y = made[std::size_t(made.size() - 1 - std::size_t(below(3)))];
        switch (below(9)) {
          case 0: made.push_back(x + y); break;
          case 1: made.push_back(x - y); break;
          case 2: case 3: made.push_back(x * y); break;
          case 4: made.push_back(x / y); break;
          case 5: made.push_back(sin(y)); break;
          case 6: made.push_back(cos(y)); break;
          case 7: made.push_back(b.sampled(table, 0, y, std::uint32_t(below(2)))); break;
          default: made.push_back(exp(-(y * y))); break;
        }
      }
      const std::uint32_t out[2] = {made[made.size() - 2].id, made.back().id};
      const Program p = compiled(b.graph, out);
      const std::vector<double> reads{double(below(9)) / 4 - 1};
      const Interval around[1] = {Interval::of(reads[0] - 0.25, reads[0] + 0.25)};
      std::vector<double> lo, hi;
      for (int i = 0; i < 77; ++i) lo.push_back(-4 + 8 * (double(random() % 1000003) / 1000003)), hi.push_back(lo.back() + std::ldexp(1.0, -below(12)));
      const auto all = [&](const line::Kernels& kernels) {
        const line::Instead with(kernels, true);
        std::vector<double> v(4 * lo.size() + 2 * lo.size());
        std::vector<Jet> jets(4 * lo.size());
        auto line = LineProgram::make(p, 0, reads, -4, 5), box = LineProgram::make(p, 0, reads, -4, 5, around);
        line->knots(lo, v.data()), line->points(hi, v.data() + 4 * lo.size());
        line->jets(lo, hi, jets.data()), box->jets(lo, hi, jets.data() + 2 * lo.size());
        for (const Jet& j : jets) v.insert(v.end(), {j.e.v.lo, j.e.v.hi, j.e.d.lo, j.e.d.hi, j.bend, j.twist});
        return v;
      };
      const std::vector<double> want = all(*base), got = all(*build);
      ASSERT_EQ(want.size(), got.size());
      for (std::size_t i = 0; i < want.size(); ++i) ASSERT_TRUE(same(got[i], want[i])) << name << ", round " << round << ", number " << i << ": " << got[i] << ", not " << want[i];
    }
  }
#if defined(__x86_64__)
  EXPECT_GE(builds, 1);
#endif
}

TEST(LineLanes, SineAndCosineAreWithinAnUlpOfTheLibrarys) {
  const line::Kernels& k = line::kernels();
  std::mt19937_64 random(4);
  double worst = 0, largest = 0;
  for (int round = 0; round < 20000; ++round) {
    alignas(64) double x[2 * line::kLanes], s[2 * line::kLanes], c[2 * line::kLanes];
    const double size = std::ldexp(1.0, int(random() % 48) - 22);
    for (std::size_t i = 0; i < line::kLanes; ++i) {
      x[i] = size * (double(random()) * 0x1p-63 - 1), x[line::kLanes + i] = 1;
      if (round % 3 == 0) x[i] = std::nearbyint(x[i]) * 1.5707963267948966;  // beside a turn, where one of them is nearly 0
      if (round % 101 == 0 && i < 6) x[i] = std::array<double, 6>{0.0, -0.0, INFINITY, -INFINITY, NAN, 1e300}[i];
    }
    k.sine_points(s, x, true, true, line::kLanes), k.sine_points(c, x, false, true, line::kLanes);
    for (std::size_t i = 0; i < line::kLanes; ++i) {
      ASSERT_TRUE(same(s[i], op_row(ExprOp::Sin).value(x + i, {}))) << x[i];
      ASSERT_TRUE(same(c[i], op_row(ExprOp::Cos).value(x + i, {}))) << x[i];
      const double sine = std::sin(x[i]), cosine = std::cos(x[i]);
      if (!std::isfinite(x[i])) {
        ASSERT_TRUE(std::isnan(s[i]) && std::isnan(c[i])) << x[i];
        continue;
      }
      largest = std::max(largest, std::abs(x[i]));
      ASSERT_TRUE(std::signbit(x[i]) == std::signbit(s[i]) || x[i] != 0);
      const auto ulps = [](double got, double want) { return std::abs(got - want) / (std::nextafter(std::abs(want), INFINITY) - std::abs(want)); };
      worst = std::max({worst, ulps(s[i], sine), ulps(c[i], cosine)});
      ASSERT_LE(worst, 1) << x[i];
      EXPECT_EQ(s[line::kLanes + i], c[i]);  // the slopes
      EXPECT_EQ(c[line::kLanes + i], -s[i]);
    }
  }
  EXPECT_GT(largest, 1e6);
}

TEST(LineLanes, TheEnclosureOfASineHoldsItsValuesAndIsAsTightAsTheRules) {
  Builder b;
  const E t = b.param(0);
  const std::uint32_t out[2] = {sin(t).id, cos(t).id};
  const Program p = compiled(b.graph, out);
  std::mt19937_64 random(6);
  auto line = LineProgram::make(p, 0, {}, -1e7, 1e7);
  const line::Kernels rules = by_the_rules();
  for (int round = 0; round < 300; ++round) {
    std::vector<double> lo, hi;
    for (int i = 0; i < 64; ++i) {
      const double size = std::ldexp(1.0, int(random() % 26) - 3);
      lo.push_back(size * (double(random()) * 0x1p-63 - 1));
      if (i % 4 == 0) lo.back() = std::nearbyint(lo.back()) * 1.5707963267948966;
      hi.push_back(lo.back() + std::ldexp(double(random() % 1024 + 1), -int(random() % 20) - 5));
    }
    std::vector<IntervalDual> got(128), want(128);
    line->enclose(lo, hi, got.data());
    {
      const line::Instead exact(rules);
      line->enclose(lo, hi, want.data());
    }
    for (std::size_t i = 0; i < 128; ++i) {
      const Interval &g = got[i].v, &w = want[i].v;
      ASSERT_NEAR(g.lo, w.lo, 0x1p-50) << lo[i % 64] << " " << hi[i % 64];
      ASSERT_NEAR(g.hi, w.hi, 0x1p-50) << lo[i % 64] << " " << hi[i % 64];
      for (const double share : {0.0, 0.3, 1.0}) {
        const double x = lo[i % 64] + (hi[i % 64] - lo[i % 64]) * share, v = i < 64 ? std::sin(x) : std::cos(x);
        if (x <= hi[i % 64]) ASSERT_TRUE(g.lo <= v && v <= g.hi) << x;
      }
    }
  }
}

/// A sum of reads of tables, at a few places and times numbers, constants and values of the instant, among other terms.
struct Field {
  Builder b;
  E sum;
  std::size_t reads = 0;
};
Field random_field(std::mt19937& random, bool finite) {
  Field f;
  Builder& b = f.b;
  const auto below = [&](int n) { return int(random() % std::uint32_t(n)); };
  const auto number = [&] { return (below(41) - 20) / 8.0; };
  std::vector<std::shared_ptr<const SampledTable>> tables;
  for (int k = 0; k < 3; ++k) {
    SampledTable t{-2 + 0.5 * (k / 2), 3, std::uint32_t(k == 0 ? 24 : 1 + below(5)), {}};
    const int count = k < 2 ? 40 : 7 + below(30);
    for (int i = 0; i < count * int(t.dims); ++i) t.values.push_back(number() * (finite || below(200) ? 1 : 5e307));
    tables.push_back(std::make_shared<const SampledTable>(std::move(t)));
  }
  const E t = b.param(0), places[3] = {t, 0.5 * t + b.read(2), sin(t)};
  const auto term = [&]() -> E {
    if (below(8) == 0) return below(2) ? cos(3 * t) : b.constant(number());
    const int k = below(3);
    ++f.reads;
    return b.sampled(tables[std::size_t(k)], std::uint32_t(k), places[below(4) ? 0 : below(3)], std::uint32_t(below(int(tables[std::size_t(k)]->dims))));
  };
  std::vector<E> kept;  // read again further on
  E sum = term();
  for (int k = 0, n = 2 + below(60); k < n; ++k) {
    E x = below(12) || kept.empty() ? term() : kept[std::size_t(below(int(kept.size())))];
    switch (below(6)) {
      case 0: x = x * b.constant(number()); break;
      case 1: x = b.read(0) * x; break;
      case 2: x = x * sin(b.read(1) + k); break;
      case 3: x = x / b.constant(below(2) ? 3 : -0.75); break;
      case 4: x = -(x - b.read(1)); break;
      default: break;
    }
    if (below(10) == 0) kept.push_back(x);
    sum = below(3) ? sum + x : below(2) ? sum - x : x - sum;
    if (below(25) == 0) sum = 0.5 * sum, kept.push_back(sum);
  }
  f.sum = sum;
  return f;
}

// The sum is one table there too.
TEST(LineProgram, InBinary32ASumOfTablesIsOneTable) {
  std::mt19937 random(22);
  std::size_t reads = 0, left = 0, judged = 0;
  for (int round = 0; round < 1500; ++round) {
    Field f = random_field(random, true);
    const std::uint32_t out[2] = {f.sum.id, (f.sum * f.sum).id};
    const Program p = compiled(f.b.graph, out);
    const std::vector<double> at{double(random() % 17) / 4 - 2, double(random() % 9), 0.25};
    const double lo = -3 + double(random() % 8) / 2, hi = lo + std::ldexp(4.0, -int(random() % 5));
    reads += f.reads, left += LineProgram::make(p, 0, at, lo, hi)->table_reads();
    const Off o = off_f32(p, 0, at, lo, hi);
    ASSERT_EQ(o.wrong, "") << "round " << round;
    judged += std::size_t(o.judged);
  }
  EXPECT_LT(3 * left, reads);
  EXPECT_GT(judged, 1'000'000u);
}

// An operation that has no step has no number, and a line that holds one says so.
TEST(LineProgram, InBinary32AnOperationWithoutAStepIsRefused) {
  const formula::F32Knot half{0.5f, 1};
  for (std::uint32_t op = 0; op < 256; ++op) EXPECT_EQ(formula::f32_has_step(op), !std::isnan(formula::f32_step(op, half, half, half).v)) << op;
  // A column's value in the row that the curve's parameter picks.
  Builder b;
  const std::uint32_t out[1] = {b.column(0, b.param(0)).id};
  const auto line = LineProgram::make(compiled(b.graph, out), 0, {}, 0, 1);
  ASSERT_TRUE(line);
  const float t[1] = {0.5f};
  float got[2] = {7, 7};
  EXPECT_FALSE(line->knots_f32(t, got));
  EXPECT_EQ(got[0], 7);
}

TEST(LineProgram, ASumOfTablesReadAtOnePlaceIsOneTable) {
  std::mt19937 random(21);
  std::size_t reads = 0, left = 0;
  for (int round = 0; round < 1500; ++round) {
    Field f = random_field(random, true);
    const std::uint32_t out[2] = {f.sum.id, (f.sum * f.sum).id};
    const Program p = compiled(f.b.graph, out);
    const std::vector<double> at{double(random() % 17) / 4 - 2, double(random() % 9), 0.25};
    const double wide = std::ldexp(1.0, -int(random() % 6));
    std::vector<Interval> around;
    for (const double v : at) around.push_back(Interval::of(v - wide, v + wide));
    const double lo = -3 + double(random() % 8) / 2, hi = lo + std::ldexp(4.0, -int(random() % 5));
    auto line = LineProgram::make(p, 0, at, lo, hi), box = LineProgram::make(p, 0, at, lo, hi, around);
    ASSERT_TRUE(line && box);
    reads += f.reads, left += line->table_reads();
    const std::size_t n = 70;
    std::vector<double> t(n), from(n), to(n), knots(4 * n), points(2 * n);
    for (std::size_t i = 0; i < n; ++i) {
      t[i] = lo + (hi - lo) * double(i) / double(n - 1);
      from[i] = lo + (hi - lo) * double(random() % 1000) / 1000, to[i] = std::min(hi, from[i] + (hi - lo) * std::ldexp(1.0, -int(random() % 12)));
    }
    line->knots(t, knots.data()), line->points(t, points.data());
    for (std::size_t i = 0; i < n; ++i) {
      Dual want[2];
      p.evaluate(Point{0, std::span<const double>(&t[i], 1), at}, want);
      ASSERT_NEAR(knots[i], want[0].v, 1e-9) << "round " << round << " at " << t[i];
      ASSERT_NEAR(points[i], want[0].v, 1e-9);
      // At a sample either side's slope is a right one.
      if (std::abs(knots[2 * n + i] - want[0].d[0]) > 1e-8 * (1 + std::abs(want[0].d[0]))) {
        Dual beside[2];
        bool held = false;
        for (const double step : {-1e-9, 1e-9}) {
          const double u = t[i] + step;
          p.evaluate(Point{0, std::span<const double>(&u, 1), at}, beside);
          held = held || std::abs(knots[2 * n + i] - beside[0].d[0]) < 1e-4 * (1 + std::abs(beside[0].d[0]));
        }
        ASSERT_TRUE(held) << "round " << round << " at " << t[i] << ": " << knots[2 * n + i] << ", not " << want[0].d[0];
      }
    }
    // The enclosures hold the values, over any reads in the box, and are no wider than those of the reads one by one.
    std::vector<IntervalDual> one(2 * n), many(2 * n), apart(2 * n);
    line->enclose(from, to, one.data()), box->enclose(from, to, many.data());
    {
      const line::Instead exact(line::kernels());
      auto each = LineProgram::make(p, 0, at, lo, hi);
      each->enclose(from, to, apart.data());
    }
    for (std::size_t i = 0; i < n; ++i) {
      ASSERT_FALSE(one[i].v.may_jump || one[i].v.may_be_nan || many[i].v.may_jump);
      EXPECT_LE(one[i].v.hi - one[i].v.lo, apart[i].v.hi - apart[i].v.lo + 1e-9) << "round " << round;
      for (int k = 0; k < 4; ++k) {
        const double x[1] = {from[i] + (to[i] - from[i]) * k / 3};
        std::vector<double> reads = at;
        double v[2];
        p.evaluate(Point{0, x, reads}, std::span<double>(v));
        ASSERT_TRUE(one[i].v.lo - 1e-9 <= v[0] && v[0] <= one[i].v.hi + 1e-9) << "round " << round << " over " << from[i] << " " << to[i];
        for (std::size_t r = 0; r < reads.size(); ++r) reads[r] += wide * (double(random() % 201) / 100 - 1);
        p.evaluate(Point{0, x, reads}, std::span<double>(v));
        ASSERT_TRUE(many[i].v.lo - 1e-9 <= v[0] && v[0] <= many[i].v.hi + 1e-9) << "round " << round << " over " << from[i] << " " << to[i];
      }
    }
  }
  EXPECT_LT(3 * left, reads);  // some thirty reads a sum, of three grids at three places
}

TEST(LineProgram, ASumOfTablesIsAddedInItsOwnOrder) {
  // Wherever its tables lie in memory, and however the rest of a scene has its nodes numbered.
  constexpr int kTables = 12;
  const auto bits_of = [&](bool turned) {
    const auto block = std::make_shared<std::vector<SampledTable>>(std::size_t(kTables));
    std::mt19937 random(5);
    Builder b;
    const E t = b.param(0);
    E places[2];
    for (const int k : turned ? std::array{1, 0} : std::array{0, 1}) places[k] = k ? 0.5 * t + 0.3 : 0.9 * t;
    E sum = b.constant(0.1);
    for (int k = 0; k < kTables; ++k) {
      SampledTable& table = (*block)[std::size_t(turned ? kTables - 1 - k : k)];
      table = {-2, 3, 1, {}};
      for (int i = 0; i < 40; ++i) table.values.push_back(std::uniform_real_distribution<double>(-1, 1)(random));
      sum = sum + b.sampled({block, &table}, std::uint32_t(k), places[k % 3 == 0]) * b.constant(0.1 * (k + 1));
    }
    const std::uint32_t out[1] = {sum.id};
    const Program p = compiled(b.graph, out);
    auto line = LineProgram::make(p, 0, {}, -2, 3);
    EXPECT_EQ(line->table_reads(), 2u);
    std::vector<double> at, bits(400);
    for (int i = 0; i < 200; ++i) at.push_back(-2 + 0.025 * i);
    line->knots(at, bits.data());
    return bits;
  };
  EXPECT_EQ(bits_of(false), bits_of(true));
}

TEST(LineProgram, ASumOfTablesThatOverflowsIsLeftAsItIs) {
  std::mt19937 random(22);
  int beyond = 0;
  for (int round = 0; round < 300; ++round) {
    Field f = random_field(random, false);
    const std::uint32_t out[1] = {f.sum.id};
    const Program p = compiled(f.b.graph, out);
    const std::vector<double> at{2, 1, 0.25};
    auto line = LineProgram::make(p, 0, at, -2, 3);
    ASSERT_TRUE(line);
    for (int i = 0; i <= 50; ++i) {
      const double t[1] = {-2 + i * 0.1};
      double got[1], want[1];
      line->points(t, got);
      p.evaluate(Point{0, t, at}, std::span<double>(want));
      beyond += !std::isfinite(want[0]);
      // Finite wherever the reads one by one are; the numbers may differ, as a small term beside such a one is lost or not.
      ASSERT_TRUE(std::isfinite(got[0]) || !std::isfinite(want[0])) << "round " << round;
    }
  }
  EXPECT_GT(beyond, 0);
}

}  // namespace
}  // namespace palladion::eval
