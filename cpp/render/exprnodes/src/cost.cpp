#include "palladion/render/exprnodes/cost.h"

#include <algorithm>

#include "palladion/render/exprnodes/package.h"

namespace palladion::render::exprnodes {

std::uint64_t main_groups(const StreamsLayout& l) { return (std::uint64_t(l.count) + expr::abi::kGroupSize - 1) / expr::abi::kGroupSize; }
std::uint64_t extent(Pass p, const StreamsLayout& l, std::uint32_t side) {
  return p == Pass::Evaluate || p == Pass::Place ? main_groups(l) * l.steps : side ? 0 : (main_groups(l) + l.seam_words) * l.steps;
}
std::uint64_t fold_extent(const StreamsLayout& l, std::uint32_t side) { return l.folds && !side ? main_groups(l) * l.steps : 0; }

Coefficients coefficients(Evaluator ev) {
  // Provisional on every class: no sweep has fitted an envelope. The figures are apple_tile's, scaled from today's
  // Prepass record on the mini (perf/baselines/c1-recomposition/takes/mini/expr-take{1,2}/expr.jsonl: GPU timestamps
  // per pass, medians of 30 dispatches, E01-E20 and S200 at 2^20 samples and the surfaces at 6,144, Tape and Kernel,
  // with and without the derivative stream), each at least about twice what the record needs (provisional_test.cpp
  // checks that every recorded pass is estimated at or above its time with a margin, and prints the largest ratio):
  //   fixed, per dispatch: the 6,144-sample rows, whose time is almost all fixed (fix-up 0.091 ms over its two
  //     dispatches, flags 0.008 ms over two, evaluate 0.012 ms Kernel and 0.064 ms Tape over one), doubled;
  //   per unit: the 2^20-sample rows less the fixed term, over their 16,384 groups and 32 seam groups (fix-up 0.214 ms
  //     at most, flags 0.063 ms; evaluate's base from the lightest Kernel rows, 0.133 ms, and 0.258 ms with the
  //     derivative stream, which the node does not write), about doubled;
  //   per sample-operation: the evaluate rows less fixed and unit, over samples times the evaluator's operations a
  //     sample (Tape: the instructions the tape runs, tape_operations; Kernel: operations_of, state moves and loop
  //     control included), the largest over every expression, at least doubled (provisional_test prints the need:
  //     Tape 150.3 ps and Kernel 1.24 ps under these counts at 8f43426cb; Tape 320, Kernel 10);
  //   per seam word scanned (the flags pass's seam copy, kSeamScan): no row isolates it; the 2^20-sample flags rows
  //     (0.063 ms at most) hold 2,048 copy threads each reading 32 seam words, so a read costs at most 0.96 ns even if
  //     the whole pass were the scan; 2 ns. A fold's corner is charged as such a word: on an L4 it takes 0.27 ns where most
  //     samples lie on folds (Check.WhatAFoldTakes, 2^20 samples folded both ways), and the mini's fix-up takes 2.6 times the L4's.
  //   per operation of the deepest thread, once a dispatch (kDepth, total = worst = the operations a sample): the
  //     mini's sweep, gate run 20261215-033611-c12-n4-2d-mini-8c300af-38610 (8c300aff9), its operations points (S5
  //     E09, S5 E15 and epicycles 200 at 128 x 128, one step, 4 to 65 units a chunk) show an evaluate dispatch lasting
  //     about as long as its deepest thread whatever its units: Tape 0.58 to 0.77 us an operation (epicycles 200,
  //     5,010 operations: 2.88 ms at 4 units, 3.11 ms at 35); Kernel 13 us (E09, 109) against 26 us (epicycles 200,
  //     4,212) at 4 to 9 units, 3.2 ns an operation over the difference. Erring high: Tape 850 ns, Kernel 8 ns.
  //     Provisional, and high: each per-dispatch bracket adds about 6 us, and on Metal a commit per stamp let idle
  //     time into some brackets (N3's stamp check). The count is per_dispatch: one depth where one dispatch is held to
  //     dispatch_ns, as many as the pass declares in totals (plan cost, the time rule, PassSite::estimate_ps).
  // vulkan_core holds no bound unless a test sets dispatch_ns; its rows are the same figures.
  // The figures were set in whole picoseconds; held in femtoseconds (N3's Cost::Fs), each exactly 1,000 times.
  using Fs = graph::Cost::Fs;
  Coefficients c;
  c.dispatch_fs[int(Pass::Evaluate)] = Fs::fs(ev == Evaluator::Tape ? 130'000'000'000 : 25'000'000'000);
  // Fix-up's and flags' fixed figures are two dispatches' (today's main and seam), charged once: an upper bound on one.
  c.dispatch_fs[int(Pass::Fixup)] = Fs::fs(100'000'000'000);
  c.dispatch_fs[int(Pass::Flags)] = Fs::fs(10'000'000'000);
  c.group_fs[int(Pass::Evaluate)] = Fs::fs(24'000'000);
  c.group_fs[int(Pass::Fixup)] = Fs::fs(16'000'000);
  c.group_fs[int(Pass::Flags)] = Fs::fs(8'000'000);
  // Unmeasured: a point is asked about once or twice for each level it slides by, each some hundred operations.
  c.dispatch_fs[int(Pass::Place)] = Fs::fs(25'000'000'000);
  c.group_fs[int(Pass::Place)] = Fs::fs(200'000'000);
  c.operation_fs = Fs::fs(ev == Evaluator::Tape ? 320'000 : 10'000);
  c.scan_fs = Fs::fs(2'000'000);
  c.latency_fs = Fs::fs(ev == Evaluator::Tape ? 850'000'000 : 8'000'000);
  return c;
}

Coefficients finest_fixture(std::uint64_t bound_ns) {
  Coefficients c;
  // Just over half the bound, in picoseconds as it was set, held in femtoseconds exactly.
  for (int p = 0; p < 4; ++p) c.group_fs[p] = graph::Cost::Fs::fs((bound_ns * 1000 / 2 + 1) * 1000);
  return c;
}

graph::Cost cost_of(Pass p, const Coefficients& c, std::uint32_t dispatches) {
  graph::Cost k;
  k.dispatches = dispatches;
  k.fixed = c.dispatch_fs[int(p)];
  k.unit = c.group_fs[int(p)];
  if (p == Pass::Evaluate) k.counts = {{kEvaluations, c.operation_fs}, {kDepth, c.latency_fs}};
  if (p == Pass::Flags) k.counts = {{kSeamScan, c.scan_fs}};
  return k;
}

graph::CutAxis axis_of(Pass p) { return {p == Pass::Evaluate || p == Pass::Place ? kGroups : p == Pass::Fixup ? kGroupsSeam : kGroupsFolds, 1, std::nullopt}; }

std::vector<graph::Count> counts_of(std::span<const Work> surfaces) {
  constexpr std::uint64_t group = expr::abi::kGroupSize;
  std::uint64_t units[3] = {0, 0, 0}, evaluations = 0, scan = 0, worst_scan = 0, deepest = 1;
  for (const auto& [l, operations, side] : surfaces) {
    const std::uint64_t s = side ? 0 : l.seam_words, folds = fold_extent(l, side);
    units[0] = sat_add(units[0], extent(Pass::Evaluate, l));
    units[1] = sat_add(units[1], extent(Pass::Fixup, l, side));
    units[2] = sat_add(units[2], folds);
    evaluations = sat_add(evaluations, sat_mul(sat_mul(l.count, l.steps), operations));
    // Of the folds' threads those of the last two lines each way look (expr_folds.slang), no more than two for each of the seam's;
    // and each may write a corner for every side.
    scan = sat_add(scan, sat_mul(sat_mul(sat_add(sat_mul(s, l.steps), std::min(folds, sat_mul(2 * s, l.steps))), group), s));
    scan = sat_add(scan, sat_mul(sat_mul(folds, group), l.sides()));
    worst_scan = std::max(worst_scan, sat_mul(group, s + (folds ? l.sides() : 0)));
    deepest = std::max(deepest, operations);
  }
  return {{kGroups, units[0], std::nullopt},
          {kGroupsSeam, units[1], std::nullopt},
          {kGroupsFolds, sat_add(units[1], units[2]), std::nullopt},
          {kEvaluations, evaluations, sat_mul(group, deepest)},
          {kSeamScan, scan, worst_scan},
          {kDepth, deepest, deepest, true}};
}

}  // namespace palladion::render::exprnodes
