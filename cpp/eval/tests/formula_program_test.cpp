// Many formulas as one program over lanes (src/formula_program.h) give each Program's own numbers, bit for
// bit: every operation of the table over the values its rules turn on, in every build of the kernels this
// CPU runs, alone and in eight lanes that hold different values; and random graphs of every operation,
// loops and formulas that read each other included.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <cstdio>
#include <random>

#include "../src/formula_program.h"
#include "palladion/eval/testing/reference_exprs.h"

namespace palladion::eval {
namespace {

using lanes::Kernel;
constexpr std::size_t W = lanes::kLanes;

bool same(double a, double b) {
  return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b) || (std::isnan(a) && std::isnan(b));
}

struct Leaves final : FormulaProgram::Resolver {
  using Leaf = FormulaProgram::Leaf;
  std::vector<Leaf> reads;
  Leaf time() override { return {Leaf::Kind::Input, 0, 0, nullptr, 0}; }
  Leaf read(std::uint32_t i) override { return reads[i]; }
};

Program compiled(const Graph& g, std::vector<std::uint32_t> outputs) {
  std::string error;
  auto p = Program::compile(g, outputs, 0, error);
  EXPECT_TRUE(p) << error;
  return std::move(*p);
}

/// What `program` gives for each formula at eight instants, and at each alone.
::testing::AssertionResult agrees(const FormulaProgram& program, const std::vector<Program>& formulas,
                                  const std::vector<double>& inputs, std::size_t input_count) {
  Rows scratch, rows;
  for (std::size_t only = 0; only <= W; ++only) {  // W: all together
    const bool wide = only == W;
    const std::size_t w = wide ? W : 1;
    std::vector<double> in(input_count * w);
    for (std::size_t i = 0; i < input_count; ++i)
      for (std::size_t l = 0; l < w; ++l) in[i * w + l] = inputs[i * W + (wide ? l : only)];
    std::vector<std::size_t> at(formulas.size() + 1, 0);
    for (std::size_t f = 0; f < formulas.size(); ++f) at[f + 1] = at[f] + (formulas[f].output_count() + 7) / 8 * 8 * W;
    double* const out = rows.take(at.back() + 8);
    program.run(wide, in.data(), input_count, scratch,
                [&](std::uint32_t f) { return FormulaProgram::Out{out + at[f], nullptr, nullptr}; });
    for (std::size_t f = 0; f < formulas.size(); ++f) {
      std::vector<double> want(formulas[f].output_count()), reads(input_count - 1);
      for (std::size_t l = 0; l < w; ++l) {
        for (std::size_t i = 1; i < input_count; ++i) reads[i - 1] = in[i * w + l];
        formulas[f].evaluate(Point{in[l], {}, reads}, want);
        for (std::size_t k = 0; k < want.size(); ++k)
          if (!same(out[at[f] + k * w + l], want[k]))
            return ::testing::AssertionFailure() << "formula " << f << " output " << k << " lane " << l << " of " << w << ": "
                                                 << out[at[f] + k * w + l] << ", not " << want[k];
      }
    }
  }
  return ::testing::AssertionSuccess();
}

TEST(FormulaLanes, EveryKernelIsTheTablesRule) {
  const double specials[] = {0.0,   -0.0,     1.0,       -1.0, 0.5, -0.5, 2.0, -2.5, 3.0,    1e300,          -1e-300,
                             5e-324, INFINITY, -INFINITY, NAN,  1.5707963267948966,   -1e-20, 4503599627370497.5};
  struct Case {
    Kernel kernel;
    ExprOp op;
    int constant;  // which operand is the constant's, or -1
  };
  const Case cases[] = {
      {Kernel::AddRR, ExprOp::Add, -1}, {Kernel::AddRC, ExprOp::Add, 1},   {Kernel::SubRR, ExprOp::Sub, -1},
      {Kernel::SubRC, ExprOp::Sub, 1},  {Kernel::SubCR, ExprOp::Sub, 0},   {Kernel::MulRR, ExprOp::Mul, -1},
      {Kernel::MulRC, ExprOp::Mul, 1},  {Kernel::DivRR, ExprOp::Div, -1},  {Kernel::DivRC, ExprOp::Div, 1},
      {Kernel::DivCR, ExprOp::Div, 0},  {Kernel::Neg, ExprOp::Neg, -1},    {Kernel::Sqrt, ExprOp::Sqrt, -1},
      {Kernel::Abs, ExprOp::Abs, -1},   {Kernel::Floor, ExprOp::Floor, -1}, {Kernel::Ceil, ExprOp::Ceil, -1},
      {Kernel::Min, ExprOp::Min, -1},   {Kernel::Max, ExprOp::Max, -1},    {Kernel::Lt, ExprOp::Lt, -1},
      {Kernel::Le, ExprOp::Le, -1},     {Kernel::Eq, ExprOp::Eq, -1},      {Kernel::Not, ExprOp::Not, -1},
      {Kernel::And, ExprOp::And, -1},   {Kernel::Or, ExprOp::Or, -1},      {Kernel::Select, ExprOp::Select, -1},
      {Kernel::Call1, ExprOp::Sin, -1}, {Kernel::Call1, ExprOp::Cos, -1},  {Kernel::Call1, ExprOp::Exp, -1},
      {Kernel::General, ExprOp::Pow, -1}, {Kernel::General, ExprOp::Atan2, -1}, {Kernel::General, ExprOp::Mod, -1},
  };
  std::mt19937_64 rng(20261223);
  std::uniform_real_distribution<double> wide_range(-10, 10);
  Rows memory;
  for (const char* build : {"base", "avx2", "avx512"})
    for (const bool wide : {false, true}) {
      const lanes::Kernels* kernels = lanes::kernels_named(wide, build);
      if (!kernels) continue;
      const std::size_t w = wide ? W : 1;
      std::printf("kernels: %s, %zu lane(s)\n", build, w);  // a CPU without a build leaves it out
      for (const Case& c : cases) {
        const OpRow& row = op_row(c.op);
        const lanes::GeneralOp general{row.value, {}};
        for (int trial = 0; trial < 4000; ++trial) {
          double* rows = memory.take(4 * W);
          for (std::size_t i = 0; i < 3 * w; ++i)
            rows[i] = rng() % 2 ? specials[rng() % std::size(specials)] : wide_range(rng);
          const double constant = trial % 2 ? specials[rng() % std::size(specials)] : wide_range(rng);
          const lanes::Op op{3, 0, c.constant >= 0 ? 0u : 1u, c.kernel == Kernel::General ? 0u : 2u};
          const lanes::Run run{c.kernel, 0, 1, row.value};
          kernels->run(&run, 1, &op, &constant, &general, rows);
          for (std::size_t l = 0; l < w; ++l) {
            double x[3] = {rows[l], rows[w + l], rows[2 * w + l]};
            if (c.constant == 0) x[1] = x[0];
            if (c.constant >= 0) x[c.constant] = constant;
            const double want = row.value(x, {});
            ASSERT_TRUE(same(rows[3 * w + l], want))
                << build << " " << row.name << "(" << x[0] << ", " << x[1] << ", " << x[2] << ") in lane " << l << " of " << w
                << ": " << rows[3 * w + l] << ", not " << want;
          }
        }
      }
    }
}

TEST(FormulaLanes, PointsLeaveTurnedWithTheirBox) {
  std::mt19937_64 rng(7);
  std::uniform_real_distribution<double> range(-10, 10);
  Rows memory, boxes;
  for (const char* build : {"base", "avx2", "avx512"})
    for (const bool wide : {false, true}) {
      const lanes::Kernels* kernels = lanes::kernels_named(wide, build);
      if (!kernels) continue;
      const std::size_t w = wide ? W : 1;
      for (std::size_t count : {0, 2, 6, 8, 10, 26}) {
        double* rows = memory.take((count + 1) * w);
        std::vector<std::uint32_t> order(count);
        for (std::size_t k = 0; k < count; ++k) order[k] = std::uint32_t(count - 1 - k);
        for (std::size_t i = 0; i < count * w; ++i)
          rows[i] = rng() % 9 == 0 ? (rng() % 2 ? NAN : -INFINITY) : rng() % 9 == 0 ? -0.0 : range(rng);
        std::vector<std::vector<double>> points(w, std::vector<double>(count + 1, 42));
        std::vector<double*> to;
        for (auto& p : points) to.push_back(p.data());
        double* box = boxes.take(4 * w);
        kernels->points(rows, {order.data(), count, to.data(), box});
        for (std::size_t l = 0; l < w; ++l) {
          double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
          for (std::size_t k = 0; k < count; ++k) ASSERT_TRUE(same(points[l][k], rows[order[k] * w + l])) << build << " " << k;
          for (std::size_t k = 0; k + 1 < count; k += 2) {
            const double p[2] = {points[l][k], points[l][k + 1]};
            if (!std::isfinite(p[0]) || !std::isfinite(p[1])) continue;
            for (int j = 0; j < 2; ++j) lo[j] = std::min(lo[j], p[j]), hi[j] = std::max(hi[j], p[j]);
          }
          EXPECT_EQ(points[l][count], 42);
          for (int j = 0; j < 2; ++j) {
            EXPECT_TRUE(same(box[std::size_t(j) * w + l], lo[j])) << build << " lane " << l;
            EXPECT_TRUE(same(box[std::size_t(2 + j) * w + l], hi[j])) << build << " lane " << l;
          }
        }
      }
    }
}

TEST(FormulaProgram, RandomGraphsOfEveryOperation) {
  std::mt19937_64 rng(20261224);
  std::uniform_real_distribution<double> range(-4, 4);
  auto table = std::make_shared<SampledTable>();
  table->dims = 2;
  table->domain_min = -2;
  table->domain_max = 3;
  for (int k = 0; k < 40; ++k) table->values.push_back(range(rng));
  const ExprOp unary[] = {ExprOp::Neg,  ExprOp::Sin,  ExprOp::Cos, ExprOp::Tan, ExprOp::Asin, ExprOp::Acos,  ExprOp::Atan,
                          ExprOp::Sinh, ExprOp::Cosh, ExprOp::Tanh, ExprOp::Exp, ExprOp::Log,  ExprOp::Sqrt, ExprOp::Abs,
                          ExprOp::Floor, ExprOp::Ceil};
  const ExprOp binary[] = {ExprOp::Add, ExprOp::Sub, ExprOp::Mul, ExprOp::Div, ExprOp::Pow, ExprOp::Atan2,
                           ExprOp::Min, ExprOp::Max, ExprOp::Mod, ExprOp::Add, ExprOp::Mul, ExprOp::Mul};
  const ExprOp compare[] = {ExprOp::Lt, ExprOp::Le, ExprOp::Eq};
  constexpr std::size_t kReads = 3;
  for (int graph = 0; graph < 60; ++graph) {
    Builder b;
    std::vector<E> f{b.time()}, bools;
    for (std::uint32_t r = 0; r < kReads; ++r) f.push_back(b.read(r));
    const auto any = [&] { return rng() % 5 == 0 ? b.constant(rng() % 3 ? range(rng) : double(int(rng() % 3)) - 1) : f[rng() % f.size()]; };
    const auto grow = [&](int count) {
      for (int k = 0; k < count; ++k) {
        switch (rng() % 8) {
          case 0: case 1: f.push_back(b.op(unary[rng() % std::size(unary)], any())); break;
          case 2: bools.push_back(b.op(compare[rng() % 3], any(), any())); break;
          case 3:
            if (bools.size() > 1) bools.push_back(b.op(rng() % 2 ? ExprOp::And : ExprOp::Or, bools[rng() % bools.size()], bools[rng() % bools.size()]));
            if (!bools.empty()) f.push_back(b.op(ExprOp::Select, bools[rng() % bools.size()], any(), any()));
            break;
          case 4:
            if (rng() % 4 == 0) f.push_back(b.sampled(table, 0, any(), std::uint32_t(rng() % 2)));
            break;
          default: f.push_back(b.op(binary[rng() % std::size(binary)], any(), any()));
        }
      }
    };
    std::vector<Program> formulas;
    FormulaProgram::Writer writer(200000);
    Leaves leaves;
    for (std::uint32_t r = 0; r < kReads; ++r) leaves.reads.push_back({FormulaProgram::Leaf::Kind::Input, r + 1, 0, nullptr, 0});
    for (int k = 0; k < 40; ++k) {
      grow(graph % 3 == 0 ? 60 : 12);
      if (k % 7 == 0) {  // a loop over what is there, one inside it now and then
        const E x = any(), y = any();
        const auto states = b.loop(1 + std::uint32_t(rng() % 5), {x, y}, [&](E i, std::span<const E> s) -> std::vector<E> {
          E inner = s[1];
          if (k % 14 == 0) inner = b.loop(3, {s[1]}, [&](E j, std::span<const E> t) -> std::vector<E> { return {sin(t[0]) + j * 0.25}; })[0];
          return {s[0] * 0.5 + i * y, inner + s[0]};
        });
        f.push_back(states[0]);
        f.push_back(states[1]);
      }
      std::vector<std::uint32_t> outputs;
      for (std::size_t o = 0, n = 1 + rng() % 20; o < n; ++o) outputs.push_back(any().id);
      formulas.push_back(compiled(b.graph, outputs));
    }
    for (const Program& p : formulas) ASSERT_TRUE(writer.add(p, leaves));
    const FormulaProgram program = writer.make(kReads + 1);
    std::vector<double> inputs((kReads + 1) * W);
    for (int round = 0; round < 4; ++round) {
      for (double& x : inputs) x = round == 3 && rng() % 4 == 0 ? (rng() % 2 ? NAN : INFINITY) : range(rng);
      ASSERT_TRUE(agrees(program, formulas, inputs, kReads + 1)) << "graph " << graph << " round " << round;
    }
  }
}

/// What a refused formula wrote before it was refused is read by the next only where it is whole: a loop
/// cut short is no loop, whichever of its results, or of a loop around it, the next formula reads.
TEST(FormulaProgram, WhatARefusedFormulaLeftIsNotReadCutShort) {
  Builder b;
  const E shared = sin(b.time()) + b.read(0);  // whole before the loop: the last formula reads it as written
  const auto halving = [&](std::uint32_t trips, E from) {
    return b.loop(trips, {from, b.constant(0)}, [&](E, std::span<const E> s) -> std::vector<E> {
      return {s[0] * 0.5 + 0.25, s[1] + s[0]};
    });
  };
  const auto flat = halving(160000, shared);
  const auto nested = b.loop(1200, {shared}, [&](E, std::span<const E> s) -> std::vector<E> {
    return {halving(200, s[0])[0] + s[0] * 0.125};
  });
  const auto within = halving(100, shared);
  std::vector<Program> formulas;
  for (const std::vector<std::uint32_t>& outputs : std::vector<std::vector<std::uint32_t>>{
           {flat[0].id}, {flat[1].id}, {(flat[0] + flat[1]).id}, {nested[0].id}, {(nested[0] * 2.0).id},
           {within[0].id, within[1].id, shared.id}, {(shared * shared).id}})
    formulas.push_back(compiled(b.graph, outputs));
  Leaves leaves;
  leaves.reads.push_back({FormulaProgram::Leaf::Kind::Input, 1, 0, nullptr, 0});
  // A formula that only wires one refused, by a read of it: refused as well.
  const E reader = b.read(1) + 1.0;
  formulas.push_back(compiled(b.graph, {reader.id}));
  leaves.reads.push_back({FormulaProgram::Leaf::Kind::Wire, 0, 0, &formulas[1], 0});

  FormulaProgram::Writer writer(b.graph.nodes.size());
  std::vector<Program> accepted;
  std::vector<bool> taken;
  for (const Program& p : formulas) {
    taken.push_back(writer.add(p, leaves));
    if (taken.back()) accepted.push_back(p);
  }
  EXPECT_EQ(taken, (std::vector<bool>{false, false, false, false, false, true, true, false}));
  const FormulaProgram program = writer.make(2);
  std::vector<double> inputs(2 * W);
  for (std::size_t l = 0; l < W; ++l) inputs[l] = 0.1 * double(l), inputs[W + l] = 1000.0 + double(l);
  EXPECT_TRUE(agrees(program, accepted, inputs, 2));
}

/// A read a formula answers is that formula's value, and one nothing varies is folded away.
TEST(FormulaProgram, AFormulaReadsAnother) {
  Builder b;
  const E place = sin(b.time() * 3.0) + b.read(0);  // read 0: a clock
  const E moved = b.read(1) * b.read(2) + cos(b.read(1));  // read 1: `place`; read 2: a constant, 2
  std::vector<Program> formulas;
  formulas.push_back(compiled(b.graph, {place.id}));
  formulas.push_back(compiled(b.graph, {moved.id, b.read(2).id}));
  using Leaf = FormulaProgram::Leaf;
  Leaves leaves;
  leaves.reads = {{Leaf::Kind::Input, 1, 0, nullptr, 0}, {Leaf::Kind::Wire, 0, 0, &formulas[0], 0}, {Leaf::Kind::Constant, 0, 2.0, nullptr, 0}};
  FormulaProgram::Writer writer(b.graph.nodes.size());
  ASSERT_TRUE(writer.add(formulas[1], leaves));  // the reader alone: what it reads is written with it
  const FormulaProgram program = writer.make(2);
  const double inputs[2] = {0.7, 5.0};
  Rows scratch, out;
  out.take(8);
  program.run(false, inputs, 2, scratch, [&](std::uint32_t) { return FormulaProgram::Out{out.get(), nullptr, nullptr}; });
  const double y = std::sin(0.7 * 3.0) + 5.0;
  EXPECT_TRUE(same(out.get()[0], y * 2.0 + std::cos(y)));
  EXPECT_EQ(out.get()[1], 2.0);
}

}  // namespace
}  // namespace palladion::eval
