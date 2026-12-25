// The operation table of FD4: every ExprOp of the schema has a row with its four
// CPU rules (and a decision rule exactly when it is a decision op), and the rules
// agree with each other where they overlap.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <random>
#include <set>
#include <utility>
#include <vector>

#include "palladion/eval/expr_ops.h"

namespace palladion::eval {
namespace {

TEST(OpTable, EveryOpHasEveryRule) {
  const auto& values = schema::EnumValuesExprOp();
  ASSERT_EQ(std::size_t(std::ranges::count_if(op_table(), [](const OpRow& r) { return !(r.flags & kOfKernel); })), std::size(values)) << "an ExprOp without a row, or a row without an ExprOp";
  for (ExprOp op : values) {
    const OpRow* row = find_op(static_cast<std::uint32_t>(op));
    ASSERT_NE(row, nullptr) << schema::EnumNameExprOp(op);
    EXPECT_EQ(row->op, op);
    EXPECT_EQ(row->name, schema::EnumNameExprOp(op));
    EXPECT_NE(row->value, nullptr) << row->name << " has no value rule";
    EXPECT_NE(row->derivative, nullptr) << row->name << " has no derivative rule";
    EXPECT_NE(row->interval, nullptr) << row->name << " has no interval rule";
    EXPECT_NE(row->f32_bound, nullptr) << row->name << " has no f32 error-bound rule";
    EXPECT_NE(row->interval_derivative, nullptr) << row->name << " has no interval derivative rule";
    EXPECT_EQ(row->decide != nullptr, (row->flags & kDecision) != 0) << row->name;
    EXPECT_LE(row->arity, 3);
    if (row->flags & kLeaf) EXPECT_EQ(row->arity, 0) << row->name;
  }
  EXPECT_EQ(find_op(static_cast<std::uint32_t>(op_table().size())), nullptr);
}

TEST(OpTable, IdsAreStable) {
  // K8's lowering table and tape key on these ids (schema comment).
  EXPECT_EQ(int(ExprOp::Const), 0);
  EXPECT_EQ(int(ExprOp::Add), 3);
  EXPECT_EQ(int(ExprOp::Sqrt), 21);
  EXPECT_EQ(int(ExprOp::Select), 33);
  EXPECT_EQ(int(ExprOp::LoopIndex), 34);
  EXPECT_EQ(int(ExprOp::LoopResult), 37);
  EXPECT_EQ(int(ExprOp::Read), 38);
  EXPECT_EQ(int(ExprOp::Mod), 39);
}

bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

/// The derivative rule's value is the value rule's, bit for bit, and a decision
/// rule's side reproduces the natural value when forced.
TEST(OpTable, RulesAgreeOnValues) {
  std::mt19937_64 rng(20261206);
  const double specials[] = {0.0, -0.0, 1.0, -1.0, 0.5, 2.0, -2.5, 3.0, 1e300, -1e-300, INFINITY, -INFINITY, NAN, 1.5707963267948966};
  std::uniform_real_distribution<double> wide(-10, 10);
  for (const OpRow& row : op_table()) {
    if (row.flags & (kLeaf | kLoop | kOfGrid | kOfKernel)) continue;  // Field: field_leaf_test's own
    for (int trial = 0; trial < 2000; ++trial) {
      double x[3];
      for (int k = 0; k < 3; ++k) {
        x[k] = trial % 3 == 0 ? specials[rng() % std::size(specials)] : wide(rng);
        if (row.operands[k] == Operand::Bool || (k == 0 && row.op == ExprOp::Select)) x[k] = double(rng() % 2);
      }
      const OpContext ctx;
      const double v = row.value(x, ctx);
      Dual d[3];
      for (int k = 0; k < 3; ++k) d[k].v = x[k];
      EXPECT_TRUE(same(row.derivative(d, ctx).v, v)) << row.name << "(" << x[0] << ", " << x[1] << ")";
      if (row.decide) {
        const Decision dec = row.decide(x);
        OpContext forced;
        forced.side = dec.side;
        EXPECT_TRUE(same(row.value(x, forced), v) || std::isnan(x[0]) || std::isnan(x[1]))
            << row.name << " forced to its natural side at (" << x[0] << ", " << x[1] << ")";
      }
    }
  }
}

double mod(double a, double b) {
  const double x[2] = {a, b};
  return op_row(ExprOp::Mod).value(x, OpContext{});
}

/// Mod is Python's % on floats (NumPy's np.mod): the divisor's sign, fmod's remainder,
/// plus b rounded once for opposite signs.
/// The expected values are CPython's, in hex. A rewrite as a - b * floor(a / b) gives
/// other answers on this grid; that form is computed here under K0's floating-point rule
/// (-ffp-contract=off, cmake/Palladion.cmake), which keeps it from becoming an fma.
TEST(OpTable, ModIsPythonsRemainder) {
  struct Case {
    double a, b, want;
  };
  const Case cases[] = {
      {0x1.0000000000000p+0, 0x1.999999999999ap-4, 0x1.9999999999996p-4},    // 1.0 % 0.1
      {-0x1.0000000000000p+0, 0x1.999999999999ap-4, 0x1.0000000000000p-54},
      {0x1.0000000000000p+0, -0x1.999999999999ap-4, -0x1.0000000000000p-54},
      {-0x1.0000000000000p+0, -0x1.999999999999ap-4, -0x1.9999999999996p-4},
      {0x1.0cccccccccccdp+1, 0x1.6666666666666p-1, 0x1.0000000000000p-52},    // 2.1 % 0.7, next to a multiple
      {0x1.3333333333333p-2, 0x1.999999999999ap-4, 0x1.9999999999998p-4},    // 0.3 % 0.1
      {7, 3, 1},
      {-7, 3, 2},
      {7, -3, -2},
      {-7, -3, -1},
      {0.0, -3, -0.0},  // a zero takes the divisor's sign
      {-0.0, 3, 0.0},
      {6, -3, -0.0},
      {-6, 3, 0.0},
      {-0x1.79ca10c924223p-67, 1, 1},  // -1e-20 % 1: fmod + 1 rounds to the divisor
      {0x1.79ca10c924223p-67, -1, -1},
      {0x1.7e43c8800759cp+996, 3, 0},                             // a huge quotient
      {-0x1.7e43c8800759cp+996, 7, 6},
      {0x1.0f0cf064dd592p+73, 0x1.999999999999ap-4, 0x1.672aed0bb7b38p-4},  // 1e22 % 0.1
      {0x1.d6f34547df3b6p+26, 0x1.0624dd2f1a9fcp-10, 0x1.06246b6681608p-10},
      {0x1.0000000000001p+53, 3, 1},
      {0x0.0000000000001p-1022, 1, 0x0.0000000000001p-1022},  // a tiny quotient
      {-0x0.0000000000001p-1022, 1, 1},
      {1, INFINITY, 1},  // an infinite divisor: the dividend, or the divisor where the signs differ
      {-1, INFINITY, INFINITY},
      {1, -INFINITY, -INFINITY},
      {-0.0, INFINITY, 0.0},
  };
  int naive_differs = 0;
  for (const Case& c : cases) {
    EXPECT_TRUE(same(mod(c.a, c.b), c.want)) << c.a << " % " << c.b << ": " << mod(c.a, c.b) << ", Python " << c.want;
    naive_differs += !same(c.a - c.b * std::floor(c.a / c.b), c.want);
  }
  EXPECT_GE(naive_differs, 10);
  // NumPy's NaN where the divisor is zero (Python raises), and fmod's for an infinite dividend.
  for (double a : {1.0, -1.0, 0.0, double(INFINITY)}) {
    EXPECT_TRUE(std::isnan(mod(a, 0.0)));
    EXPECT_TRUE(std::isnan(mod(a, -0.0)));
  }
  EXPECT_TRUE(std::isnan(mod(INFINITY, 3)));
  EXPECT_TRUE(std::isnan(mod(-INFINITY, INFINITY)));
  EXPECT_TRUE(std::isnan(mod(NAN, 3)));
  EXPECT_TRUE(std::isnan(mod(3, NAN)));
}

/// What V6 (a number's digits) relies on: for finite a >= 0 and b > 0, both integers
/// below 2^53, Mod is the exact remainder, in [0, b). Ratios near 2^52 included. (On
/// such operands a - b * floor(a / b) happens to be exact as well: the quotient's
/// rounding never reaches the next integer. The grid above is what tells the forms apart.)
TEST(OpTable, ModOfIntegersBelowTwoToThe53IsExact) {
  constexpr std::uint64_t kTop = std::uint64_t(1) << 53;
  std::vector<std::pair<std::uint64_t, std::uint64_t>> pairs = {
      {kTop - 1, 1}, {kTop - 1, 2}, {kTop - 1, 3}, {kTop - 3, 2}, {kTop / 2, 3}, {kTop / 2 + 1, 7},
      {kTop - 1, kTop - 2}, {kTop - 2, kTop - 1}, {0, 5}, {5, 5}, {4, 5}, {999999999999999, 10},
      {123456789012345, 1000}, {kTop - 1, 10}};
  std::mt19937_64 rng(20261207);
  for (int i = 0; i < 200000; ++i) {
    const std::uint64_t a = rng() % kTop;
    const int bits = 1 + static_cast<int>(rng() % 53);
    const std::uint64_t b = 1 + rng() % ((std::uint64_t(1) << bits) - 1);
    pairs.emplace_back(a, b);
    pairs.emplace_back(kTop - 1 - rng() % 1000, 1 + rng() % 3);  // quotients near 2^52
  }
  int failures = 0;
  for (const auto& [a, b] : pairs) {
    const double r = mod(static_cast<double>(a), static_cast<double>(b));
    const bool ok = r == static_cast<double>(a % b) && !std::signbit(r) && r < static_cast<double>(b);
    if (!ok && ++failures <= 5) ADD_FAILURE() << a << " % " << b << ": " << r << ", exact " << a % b;
  }
  EXPECT_EQ(failures, 0);
}

/// Mod's derivative a' - k b' takes k, the quotient's floor, without losing it to
/// overflow or to rounding: k = -2 for -1.5e308 mod 1e308, 3333333333333333 for
/// 1e16 mod 3 (where (a - r) / b rounds to the even neighbour), and moved by one
/// for a forced side.
TEST(OpTable, ModDerivativeTakesTheQuotientsFloor) {
  const OpRow& row = op_row(ExprOp::Mod);
  auto slope_in_b = [&](double a, double b, int side) {
    Dual x[2];
    x[0].v = a;
    x[1].v = b;
    x[1].d[0] = 1;
    OpContext n;
    n.side = side;
    return row.derivative(x, n).d[0];
  };
  EXPECT_EQ(slope_in_b(-1.5e308, 1e308, -1), 2);
  EXPECT_EQ(slope_in_b(1e16, 3, -1), -3333333333333333.0);
  EXPECT_EQ(slope_in_b(7, 3, -1), -2);
  EXPECT_EQ(slope_in_b(-7, 3, -1), 3);
  EXPECT_EQ(slope_in_b(-1e-20, 1, -1), 1);  // r = 1, k = -1
  EXPECT_EQ(slope_in_b(-0x1p-1074, 1, -1), 1);  // the quotient underflows to -0; k is still -1
  EXPECT_EQ(slope_in_b(0x3p52 + 2, 3, -1), -0x1p52);  // a / b rounds to 2^52 + 1; k is 2^52
  // A quotient past f64's range: k b' without forming k (2^1010 mod 3 2^-30 is 2^-30).
  {
    Dual x[2];
    x[0].v = 0x1p1010;
    x[1].v = x[1].d[0] = 0x3p-30;  // b' = b: the tangent is -(a - r)
    EXPECT_EQ(row.derivative(x, OpContext{}).d[0], -0x1p1010);
    x[0].v = 0x1p-959;  // a subnormal divisor: b' / b leaves f64's range, k b' does not
    x[1].v = 0x1p-1023;
    x[1].d[0] = 2;
    EXPECT_EQ(row.derivative(x, OpContext{}).d[0], -0x1p65);
  }
  // The forced side from fmod: -1 mod 1e20 is 1e20 (rounded), its other side -1.
  const double rounded[2] = {-1, 1e20};
  EXPECT_EQ(row.value(rounded, OpContext{}), 1e20);
  OpContext other;
  other.side = 1 - row.decide(rounded).side;
  EXPECT_EQ(row.value(rounded, other), -1);
  // Forced two periods' worth from fmod: -(2^1023 - ulp) mod 2^1023 forced to side 0.
  const double huge[2] = {std::nextafter(-0x1p1023, 0.0), 0x1p1023};
  other.side = 1 - row.decide(huge).side;
  EXPECT_TRUE(std::isfinite(row.value(huge, other)));
  const double near[2] = {6.0000001, 3};  // past 2 periods; forced to the far side, k = 1
  const int natural = row.decide(near).side;
  EXPECT_EQ(slope_in_b(near[0], near[1], natural), -2);
  EXPECT_EQ(slope_in_b(near[0], near[1], 1 - natural), -1);
}

TEST(OpTable, MinimumAndMaximumAreNumPys) {
  const OpContext ctx;
  const double neg_first[2] = {-0.0, 0.0}, pos_first[2] = {0.0, -0.0};
  const OpRow &mn = op_row(ExprOp::Min), &mx = op_row(ExprOp::Max);
  EXPECT_TRUE(std::signbit(mn.value(neg_first, ctx)));
  EXPECT_TRUE(std::signbit(mn.value(pos_first, ctx)));
  EXPECT_FALSE(std::signbit(mx.value(neg_first, ctx)));
  EXPECT_FALSE(std::signbit(mx.value(pos_first, ctx)));
  const double nan_first[2] = {NAN, 1.0}, nan_second[2] = {1.0, NAN};
  EXPECT_TRUE(std::isnan(mn.value(nan_first, ctx)));
  EXPECT_TRUE(std::isnan(mn.value(nan_second, ctx)));
  EXPECT_TRUE(std::isnan(mx.value(nan_first, ctx)));
  EXPECT_TRUE(std::isnan(mx.value(nan_second, ctx)));
}

TEST(OpTable, AZeroTangentStaysZero) {
  // sqrt at 0 and tan at its pole have infinite derivative factors; a constant
  // operand still contributes nothing.
  const OpContext ctx;
  for (ExprOp op : {ExprOp::Sqrt, ExprOp::Log, ExprOp::Asin, ExprOp::Acos}) {
    Dual x;
    x.v = op == ExprOp::Sqrt || op == ExprOp::Log ? 0.0 : 1.0;
    const Dual r = op_row(op).derivative(&x, ctx);
    for (double d : r.d) EXPECT_EQ(d, 0.0) << op_row(op).name;
  }
  Dual xs[2];
  xs[0].v = 0.0;
  xs[1].v = 0.5;  // pow(0, 0.5) with constant operands
  for (double d : op_row(ExprOp::Pow).derivative(xs, ctx).d) EXPECT_EQ(d, 0.0);
}

}  // namespace
}  // namespace palladion::eval
