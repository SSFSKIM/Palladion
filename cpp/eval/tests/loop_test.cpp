// Loop nodes (FD4: bounded loops with a constant trip count, never unrolled): a loop
// evaluates bit for bit as its unrolled form in every evaluator, nests, carries
// several states of either type, and is validated.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/testing/reference_exprs.h"

namespace palladion::eval {
namespace {

using testing::ReferenceExpr;

std::uint64_t bits(double v) { return std::bit_cast<std::uint64_t>(v); }

Program compile(const Graph& g, std::span<const std::uint32_t> outputs, std::uint32_t params) {
  std::string error;
  auto p = Program::compile(g, outputs, params, error);
  EXPECT_TRUE(p) << error;
  return std::move(*p);
}

void expect_identical(const ReferenceExpr& loop, const ReferenceExpr& unrolled) {
  ASSERT_LT(loop.graph.nodes.size(), unrolled.graph.nodes.size()) << loop.id << " is not smaller as a loop";
  const Program a = compile(loop.graph, loop.outputs, loop.params);
  const Program b = compile(unrolled.graph, unrolled.outputs, unrolled.params);
  std::vector<Dual> da(3), db(3);
  std::vector<Err> ea(3), eb(3);
  std::vector<Interval> ia(3), ib(3);
  std::vector<double> va(3);
  for (const auto& s : testing::sample_points(loop)) {
    const Point pt{loop.time, std::span<const double>(s.data(), loop.params)};
    a.bound(pt, da, ea);
    b.bound(pt, db, eb);
    a.evaluate(pt, va);  // for its values alone, which goes another way
    for (int k = 0; k < 3; ++k) EXPECT_EQ(bits(va[k]), bits(da[k].v)) << loop.id << " at " << s[0];
    for (int k = 0; k < 3; ++k) {
      EXPECT_EQ(bits(da[k].v), bits(db[k].v)) << loop.id << " at " << s[0];
      for (int t = 0; t < kTangents; ++t)
        EXPECT_EQ(bits(da[k].d[t]), bits(db[k].d[t])) << loop.id << " tangent " << t << " at " << s[0];
      // The f32 bounds differ: the loop computes its coefficients from k in f32,
      // where the unrolled form rounds each once as a constant (evaluator_test
      // checks the loop's own bound).
    }
    const Interval box[1] = {Interval::of(s[0], s[0] + 0.01)};
    a.evaluate(Box{Interval::point(loop.time), box}, ia);
    b.evaluate(Box{Interval::point(loop.time), box}, ib);
    for (int k = 0; k < 3; ++k) {
      EXPECT_EQ(bits(ia[k].lo), bits(ib[k].lo)) << loop.id;
      EXPECT_EQ(bits(ia[k].hi), bits(ib[k].hi)) << loop.id;
    }
  }
}

TEST(Loops, TheS5SumsEvaluateAsTheirUnrolledForms) {
  const auto loops = testing::reference_expressions(true), unrolled = testing::reference_expressions(false);
  int compared = 0;
  for (std::size_t i = 0; i < loops.size(); ++i) {
    if (!loops[i].tagged("loop")) continue;
    expect_identical(loops[i], unrolled[i]);
    ++compared;
  }
  EXPECT_EQ(compared, 2);  // E09, E15
}

TEST(Loops, TwoHundredTermEpicyclesAreOneLoop) {
  const ReferenceExpr loop = testing::epicycles(200), unrolled = testing::epicycles(200, false);
  EXPECT_LT(loop.graph.nodes.size(), 40u);
  EXPECT_GT(unrolled.graph.nodes.size(), 2000u);
  expect_identical(loop, unrolled);
}

TEST(Loops, NestedLoopsAndStatesOfBothTypes) {
  // sum_{i<4} sum_{j<5} (i + 1) * x^j, with the inner loop carrying i as a state,
  // and a Bool state that records whether any partial sum passed a threshold.
  Builder b;
  const E x = b.param(0);
  const auto outer = b.loop(4, {b.constant(0), b.boolean(false)}, [&](E i, std::span<const E> s) -> std::vector<E> {
    const auto inner = b.loop(5, {b.constant(0), b.constant(1), i + 1.0}, [&](E, std::span<const E> t) -> std::vector<E> {
      return {t[0] + t[2] * t[1], t[1] * x, t[2]};
    });
    const E sum = s[0] + inner[0];
    return {sum, b.op(ExprOp::Or, s[1], lt(b.constant(20), sum))};
  });
  const std::uint32_t outputs[2] = {outer[0].id, outer[1].id};
  const Program p = compile(b.graph, outputs, 1);
  for (double xv : {-1.5, 0.0, 0.5, 2.0}) {
    double want = 0;
    bool passed = false;
    for (int i = 0; i < 4; ++i) {
      double inner = 0, power = 1;
      for (int j = 0; j < 5; ++j) {
        inner = inner + (i + 1.0) * power;
        power = power * xv;
      }
      want = want + inner;
      passed = passed || 20 < want;
    }
    std::vector<double> v(2);
    const double at[1] = {xv};
    p.evaluate(Point{0, at}, v);
    EXPECT_EQ(bits(v[0]), bits(want)) << xv;
    EXPECT_EQ(v[1], passed ? 1.0 : 0.0) << xv;
    // d/dx = sum_i (i + 1) sum_j j x^(j-1)
    std::vector<Dual> d(2);
    p.evaluate(Point{0, at}, d);
    double dwant = 0;
    for (int i = 0; i < 4; ++i)
      for (int j = 1; j < 5; ++j) dwant += (i + 1.0) * j * std::pow(xv, j - 1);
    EXPECT_NEAR(d[0].d[0], dwant, 1e-12 * std::max(1.0, std::fabs(dwant))) << xv;
  }
}

TEST(Loops, ProgramsThatShareLoopsJoinedGiveEachItsOwn) {
  // Two loops, one after the other, and one in the second's body; every program reads other results of them, in and out of order.
  Builder b;
  const E x = b.param(0), w = b.op(ExprOp::Sin, x * 3.0);
  const auto one = b.loop(6, {x, w}, [&](E k, std::span<const E> s) -> std::vector<E> { return {s[1] + k * x, s[0] * 0.5 - s[1]}; });
  const auto two = b.loop(3, {one[1], b.constant(1), b.boolean(true)}, [&](E, std::span<const E> s) -> std::vector<E> {
    const auto in = b.loop(4, {s[1], s[0]}, [&](E j, std::span<const E> t) -> std::vector<E> { return {t[1] - j, t[0] + t[1]}; });
    return {in[1] / 3.0, in[0] + s[0], b.op(ExprOp::And, s[2], lt(in[0], in[1]))};
  });
  const std::vector<std::vector<std::uint32_t>> of = {{two[1].id, one[0].id}, {two[0].id, two[2].id}, {(one[1] + two[1]).id}, {(x * 2.0).id}, {(one[0] - w).id}};
  std::vector<Program> each;
  for (const auto& outputs : of) each.push_back(compile(b.graph, outputs, 1));
  std::vector<const Program*> all;
  for (const Program& p : each) all.push_back(&p);
  const Program joined = Program::joined(all);
  ASSERT_EQ(joined.output_count(), 7u);
  EXPECT_TRUE(each[0].shares_loop(each[1]) && each[4].shares_loop(each[0]) && !each[3].shares_loop(each[0]) && !each[3].shares_loop(each[3]));
  EXPECT_TRUE(joined.reads_param(0, 1) && !joined.reads_param(1, 4));
  for (double xv : {-1.5, 0.0, 0.7, 2.0}) {
    const double at[1] = {xv};
    std::vector<double> v(7);
    std::vector<Dual> d(7);
    joined.evaluate(Point{0, at}, v);
    joined.evaluate(Point{0, at}, d);
    std::size_t k = 0;
    for (const Program& p : each) {
      std::vector<double> own(p.output_count());
      p.evaluate(Point{0, at}, own);
      for (const double o : own) {
        EXPECT_EQ(bits(v[k]), bits(o)) << k << " at " << xv;
        EXPECT_EQ(bits(d[k++].v), bits(o)) << " at " << xv;
      }
    }
  }
}

TEST(Loops, MissingRandomOperandsAreZeroEvenWhenTheFirstPlaceIsNot) {
  Builder b;
  const E seed = b.constant(17.0);
  for (std::uint32_t count : {3u, 259u}) {
    const auto sums = b.loop(count, {seed, seed}, [&](E i, std::span<const E> s) -> std::vector<E> {
      const E one[] = {i}, two[] = {i, i + 1.0};
      return {s[0] + b.random(23, one), s[1] + b.random(37, two)};
    });
    const std::uint32_t outputs[] = {sums[0].id, sums[1].id};
    const Program p = compile(b.graph, outputs, 0);
    double values[2];
    Dual duals[2];
    p.evaluate(Point{}, values);
    p.evaluate(Point{}, duals);
    for (int j = 0; j < 2; ++j) EXPECT_EQ(bits(values[j]), bits(duals[j].v)) << j << " after " << count;
  }
}

TEST(Loops, ZeroIterationsYieldTheInitialValues) {
  Builder b;
  const E x = b.param(0);
  const auto out = b.loop(0, {x * 2.0}, [&](E k, std::span<const E> s) -> std::vector<E> { return {s[0] + k}; });
  const std::uint32_t outputs[1] = {out[0].id};
  const Program p = compile(b.graph, outputs, 1);
  std::vector<double> v(1);
  const double at[1] = {3.0};
  p.evaluate(Point{0, at}, v);
  EXPECT_EQ(v[0], 6.0);
}

TEST(Loops, IntervalsIterateTheStates) {
  // x_{k+1} = x_k / 2 + k from x_0 in [0, 1]: four iterations.
  Builder b;
  const auto out = b.loop(4, {b.param(0)}, [&](E k, std::span<const E> s) -> std::vector<E> { return {s[0] / 2.0 + k}; });
  const std::uint32_t outputs[1] = {out[0].id};
  const Program p = compile(b.graph, outputs, 1);
  std::vector<Interval> iv(1);
  const Interval box[1] = {Interval::of(0, 1)};
  p.evaluate(Box{Interval::point(0), box}, iv);
  auto run = [](double x) {
    for (int k = 0; k < 4; ++k) x = x / 2 + k;
    return x;
  };
  EXPECT_EQ(iv[0].lo, run(0));
  EXPECT_EQ(iv[0].hi, run(1));
  EXPECT_FALSE(iv[0].may_jump);
}

std::string compile_error(const Graph& g, std::uint32_t output, std::uint32_t params = 1) {
  std::string error;
  const std::uint32_t outputs[1] = {output};
  auto p = Program::compile(g, outputs, params, error);
  return p ? "" : error;
}

TEST(Loops, InvalidLoopsAreRefused) {
  {
    Builder b;
    const E k = b.op(ExprOp::Sin, b.param(0)) + b.loop(1, {b.constant(0)}, [](E k, std::span<const E>) -> std::vector<E> { return {k}; })[0];
    EXPECT_EQ(compile_error(b.graph, k.id), "");
  }
  {
    Builder b;
    std::uint32_t index_id = kNone;
    b.loop(2, {b.constant(0)}, [&](E k, std::span<const E> s) -> std::vector<E> {
      index_id = k.id;
      return {s[0] + k};
    });
    const E outside = E{&b, index_id} + 1.0;
    EXPECT_NE(compile_error(b.graph, outside.id).find("loop variable outside its loop"), std::string::npos);
  }
  {
    Graph g;  // LoopState 1 of a one-state loop
    g.nodes.push_back({.op = ExprOp::Const});
    g.nodes.push_back({.op = ExprOp::LoopState, .index = 1});
    g.nodes.push_back({.op = ExprOp::Loop, .type = ExprType::Tuple, .index = 3, .args = {0, 1}});
    g.nodes.push_back({.op = ExprOp::LoopResult, .a = 2, .index = 0});
    EXPECT_NE(compile_error(g, 3).find("reads state 1 of a loop with 1"), std::string::npos) << compile_error(g, 3);
  }
  {
    Graph g;  // an F64 initial value with a Bool update
    g.nodes.push_back({.op = ExprOp::Const});
    g.nodes.push_back({.op = ExprOp::Const, .type = ExprType::Bool, .value = 1});
    g.nodes.push_back({.op = ExprOp::Loop, .type = ExprType::Tuple, .index = 3, .args = {0, 1}});
    g.nodes.push_back({.op = ExprOp::LoopResult, .a = 2, .index = 0});
    EXPECT_NE(compile_error(g, 3).find("differ in type"), std::string::npos) << compile_error(g, 3);
  }
  {
    Graph g;  // 2^24 iterations
    g.nodes.push_back({.op = ExprOp::Const});
    g.nodes.push_back({.op = ExprOp::Loop, .type = ExprType::Tuple, .index = 1u << 24, .args = {0, 0}});
    g.nodes.push_back({.op = ExprOp::LoopResult, .a = 1, .index = 0});
    EXPECT_NE(compile_error(g, 2).find("2^24"), std::string::npos) << compile_error(g, 2);
  }
  {
    Graph g;  // a loop read directly instead of through LoopResult
    g.nodes.push_back({.op = ExprOp::Const});
    g.nodes.push_back({.op = ExprOp::Loop, .type = ExprType::Tuple, .index = 2, .args = {0, 0}});
    EXPECT_NE(compile_error(g, 1).find("LoopResult"), std::string::npos) << compile_error(g, 1);
  }
}

/// A graph from a package is checked for shape before compile follows or remaps an
/// operand: a node carrying both a, b, c and args, an operand out of range, a slot
/// its op does not take, or a Param index that does not fit is refused, never
/// remapped into a valid-looking node.
TEST(GraphShape, MalformedNodesAreRefusedBeforeCompileFollowsThem) {
  auto refused = [](Graph g, std::uint32_t output, std::string_view says) {
    std::string error;
    const std::uint32_t out[1] = {output};
    EXPECT_FALSE(Program::compile(g, out, 1, error)) << says;
    EXPECT_NE(error.find(says), std::string::npos) << error;
    EXPECT_TRUE(validate(g, error).empty()) << says;
  };
  Graph base;
  base.nodes.push_back({.op = ExprOp::Param});                                   // 0
  base.nodes.push_back({.op = ExprOp::Const, .value = 1});                       // 1
  base.nodes.push_back({.op = ExprOp::Const, .value = 2});                       // 2 (dead unless named)
  {
    Graph g = base;  // a loop with an out-of-range a beside its args
    g.nodes.push_back({.op = ExprOp::Loop, .type = ExprType::Tuple, .a = 1000, .index = 2, .args = {1, 1}});
    g.nodes.push_back({.op = ExprOp::LoopResult, .a = 3});
    refused(g, 4, "lists its operands in args");
  }
  {
    Graph g = base;  // a loop whose a names a node the outputs do not otherwise reach
    g.nodes.push_back({.op = ExprOp::Loop, .type = ExprType::Tuple, .a = 2, .index = 2, .args = {1, 1}});
    g.nodes.push_back({.op = ExprOp::LoopResult, .a = 3});
    refused(g, 4, "lists its operands in args");
  }
  {
    Graph g = base;  // args on an op that takes a and b
    g.nodes.push_back({.op = ExprOp::Add, .a = 0, .b = 1, .args = {0, 1}});
    refused(g, 3, "only a loop and a field have args");
  }
  {
    Graph g = base;  // an operand out of range
    g.nodes.push_back({.op = ExprOp::Neg, .a = 99});
    refused(g, 3, "does not precede it");
  }
  {
    Graph g = base;  // a slot the op does not take
    g.nodes.push_back({.op = ExprOp::Neg, .a = 0, .b = 1});
    refused(g, 3, "takes 1 operand(s)");
  }
  {
    Graph g;  // NodeFacts::params would wrap to 0
    g.nodes.push_back({.op = ExprOp::Param, .index = 0xFFFFFFFFu});
    refused(g, 0, "is not representable");
  }
}

}  // namespace
}  // namespace palladion::eval
