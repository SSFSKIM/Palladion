// The lowering table joined with K1's operation table (FD4), and the analysis both
// evaluators share: loops stay loops, structural zeros, leaves, constants, the
// structure key.
#include <gtest/gtest.h>

#include <set>

#include "palladion/eval/expr_ops.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/lowering.h"

namespace pe = palladion::eval;
using namespace palladion::render::expr;

// FD4: an operation of the first table with no row in the second fails here.
TEST(LoweringTable, EveryOperationHasACompleteRow) {
  const auto ops = pe::op_table();
  ASSERT_FALSE(ops.empty());
  for (const pe::OpRow& op : ops) {
    const std::uint32_t id = static_cast<std::uint32_t>(op.op);
    const LowerRow* row = find_lowering(id);
    ASSERT_NE(row, nullptr) << "ExprOp " << op.name << " (" << id << ") has no lowering row";
    EXPECT_EQ(row->op, op.op);
    EXPECT_EQ(row->name, op.name) << "row " << id;
    EXPECT_FALSE(row->msl.empty()) << op.name << ": no MSL form";
    switch (row->spirv_form) {
      case SpirvForm::Core:
      case SpirvForm::Glsl:
        EXPECT_NE(row->spirv, 0) << op.name << ": no SPIR-V instruction";
        break;
      case SpirvForm::Composite:
      case SpirvForm::Control:
      case SpirvForm::CpuOnly:
        EXPECT_FALSE(row->note.empty()) << op.name << ": a composite or control row says what it expands to";
        break;
      case SpirvForm::Leaf:
        break;
    }
    // Every op either has a tape instruction or is a register alias the compiler resolves.
    if (row->tape == TapeOp::None) {
      EXPECT_TRUE(op.op == ExprOp::LoopState || op.op == ExprOp::LoopResult || row->spirv_form == SpirvForm::CpuOnly)
          << op.name;
    }
    // A CPU-only op is exactly one that reads a resource the graph binds.
    EXPECT_EQ(row->spirv_form == SpirvForm::CpuOnly, (op.flags & pe::kResource) != 0) << op.name;
  }
  EXPECT_EQ(lowering_table().size(), ops.size()) << "a lowering row for an op the operation table does not have";
}

TEST(LoweringTable, TapeOpcodesAreDistinct) {
  std::set<int> seen;
  for (const LowerRow& r : lowering_table()) {
    if (r.tape == TapeOp::None) continue;
    if (r.op == ExprOp::RuntimeInput || r.op == ExprOp::Read) continue;  // Time, RuntimeInput and Read are leaves
    EXPECT_TRUE(seen.insert(static_cast<int>(r.tape)).second) << r.name;
  }
  for (TapeOp t : {TapeOp::Mov, TapeOp::LoopEnd, TapeOp::Out}) EXPECT_FALSE(seen.count(static_cast<int>(t)));
}

namespace {
Lowered must_lower(const pe::testing::ReferenceExpr& e) {
  std::string err;
  auto l = lower(e.graph, e.outputs, e.params, err);
  EXPECT_TRUE(l) << e.id << ": " << err;
  return l ? *l : Lowered{};
}
}  // namespace

// A sampled function is evaluated on the CPU only: lower() refuses it, naming the node.
TEST(Lowering, ASampledFunctionIsRefused) {
  pe::Builder b;
  auto t = std::make_shared<pe::SampledTable>();
  t->values = {0, 1, 4};
  const auto u = b.param(0);
  const auto y = b.sampled(t, 0, u);
  const std::array<std::uint32_t, 3> out{u.id, y.id, b.constant(0).id};
  std::string err;
  EXPECT_FALSE(lower(b.graph, out, 1, err));
  EXPECT_NE(err.find("expression node " + std::to_string(y.id) + " is a Sampled node"), std::string::npos) << err;
}

TEST(Lowering, EveryReferenceExpressionLowers) {
  for (const auto& e : pe::testing::reference_expressions()) {
    const Lowered l = must_lower(e);
    EXPECT_EQ(l.scopes.size() > 1, e.tagged("loop")) << e.id;
  }
}

