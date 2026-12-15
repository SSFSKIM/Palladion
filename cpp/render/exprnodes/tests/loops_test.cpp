// The loop audit's fixtures (D21; the coordinator's rule that every input-dependent trip count is charged): each fixture
// concentrates work in one loop of the expression kernels and shows the declared estimate rising with that loop's work.
//   exprInterpret's `while (pc <= n)` (Tape): the instructions the tape runs, loops included (tape_operations), the
//     kEvaluations count under Tape; a loop whose update is loop-invariant still runs its state moves and LoopEnd.
//   The emitted kernel's `for` loops (Kernel): operations_of, state moves and loop control included, the same count.
//   exprSeamCopy's scan of a step's seam words: kSeamScan, worst unit 64 x the step's seam words.
// The other loops are bounded by constants the unit terms carry (exprFixup's ring of 8, seamPair's 3 neighbours,
// exprSeamDecide's reduction over the 64 threads of its group). Counts saturate: none wraps to a cheap chunk.
#include <gtest/gtest.h>

#include <cstdint>

#include "fixtures.h"
#include "palladion/graph/registry.h"
#include "palladion/render/expr/tape.h"
#include "palladion/render/exprnodes/cost.h"
#include "palladion/render/exprnodes/package.h"

namespace palladion::render::exprnodes::test {
namespace {

using E = pe::Builder::E;

/// (u, v, z) with z a loop of `trips` trips whose update is the parameter v (loop-invariant: the lowered body is
/// empty), nested `depth` deep.
SurfaceCase invariant_loop(std::uint32_t trips, int depth) {
  pe::Builder b;
  const E u = b.param(0), v = b.param(1);
  std::function<E(E, int)> nest = [&](E init, int d) -> E {
    return b.loop(trips, {init}, [&](E, std::span<const E> st) -> std::vector<E> {
      return {d > 1 ? nest(st[0], d - 1) : v};
    })[0];
  };
  return make_case("invariant loop", std::move(b), {u.id, v.id, nest(u, depth).id}, 64, 64, {0, 1, 0, 1}, {0.0f});
}

/// An outer loop of `outer` trips whose body is an inner loop of `inner` trips, initialised from the outer state and
/// updated to the parameter v.
SurfaceCase nested_loops(std::uint32_t outer, std::uint32_t inner) {
  pe::Builder b;
  const E u = b.param(0), v = b.param(1);
  const E r = b.loop(outer, {u}, [&](E, std::span<const E> st) -> std::vector<E> {
    return {b.loop(inner, {st[0]}, [&](E, std::span<const E>) -> std::vector<E> { return {v}; })[0]};
  })[0];
  return make_case("nested loops", std::move(b), {u.id, v.id, r.id}, 64, 64, {0, 1, 0, 1}, {0.0f});
}

struct Counted {
  std::uint64_t tape = 0, kernel = 0;
};
Counted count(const SurfaceCase& c) {
  std::string e;
  auto l = expr::lower(c.graph, c.outputs, 2, e);
  EXPECT_TRUE(l) << e;
  if (!l) return {};
  auto t = expr::compile_tape(*l, e);
  EXPECT_TRUE(t) << e;
  return {t ? tape_operations(t->words) : 0, operations_of(*l)};
}

TEST(ExprLoops, AnInvariantUpdateLoopIsChargedEveryTrip) {
  const Counted small = count(invariant_loop(1'000, 1)), large = count(invariant_loop(1'000'000, 1));
  // Every trip runs at least its state move and LoopEnd (Tape), its state move and control (Kernel).
  EXPECT_GE(small.tape, 2u * 1'000u);
  EXPECT_GE(large.tape, 2u * 1'000'000u);
  EXPECT_GE(small.kernel, 2u * 1'000u);
  EXPECT_GE(large.kernel, 2u * 1'000'000u);
  const StreamsLayout l = streams_layout(1024, 1024, 1);
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    const Coefficients c = coefficients(gpu::DeviceClass::AppleTile, ev);
    const auto ops = [&](const Counted& k) { return ev == Evaluator::Tape ? k.tape : k.kernel; };
    const auto lo = counts_of(l, ops(small)), hi = counts_of(l, ops(large));
    const std::uint64_t e = extent(Pass::Evaluate, l);
    EXPECT_GT(estimate_ps(Pass::Evaluate, c, hi, l, 1), estimate_ps(Pass::Evaluate, c, lo, l, 1));
    EXPECT_GT(estimate_ps(Pass::Evaluate, c, hi, l, e), estimate_ps(Pass::Evaluate, c, lo, l, e));
    EXPECT_GT(single_ps(Pass::Evaluate, c, hi, l, 1), single_ps(Pass::Evaluate, c, lo, l, 1));
    // The whole pass at 1024^2 is far over apple_tile's bound in one dispatch, so the lowering must cut it (or refuse
    // it).
    EXPECT_GT(single_ps(Pass::Evaluate, c, hi, l, e), graph::kAppleTileDispatchNs * 1000);
  }
}

TEST(ExprLoops, ALoopRunsItsBodyOnlyAsOftenAsItsParentRuns) {
  // An outer loop of 0 trips never enters its body: its inner loop's trips are charged nothing.
  constexpr std::uint32_t kInner = 10'000'000;
  const Counted none = count(nested_loops(0, kInner)), once = count(nested_loops(1, kInner)),
                twice = count(nested_loops(2, kInner));
  EXPECT_LT(none.tape, 64u);
  EXPECT_LT(none.kernel, 64u);
  // An outer loop of 2 trips runs the inner loop's trips twice: twice one trip's charge, to within the outer loop's
  // own few operations.
  EXPECT_GE(once.tape, 2ull * kInner);
  EXPECT_GE(once.kernel, 2ull * kInner);
  EXPECT_GE(twice.tape, 2 * once.tape - 64);
  EXPECT_LE(twice.tape, 2 * once.tape + 64);
  EXPECT_GE(twice.kernel, 2 * once.kernel - 64);
  EXPECT_LE(twice.kernel, 2 * once.kernel + 64);
}

// Every corpus surface's finest chunk, on every pass, under each evaluator's provisional row, is within apple_tile's
// default bound: the deepest thread's term (kDepth) refuses none. Prints the count refused and the largest finest
// evaluate dispatch per evaluator.
TEST(ExprLoops, NoCorpusSurfaceIsRefusedAtItsFinestChunk) {
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    const Coefficients c = coefficients(gpu::DeviceClass::AppleTile, ev);
    std::size_t surfaces = 0, refused = 0;
    double largest_ms = 0;
    std::string largest;
    for (const SurfaceCase& sc : corpus_cases()) {
      std::string e;
      auto l = expr::lower(sc.graph, sc.outputs, 2, e);
      ASSERT_TRUE(l) << sc.name << ": " << e;
      auto t = expr::compile_tape(*l, e);
      ASSERT_TRUE(t) << sc.name << ": " << e;
      const std::uint64_t ops = ev == Evaluator::Tape ? tape_operations(t->words) : operations_of(*l);
      const StreamsLayout lay = streams_layout(sc.u, sc.v, steps_of(sc));
      const auto counts = counts_of(lay, ops);
      ++surfaces;
      bool over = false;
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
        const std::uint64_t est = single_ps(p, c, counts, lay, 1);  // what the bound holds
        over = over || est > graph::kAppleTileDispatchNs * 1000;
        if (p == Pass::Evaluate && double(est) / 1e9 > largest_ms) largest_ms = double(est) / 1e9, largest = sc.name;
      }
      refused += over;
      EXPECT_FALSE(over) << (ev == Evaluator::Tape ? "tape " : "kernel ") << sc.name << ": its finest chunk is over apple_tile's bound";
    }
    std::printf("{\"evaluator\": \"%s\", \"corpus_surfaces\": %zu, \"refused_at_finest\": %zu, "
                "\"largest_finest_evaluate_ms\": %.3f, \"surface\": \"%s\"}\n",
                ev == Evaluator::Tape ? "tape" : "kernel", surfaces, refused, largest_ms, largest.c_str());
  }
}

TEST(ExprLoops, NestedTripCountsSaturateRatherThanWrap) {
  // Three nested loops of 2^23 trips: 2^69 a sample.
  const Counted k = count(invariant_loop(1u << 23, 3));
  EXPECT_EQ(k.tape, UINT64_MAX);
  EXPECT_EQ(k.kernel, UINT64_MAX);
  // 2^44 operations a sample on 1024^2 samples is 2^64: the count saturates, it does not wrap to 0.
  const StreamsLayout l = streams_layout(1024, 1024, 1);
  const auto counts = counts_of(l, std::uint64_t(1) << 44);
  for (const graph::Count& n : counts)
    if (n.name == kEvaluations) {
      EXPECT_EQ(n.total, UINT64_MAX);
      EXPECT_EQ(n.worst, std::optional<std::uint64_t>(64ull << 44));
    }
  const Coefficients c = coefficients(gpu::DeviceClass::AppleTile, Evaluator::Kernel);
  EXPECT_GT(single_ps(Pass::Evaluate, c, counts, l, 1), graph::kAppleTileDispatchNs * 1000);
  EXPECT_EQ(estimate_ps(Pass::Evaluate, c, counts_of(l, UINT64_MAX), l, extent(Pass::Evaluate, l)), UINT64_MAX);
}

TEST(ExprLoops, TheSeamScanIsChargedByTheGridsLength) {
  const Coefficients c = coefficients(gpu::DeviceClass::AppleTile, Evaluator::Tape);
  std::uint64_t last_one = 0, last_whole = 0;
  for (std::uint32_t v : {1'000u, 100'000u, 2'000'000u}) {
    const StreamsLayout l = streams_layout(2, v, 1);
    const auto counts = counts_of(l, 1);
    for (const graph::Count& n : counts)
      if (n.name == kSeamScan) {
        EXPECT_EQ(n.worst, std::optional<std::uint64_t>(64ull * l.seam_words));
        EXPECT_EQ(n.total, 64ull * l.seam_words * l.seam_words);
      }
    const std::uint64_t one = estimate_ps(Pass::Flags, c, counts, l, 1),
                        whole = estimate_ps(Pass::Flags, c, counts, l, extent(Pass::Flags, l));
    EXPECT_GT(one, last_one);
    EXPECT_GT(whole, last_whole);
    last_one = one, last_whole = whole;
  }
  // 2 x 2,000,000: 31,251 seam words; the whole flags pass is estimated over the bound, so it is cut.
  const StreamsLayout l = streams_layout(2, 2'000'000, 1);
  EXPECT_EQ(l.seam_words, 31'251u);
  EXPECT_GT(single_ps(Pass::Flags, c, counts_of(l, 1), l, extent(Pass::Flags, l)), graph::kAppleTileDispatchNs * 1000);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
