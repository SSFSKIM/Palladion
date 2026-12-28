// The lowering table joined with K1's operation table (FD4), and the analysis both
// evaluators share: loops stay loops, structural zeros, leaves, constants, the
// structure key.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <set>

#include "palladion/eval/expr_ops.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/lowering.h"
#include "palladion/render/expr/tape.h"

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
      EXPECT_TRUE(op.op == ExprOp::LoopState || op.op == ExprOp::LoopResult || row->spirv_form == SpirvForm::CpuOnly || (op.flags & pe::kOfKernel))
          << op.name;
    }
    // A CPU-only op is exactly one that reads a table of rows, or a scale, which is written out before.
    EXPECT_EQ(row->spirv_form == SpirvForm::CpuOnly, (op.flags & (pe::kOfRow | pe::kOfGrid)) != 0 || op.op == ExprOp::ScaleColor) << op.name;
  }
  EXPECT_EQ(lowering_table().size(), ops.size()) << "a lowering row for an op the operation table does not have";
}

TEST(LoweringTable, TapeOpcodesAreDistinct) {
  std::set<int> seen;
  for (const LowerRow& r : lowering_table()) {
    if (r.tape == TapeOp::None) continue;
    if (r.op == ExprOp::Read) continue;  // Time and Read are both leaves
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

namespace {
std::shared_ptr<const pe::SampledTable> table(std::vector<double> values, std::uint32_t dims = 1, double lo = 0, double hi = 1) {
  auto t = std::make_shared<pe::SampledTable>();
  t->domain_min = lo, t->domain_max = hi, t->dims = dims, t->values = std::move(values);
  return t;
}
/// (component of `a` at u, component of `b` at u, component 0 of `a` at v).
Lowered three_reads(std::shared_ptr<const pe::SampledTable> a, std::uint32_t ca, std::shared_ptr<const pe::SampledTable> b, std::uint32_t cb) {
  pe::Builder g;
  const auto u = g.param(0), v = g.param(1);
  const std::uint32_t second = a == b ? 0 : 1;
  const std::array<std::uint32_t, 3> out{g.sampled(a, 0, u, ca).id, g.sampled(b, second, u, cb).id, g.sampled(a, 0, v, 0).id};
  std::string err;
  auto l = lower(g.graph, out, 2, err);
  EXPECT_TRUE(l) << err;
  return l ? *l : Lowered{};
}
}  // namespace

// A table that nobody bound is refused, naming the node.
TEST(Lowering, ATableIsNeeded) {
  pe::Builder b;
  const auto u = b.param(0), y = b.sampled(nullptr, 0, u);
  const std::array<std::uint32_t, 3> out{u.id, y.id, b.constant(0).id};
  std::string err;
  EXPECT_FALSE(lower(b.graph, out, 1, err));
  EXPECT_NE(err.find("expression node " + std::to_string(y.id) + " reads a table"), std::string::npos) << err;
}

// What a table holds, how long it is, its domain and the component read are data: none of them is another kernel. Which
// reads are of one table is, since they share their place in it.
TEST(Lowering, ATableIsDataOfItsKernel) {
  const auto a = table({0, 1, 4, 2, 3, 5}, 2), b = table({1, 2, 3, 4}), c = table({9, 8, 7, 6, 5, 4, 3, 2, 1}, 3, -4, 7);
  const Lowered one = three_reads(a, 1, b, 0), other = three_reads(c, 2, a, 0), same = three_reads(a, 0, a, 1);
  EXPECT_EQ(one.structure, other.structure);
  EXPECT_NE(one.structure, same.structure);
  auto curve = std::make_shared<pe::SampledTable>(*a);
  curve->between = palladion::schema::SamplesBetween::Curve;
  const auto rounded = three_reads(curve, 1, b, 0);
  EXPECT_NE(one.structure, rounded.structure);
  auto nearest = std::make_shared<pe::SampledTable>(*a);
  nearest->between = palladion::schema::SamplesBetween::Nearest;
  EXPECT_NE(rounded.structure, three_reads(nearest, 1, b, 0).structure);
  ASSERT_EQ(one.columns.size(), 3u);
  std::vector<std::uint32_t> domains;
  for (const Column& k : one.columns) domains.push_back(k.domain);
  EXPECT_EQ(domains, (std::vector<std::uint32_t>{0, 1, 0}));

  // The words: a header each, and the samples of each column once.
  std::vector<std::uint32_t> words = constant_words(same);
  EXPECT_EQ(words.size(), same.constants.size() + 3 * kColumnHeader);
  put_samples(words, std::uint32_t(same.constants.size()), same);
  EXPECT_EQ(words.size(), same.constants.size() + 3 * kColumnHeader + 2 * 3);
  const auto header = [&](std::size_t k) { return &words[same.constants.size() + kColumnHeader * k]; };
  EXPECT_EQ(header(0)[0], header(2)[0]);
  const std::vector<float> second{1, 2, 5};
  for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ(std::bit_cast<float>(words[header(1)[0] + k]), second[k]);
  EXPECT_EQ(header(1)[1], 3u);
  EXPECT_EQ(std::bit_cast<float>(header(1)[2]), 0.0f);
  EXPECT_EQ(std::bit_cast<float>(header(1)[3]), 2.0f);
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
  const auto unused = b.read(3);  // not reached by an output, still a leaf
  (void)unused;
  const auto x = b.time() * u;
  const auto y = b.read(1) + 2.5;
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{x.id, y.id, b.constant(0).id}, 1, err);
  ASSERT_TRUE(l) << err;
  EXPECT_EQ(l->leaf_count, 3u);  // Read 3, Time, Read 1, in node order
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

// Samples read along the surface leave it to the normals at its corners; read at a time, or at a place that neither u nor v
// moves, they are numbers as others are.
TEST(Lowering, SlopesAreMeantButAlongSamples) {
  auto table = std::make_shared<pe::SampledTable>();
  table->domain_min = 0, table->domain_max = 1, table->dims = 1, table->values = {0, 1, 4};
  const auto meant = [&](const std::function<pe::Builder::E(pe::Builder&)>& height) {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1), z = height(b);
    const std::array<std::uint32_t, 3> out{u.id, v.id, z.id};
    std::string error;
    const auto l = lower(b.graph, out, 2, error);
    EXPECT_TRUE(l) << error;
    return l && slopes_are_meant(*l);
  };
  EXPECT_TRUE(meant([](pe::Builder& b) { return pe::sin(b.param(0) * b.param(1) + b.time()); }));
  EXPECT_TRUE(meant([&](pe::Builder& b) { return b.param(0) * b.sampled(table, 0, b.time()); }));
  EXPECT_FALSE(meant([&](pe::Builder& b) { return b.sampled(table, 0, b.param(0)); }));
  EXPECT_FALSE(meant([&](pe::Builder& b) { return b.sampled(table, 0, b.time() * pe::cos(b.param(1))); }));
  table->between = palladion::schema::SamplesBetween::Curve;
  EXPECT_TRUE(meant([&](pe::Builder& b) { return b.sampled(table, 0, b.param(0)); }));
  table->between = palladion::schema::SamplesBetween::Nearest;
  EXPECT_FALSE(meant([&](pe::Builder& b) { return b.sampled(table, 0, b.param(0)); }));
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

// The sum of so many waves, each of which moves x, y and z: all of x first, and then of y and of z, as a script's formula is
// written down. `halves`: each sum by halves, and those by theirs.
Lowered waves(int many, bool halves = false) {
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1), t = b.time();
  const auto angle = [&](int k) { return u * (.31 * k) + v * (.17 * k) - t * (.7 * k); };
  const std::function<pe::E(int, int, const std::function<pe::E(int)>&)> sum = [&](int from, int to, const std::function<pe::E(int)>& one) {
    if (to - from == 1) return one(from);
    const int mid = halves ? (from + to) / 2 : to - 1;
    const auto before = sum(from, mid, one);
    return before + sum(mid, to, one);
  };
  const auto x = u - sum(1, many + 1, [&](int k) { return pe::sin(angle(k)) * (.01 / k); });
  const auto y = v - sum(1, many + 1, [&](int k) { return pe::sin(angle(k)) * (.02 / k); });
  const auto z = sum(1, many + 1, [&](int k) { return pe::cos(angle(k)) * (.03 / k); });
  std::string err;
  auto l = lower(b.graph, std::vector<std::uint32_t>{x.id, y.id, z.id}, 2, err);
  EXPECT_TRUE(l) << err;
  return std::move(*l);
}

TEST(Order, WhatIsHeldAtOnceDoesNotGrowWithASum) {
  const auto as_written = [](Lowered l) {
    std::ranges::sort(l.scopes[0].nodes);
    return held_at_once(l, 0);
  };
  EXPECT_GT(as_written(waves(96)), 500u);
  EXPECT_LE(held_at_once(waves(24), 0), 30u);
  EXPECT_EQ(held_at_once(waves(1000), 0), held_at_once(waves(24), 0));
  // By halves, x, y and z do not meet at each wave, and no order is known to hold few: it is still lighter than as written.
  for (const int many : {24, 1000}) EXPECT_LT(held_at_once(waves(many, true), 0), as_written(waves(many, true)) * 2 / 3);
}

// Of a formula that the interpreter can draw in the graph's order, no other order may need registers that it doesn't have. Loops
// are the hard case: what one leaves has other names, its LoopResults, which are no work and still numbers held.
TEST(Order, NoFormulaNeedsMoreRegistersThanInTheGraphsOwn) {
  for (const int loops : {4, 70})
    for (const int waves : {0, 3, 9, 24})
      for (const int states : {1, 2})
        for (const bool together : {false, true}) {  // every loop before the sums, or each beside its own
          pe::Builder b;
          const auto u = b.param(0), v = b.param(1), t = b.time();
          const auto loop = [&](int k) {
            std::vector<pe::E> init{b.constant(0)};
            if (states == 2) init.push_back(u * (.3 * k + 1));
            const auto r = b.loop(3 + k % 4, init, [&](pe::E i, std::span<const pe::E> s) {
              std::vector<pe::E> next{s[0] + pe::sin(u * (.1 * k + .2) + i * v)};
              if (states == 2) next.push_back(s[1] * v);
              return next;
            });
            return states == 2 ? r[0] * r[1] : r[0];
          };
          std::vector<pe::E> all;
          for (int k = 0; together && k < loops; ++k) all.push_back(loop(k));
          const auto angle = [&](int k) { return u * (.31 * k) + v * (.17 * k) - t * (.7 * k); };
          auto x = u, y = v, z = b.constant(0);
          for (int k = 0; k < loops; ++k) x = x + (together ? all[k] : loop(k));
          for (int k = 1; k <= waves; ++k) x = x + pe::sin(angle(k)) * (.01 / k);
          for (int k = 1; k <= waves; ++k) y = y + pe::sin(angle(k)) * (.02 / k);
          for (int k = 1; k <= waves; ++k) z = z + pe::cos(angle(k)) * (.03 / k);
          std::string err;
          auto l = lower(b.graph, std::vector<std::uint32_t>{x.id, y.id, z.id}, 2, err);
          ASSERT_TRUE(l) << err;
          const std::uint32_t now = tape_registers(*l);
          const std::uint64_t held = held_at_once(*l, 0);
          for (auto& s : l->scopes) std::ranges::sort(s.nodes);
          const std::string what = std::to_string(loops) + " loops of " + std::to_string(states) + (together ? " together, " : ", ") + std::to_string(waves) + " waves";
          EXPECT_LE(now, tape_registers(*l)) << what;
          EXPECT_LE(held, held_at_once(*l, 0)) << what;
          if (together) EXPECT_GE(held_at_once(*l, 0), std::uint64_t(loops)) << what;
        }
}

TEST(Order, ANodeComesAfterWhatItReads) {
  auto all = pe::testing::reference_expressions();
  for (const auto& e : all) {
    const Lowered l = must_lower(e);
    for (std::uint32_t s = 0; s < l.scopes.size(); ++s) {
      const auto& nodes = l.scopes[s].nodes;
      std::vector<std::uint32_t> at(l.graph.nodes.size(), kNone);
      for (std::uint32_t k = 0; k < nodes.size(); ++k) {
        EXPECT_EQ(at[nodes[k]], kNone) << e.id;
        at[nodes[k]] = k;
      }
      std::uint32_t members = 0;
      for (const auto m : l.scopes[s].member) members += m;
      EXPECT_EQ(nodes.size(), members) << e.id;
      // `of` is worked out in scope `in`, at the k-th place of this one: itself, or within a loop there.
      const std::function<void(std::uint32_t, std::uint32_t, std::uint32_t)> check = [&](std::uint32_t in, std::uint32_t of, std::uint32_t k) {
        for (const std::uint32_t o : l.graph.nodes[of].operands())
          if (l.home(in, o) == s && at[o] != kNone) EXPECT_LT(at[o], k) << e.id;
        if (l.graph.nodes[of].op != ExprOp::Loop) return;
        const std::uint32_t body = l.scopes[in].body[of];
        for (const std::uint32_t x : l.scopes[body].nodes) check(body, x, k);
      };
      for (std::uint32_t k = 0; k < nodes.size(); ++k) check(s, nodes[k], k);
    }
  }
}

// A kernel is named by its structure and kept by it, so every build has to write the same one: the order depends on the graph
// alone. The number is what the first build gave; another rule of ordering changes it, an address or a table's order must not.
TEST(Order, IsTheGraphsAlone) {
  std::vector<std::uint8_t> all;
  const auto put = [&](const Lowered& l) {
    for (const auto& s : l.scopes)
      for (const std::uint32_t x : s.nodes)
        for (int k = 0; k < 4; ++k) all.push_back(std::uint8_t(x >> 8 * k));
  };
  put(waves(40)), put(waves(40, true));
  for (const auto& e : pe::testing::reference_expressions()) put(must_lower(e));
  EXPECT_EQ(palladion::ir::blake3(all).hex().substr(0, 16), "b57739588fb6e8e0");
}

TEST(Order, OfAFormulaOfTwentyThousandNodes) {
  const Lowered l = waves(1500);
  EXPECT_GT(l.scopes[0].nodes.size(), 10000u);
  const auto t = std::chrono::steady_clock::now();
  EXPECT_EQ(lightest_order(l, 0).size(), l.scopes[0].nodes.size());
  std::printf("[order] %zu nodes in %.2f ms\n", l.scopes[0].nodes.size(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
}

// Whether each Sin, Cos, Tan, Sinh and Cosh of a formula, in the graph's order, is one whose digits are made visible again.
std::string divided(const std::function<pe::E(pe::Builder&, pe::E, pe::E)>& of, palladion::ir::Hash* structure = nullptr) {
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1), z = of(b, u, v);
  std::string err, out;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{u.id, v.id, z.id}, 2, err);
  EXPECT_TRUE(l) << err;
  if (structure) *structure = l->structure;
  for (std::uint32_t x = 0; x < l->graph.nodes.size(); ++x)
    switch (l->graph.nodes[x].op) {
      case ExprOp::Sin: case ExprOp::Cos: case ExprOp::Tan: case ExprOp::Sinh: case ExprOp::Cosh: out += l->divided[x] ? '1' : '0'; break;
      default: break;
    }
  return out;
}

TEST(Divided, OnlyWhatIsDividedAgain) {
  using E = pe::E;
  using B = pe::Builder;
  // Waves in a sum keep the card's own sine, however long the sum, and by halves too.
  for (const int many : {24, 64, 96})
    for (const bool halves : {false, true}) {
      const Lowered l = waves(many, halves);
      EXPECT_EQ(std::ranges::count(l.divided, 1), 0) << many;
    }
  EXPECT_EQ(divided([](B&, E u, E v) { return (pe::sin(u) + pe::cos(v)) / 3.0 * 2.0; }), "00");
  EXPECT_EQ(divided([](B&, E u, E) { return pe::sin(u) / u; }), "1");
  EXPECT_EQ(divided([](B& b, E u, E) { return b.op(ExprOp::Tan, u) / u; }), "1");
  EXPECT_EQ(divided([](B&, E u, E v) { return (1.0 - pe::cos(u)) / u + pe::sin(v); }), "10");
  EXPECT_EQ(divided([](B&, E u, E v) { return -(pe::sin(u) * 3.0 + v) / 2.0 / u; }), "1");
  EXPECT_EQ(divided([](B&, E u, E v) { return pe::sin(u) * (v / u + 1.0); }), "1");
  EXPECT_EQ(divided([](B&, E u, E) { return u / pe::sin(u); }), "1");
  // What is divided is inside an exponential or a cosine, which are 1 there.
  EXPECT_EQ(divided([](B&, E u, E) { return pe::exp(pe::sin(u)) / u; }), "0");
  // Through a loop's states, and only through those.
  const auto loop = [](bool divides) {
    return [divides](B& b, E u, E v) {
      const auto s = b.loop(4, {b.constant(0), b.constant(0)}, [&](E k, std::span<const E> s) {
        return std::vector<E>{s[0] + pe::sin(u * (k + 1.0)), s[1] + pe::cos(v * (k + 2.0))};
      });
      return divides ? s[0] / u + s[1] : s[0] + s[1];
    };
  };
  EXPECT_EQ(divided(loop(false)), "00");
  EXPECT_EQ(divided(loop(true)), "10");
  // Two powers of one structure share a kernel, whatever their exponents are.
  const auto power = [](double e) { return [e](B& b, E u, E) { return pe::sin(u) * pe::pow(u, b.constant(e)); }; };
  palladion::ir::Hash one, other;
  EXPECT_EQ(divided(power(2), &one), "1");
  EXPECT_EQ(divided(power(-1), &other), "1");
  EXPECT_EQ(one, other);
}