// A Read is a leaf like Time: a slot among the leaves in node order, which the
// snapshot producer fills with the read's value.
TEST(Lowering, AReadIsALeaf) {
  pe::Builder b;
  const auto u = b.param(0);
  const auto t = b.time();
  pe::ExprNode read;
  read.op = ExprOp::Read;
  read.index = 4;
  b.graph.nodes.push_back(read);
  const std::uint32_t r = std::uint32_t(b.graph.nodes.size() - 1);
  const auto x = b.op(ExprOp::Mul, u, pe::E{&b, r});
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{x.id, t.id, r}, 1, err);
  ASSERT_TRUE(l) << err;
  EXPECT_EQ(l->leaf_count, 2u);
  EXPECT_EQ(l->leaf_slot[t.id], 0u);
  EXPECT_EQ(l->leaf_slot[r], 1u);
  EXPECT_EQ(l->tangents_of(0, r), 0);
  EXPECT_EQ(l->tangents_of(0, x.id), 1);
}

TEST(Lowering, LoopsAreScopesNotCopies) {
  // A 200-term epicycle curve is one loop: the size of its lowering does not grow with the terms.
  const Lowered small = must_lower(pe::testing::epicycles(10));
  const Lowered big = must_lower(pe::testing::epicycles(200));
  EXPECT_EQ(small.scopes.size(), 2u);
  EXPECT_EQ(big.scopes.size(), 2u);
  EXPECT_EQ(small.scopes[1].nodes.size(), big.scopes[1].nodes.size());
  EXPECT_EQ(small.graph.nodes.size(), big.graph.nodes.size());
}

TEST(Lowering, StructuralZeroTangents) {
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1);
  const auto x = pe::sin(u) * 2.0;  // depends on u only
  const auto y = pe::floor(v) + b.time();  // floor kills the tangent
  const auto z = u * v;
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{x.id, y.id, z.id}, 2, err);
  ASSERT_TRUE(l) << err;
  EXPECT_EQ(l->tangents_of(0, x.id), 1);
  EXPECT_EQ(l->tangents_of(0, y.id), 0);
  EXPECT_EQ(l->tangents_of(0, z.id), 3);
}

TEST(Lowering, LoopStateTangentsReachAFixedPoint) {
  // s0 starts constant; s1 = u feeds s0 only through the update, one iteration later.
  pe::Builder b;
  const auto u = b.param(0);
  const auto r = b.loop(3, {b.constant(0), b.constant(1)}, [&](pe::E, std::span<const pe::E> s) {
    return std::vector<pe::E>{s[0] + s[1], s[1] * u};
  });
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{r[0].id, r[1].id, b.constant(0).id}, 1, err);
  ASSERT_TRUE(l) << err;
  EXPECT_EQ(l->tangents_of(0, r[0].id), 1);
  EXPECT_EQ(l->tangents_of(0, r[1].id), 1);
}

TEST(Lowering, LeavesAndConstants) {
  pe::Builder b;
  const auto u = b.param(0);
  const auto unused = b.runtime_input(3);  // not reached by an output, still a leaf
  (void)unused;
  const auto x = b.time() * u;
  const auto y = b.runtime_input(1) + 2.5;
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{x.id, y.id, b.constant(0).id}, 1, err);
  ASSERT_TRUE(l) << err;
  EXPECT_EQ(l->leaf_count, 3u);  // Time, RuntimeInput 3, RuntimeInput 1, in node order
  EXPECT_EQ(l->constants.size(), 2u);
}

TEST(Lowering, ConstantOnlyEditKeepsTheStructure) {
  auto make = [](double a, double k) {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1);
    const auto x = pe::cos(u) * a, y = pe::sin(u) * a, z = pe::sin(v * k) + b.time();
    std::string err;
    return *lower(b.graph, std::vector<std::uint32_t>{x.id, y.id, z.id}, 2, err);
  };
  const Lowered a = make(1.5, 3.0), b = make(2.5, 7.0), c = make(1.5, 1.5);
  EXPECT_EQ(a.structure, b.structure);
  EXPECT_NE(a.constants, b.constants);
  // Equal constants hash-cons into one node, but constants are hoisted per use: an edit
  // that makes two constants one (or one two) keeps the structure.
  EXPECT_EQ(a.structure, c.structure);
  EXPECT_EQ(c.constants.size(), a.constants.size());
}

TEST(Lowering, RefusesWhatThePrepassCannotRun) {
  pe::Builder b;
  const auto u = b.param(0), w = b.param(2);
  std::string err;
  EXPECT_FALSE(lower(b.graph, std::vector<std::uint32_t>{u.id, w.id, u.id}, 2, err));
  EXPECT_NE(err.find("Param 2"), std::string::npos) << err;
  const auto c = pe::lt(u, b.constant(1));
  EXPECT_FALSE(lower(b.graph, std::vector<std::uint32_t>{u.id, c.id, u.id}, 1, err));
  EXPECT_FALSE(lower(b.graph, std::vector<std::uint32_t>{u.id, u.id}, 1, err));
}
