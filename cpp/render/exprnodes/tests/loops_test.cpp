// The loop audit's fixtures (D21; the coordinator's rule that every input-dependent trip count is charged): each fixture
// concentrates work in one loop of the expression kernels and shows the declared estimate rising with that loop's work.
//   exprInterpret's `while (pc <= n)` (Tape): the instructions the tape runs, loops included (tape_operations), the
//     kEvaluations count under Tape; a loop whose update is loop-invariant still runs its state moves and LoopEnd.
//   The emitted kernel's `for` loops (Kernel): operations_of, state moves and loop control included, the same count.
//   exprSeamCopy's scan of a step's seam words: kSeamScan, worst unit 64 x the step's seam words.
// The other loops are bounded by constants the unit terms carry (exprFixup's ring of 8 and the flags of at most 64 steps, seamPair's 3 neighbours,
// exprSeamDecide's reduction over the 64 threads of its group), and the halving by which a workgroup finds its surface by
// the logarithm of a node's surfaces. Counts saturate: none wraps to a cheap chunk.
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
    const auto cut = [&](const Counted& k) {
      return priced(Pass::Evaluate, coefficients(ev), {{l, ev == Evaluator::Tape ? k.tape : k.kernel}});
    };
    const graph::PassCut lo = cut(small), hi = cut(large);
    EXPECT_GT(hi.single(1), lo.single(1));
    EXPECT_GT(hi.single(hi.extent), lo.single(lo.extent));
    // The whole pass at 1024^2 is far over apple_tile's bound in one dispatch, so the lowering must cut it (or refuse
    // it).
    EXPECT_GT(hi.single(hi.extent), graph::kAppleTileDispatchNs * 1000);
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
// default bound: the deepest thread's term (kDepth) refuses none.
TEST(ExprLoops, NoCorpusSurfaceIsRefusedAtItsFinestChunk) {
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    for (const SurfaceCase& sc : corpus_cases()) {
      SCOPED_TRACE((ev == Evaluator::Tape ? "tape " : "kernel ") + sc.name);
      const Counted k = count(sc);
      const Work work{streams_layout(sc.u, sc.v, steps_of(sc)), ev == Evaluator::Tape ? k.tape : k.kernel};
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags})
        EXPECT_LE(priced(p, coefficients(ev), {work}).single(1), graph::kAppleTileDispatchNs * 1000) << "pass " << int(p);
    }
  }
}

// Where a surface lies about (about), of the corpus' surfaces: the box holds what the tape makes of a finer grid.
TEST(ExprLoops, AboutWhereASurfaceLiesHoldsIt) {
  int known = 0, held = 0;
  for (const SurfaceCase& c : corpus_cases()) {
    Resources res;
    const auto d = kernel_draw(c, res, leaf_count_of(c));
    const auto package = Package::open(res.fn(), {{d.kernel.kernel, d.kernel.outputs}});
    const Surface* s = package->find(d.kernel.kernel, d.kernel.outputs);
    ASSERT_NE(s, nullptr);
    for (std::uint32_t step = 0; step < steps_of(c); ++step) {
      const auto box = about(*package, d.kernel, step);
      if (!box) continue;
      ++known;
      const auto leaves = std::span(c.leaves).subspan(std::size_t(step) * d.kernel.leaf_count, d.kernel.leaf_count);
      bool in = true;
      for (int j = 0; j <= 20; ++j)
        for (int i = 0; i <= 20; ++i) {
          const auto p = expr::run_tape(s->tape, std::lerp(c.domain[0], c.domain[1], float(i) / 20), std::lerp(c.domain[2], c.domain[3], float(j) / 20), leaves).p;
          for (std::size_t a = 0; a < 3; ++a) in = in && !(p[a] < (*box)[a] || p[a] > (*box)[3 + a]);
        }
      held += in;
      // The hemisphere drops straight down at its rim, between two of the places.
      if (!c.name.contains("hemi") && (c.name.contains("sphere") || c.name.contains("ripple"))) EXPECT_TRUE(in) << c.name;
    }
  }
  std::printf("[about] %d of %d boxes hold their surface\n", held, known);
  EXPECT_GE(known, 10);
  EXPECT_GE(10 * held, 9 * known);  // of the others a part between the places goes farther
}

TEST(ExprLoops, NestedTripCountsSaturateRatherThanWrap) {
  // Three nested loops of 2^23 trips: 2^69 a sample.
  const Counted k = count(invariant_loop(1u << 23, 3));
  EXPECT_EQ(k.tape, UINT64_MAX);
  EXPECT_EQ(k.kernel, UINT64_MAX);
  // 2^44 operations a sample on 1024^2 samples is 2^64: the count saturates, it does not wrap to 0.
  const StreamsLayout l = streams_layout(1024, 1024, 1);
  const std::vector<Work> work = {{l, std::uint64_t(1) << 44}};
  for (const graph::Count& n : counts_of(work))
    if (n.name == kEvaluations) {
      EXPECT_EQ(n.total, UINT64_MAX);
      EXPECT_EQ(n.worst, std::optional<std::uint64_t>(64ull << 44));
    }
  EXPECT_GT(priced(Pass::Evaluate, coefficients(Evaluator::Kernel), work).single(1), graph::kAppleTileDispatchNs * 1000);
}

TEST(ExprLoops, TheSeamScanIsChargedByTheGridsLength) {
  const auto cut = [](std::uint32_t v) {
    return priced(Pass::Flags, coefficients(Evaluator::Tape), {{streams_layout(2, v, 1), 1}});
  };
  const graph::PassCut narrow[] = {cut(1'000), cut(100'000), cut(2'000'000)};
  for (int i = 0; i < 2; ++i) {
    EXPECT_GT(narrow[i + 1].single(1), narrow[i].single(1));
    EXPECT_GT(narrow[i + 1].single(narrow[i + 1].extent), narrow[i].single(narrow[i].extent));
  }
  // 2 x 2,000,000: 31,251 seam words; the whole flags pass is estimated over the bound, so it is cut.
  EXPECT_GT(narrow[2].single(narrow[2].extent), graph::kAppleTileDispatchNs * 1000);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
