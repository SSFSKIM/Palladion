// The operation table of FD4: every ExprOp of the schema has a row with its four
// CPU rules (and a decision rule exactly when it is a decision op), and the rules
// agree with each other where they overlap.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <random>
#include <set>

#include "palladion/eval/expr_ops.h"

namespace palladion::eval {
namespace {

TEST(OpTable, EveryOpHasEveryRule) {
  const auto& values = schema::EnumValuesExprOp();
  ASSERT_EQ(op_table().size(), std::size(values)) << "an ExprOp without a row, or a row without an ExprOp";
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
  EXPECT_EQ(find_op(static_cast<std::uint32_t>(std::size(values))), nullptr);
}

TEST(OpTable, IdsAreStable) {
  // K8's lowering table keys on these ids; they are append-only (schema comment).
  EXPECT_EQ(int(ExprOp::Const), 0);
  EXPECT_EQ(int(ExprOp::Add), 4);
  EXPECT_EQ(int(ExprOp::Sqrt), 22);
  EXPECT_EQ(int(ExprOp::Select), 34);
  EXPECT_EQ(int(ExprOp::LoopIndex), 35);
  EXPECT_EQ(int(ExprOp::LoopResult), 38);
}

bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

/// The derivative rule's value is the value rule's, bit for bit, and a decision
/// rule's side reproduces the natural value when forced.
TEST(OpTable, RulesAgreeOnValues) {
  std::mt19937_64 rng(20261206);
  const double specials[] = {0.0, -0.0, 1.0, -1.0, 0.5, 2.0, -2.5, 3.0, 1e300, -1e-300, INFINITY, -INFINITY, NAN, 1.5707963267948966};
  std::uniform_real_distribution<double> wide(-10, 10);
  for (const OpRow& row : op_table()) {
    if (row.flags & (kLeaf | kLoop)) continue;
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
