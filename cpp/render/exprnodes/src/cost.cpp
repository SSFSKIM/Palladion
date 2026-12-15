#include "palladion/render/exprnodes/cost.h"

#include <algorithm>

#include "palladion/render/exprnodes/package.h"

namespace palladion::render::exprnodes {

namespace {
std::uint64_t main_groups(const StreamsLayout& l) { return (std::uint64_t(l.count) + expr::abi::kGroupSize - 1) / expr::abi::kGroupSize; }
std::uint64_t seam_groups(const StreamsLayout& l) {
  // The seam's dispatches are recorded where there is a seam word (abi.h): (u + v) pairs a step, one word a group.
  return l.seam_words;
}
std::uint64_t per_step(Pass p, const StreamsLayout& l) { return main_groups(l) + (p == Pass::Evaluate ? 0 : seam_groups(l)); }
}  // namespace

Coefficients coefficients(gpu::DeviceClass, Evaluator ev) {
  // Provisional on every class: no sweep has fitted an envelope yet. The figures are apple_tile's, scaled from today's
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
  //     the whole pass were the scan; 2 ns.
  //   per operation of the deepest thread, once a dispatch (kDepth, total = worst = the operations a sample): the
  //     mini's sweep, gate run 20261215-033611-c12-n4-2d-mini-8c300af-38610 (8c300aff9), its operations points (S5
  //     E09, S5 E15 and epicycles 200 at 128 x 128, one step, 4 to 65 units a chunk) show an evaluate dispatch lasting
  //     about as long as its deepest thread whatever its units: Tape 0.58 to 0.77 us an operation (epicycles 200,
  //     5,010 operations: 2.88 ms at 4 units, 3.11 ms at 35); Kernel 13 us (E09, 109) against 26 us (epicycles 200,
  //     4,212) at 4 to 9 units, 3.2 ns an operation over the difference. Erring high: Tape 850 ns, Kernel 8 ns.
  //     Provisional, and high: each per-dispatch bracket adds about 6 us, and on Metal a commit per stamp let idle
  //     time into some brackets (N3's stamp check). The count is per_dispatch: one depth where one dispatch is held to
  //     dispatch_ns, Cost::dispatches (3) depths in totals (plan cost, the time rule, PassSite::estimate_ps).
  // The record holds one step and no chunk; the mini's sweep (grid, steps, operations, two chunk sizes) replaces these.
  // vulkan_core holds no bound unless a test sets dispatch_ns; its rows are the same figures.
  Coefficients c;
  c.dispatch_ps[int(Pass::Evaluate)] = ev == Evaluator::Tape ? 130'000'000 : 25'000'000;
  // Fix-up's and flags' rows stay Provisional as whole rows under N3's single check (calibrate_sweep.h):
  // no one-dispatch chunk exists for this pass; every grid has seam words.
  c.dispatch_ps[int(Pass::Fixup)] = 100'000'000;
  c.dispatch_ps[int(Pass::Flags)] = 10'000'000;
  c.group_ps[int(Pass::Evaluate)] = 24'000;
  c.group_ps[int(Pass::Fixup)] = 16'000;
  c.group_ps[int(Pass::Flags)] = 8'000;
  c.operation_ps = ev == Evaluator::Tape ? 320 : 10;
  c.scan_ps = 2'000;
  c.latency_ps = ev == Evaluator::Tape ? 850'000 : 8'000;
  c.provenance = Coefficients::Provenance::Provisional;  // N3's Cost::provenance: no sweep has calibrated it
  return c;
}

Coefficients finest_fixture(std::uint64_t bound_ns) {
  Coefficients c;
  for (int p = 0; p < 3; ++p) c.group_ps[p] = bound_ns * 1000 / 2 + 1;
  c.name = "finest-chunk fixture";
  return c;
}

graph::Cost cost_of(Pass p, const Coefficients& c) {
  graph::Cost k;
  k.dispatches = kDispatches[int(p)];
  k.fixed_ps = c.dispatch_ps[int(p)];
  k.unit_ps = c.group_ps[int(p)];
  if (p == Pass::Evaluate) k.counts = {{kEvaluations, c.operation_ps}, {kDepth, c.latency_ps}};
  if (p == Pass::Flags) k.counts = {{kSeamScan, c.scan_ps}};
  k.provenance = c.provenance;
  return k;
}

graph::CutAxis axis_of(Pass p) { return {p == Pass::Evaluate ? kGroups : kGroupsSeam, 1, std::nullopt}; }

std::vector<graph::Count> counts_of(const StreamsLayout& l, std::uint64_t operations) {
  const std::uint64_t g = main_groups(l), s = seam_groups(l), group = expr::abi::kGroupSize;
  return {{kGroups, sat_mul(g, l.steps), std::nullopt},
          {kGroupsSeam, sat_mul(sat_add(g, s), l.steps), std::nullopt},
          {kEvaluations, sat_mul(sat_mul(l.count, l.steps), operations), sat_mul(group, operations)},
          {kSeamScan, sat_mul(sat_mul(sat_mul(s, l.steps), group), s), sat_mul(group, s)},
          {kDepth, std::max<std::uint64_t>(1, operations), std::max<std::uint64_t>(1, operations), true}};
}

namespace {
/// PassCut's estimate (instance.cpp): the fixed term and each per-dispatch count `times` times, the rest once.
std::uint64_t charged(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts, const StreamsLayout& l,
                      std::uint64_t e, std::uint64_t times) {
  const graph::Cost k = cost_of(p, c);
  const std::uint64_t ext = extent(p, l);
  std::uint64_t t = sat_add(sat_mul(times, k.fixed_ps), sat_mul(k.unit_ps, e));
  for (const auto& [name, ps] : k.counts) {
    auto it = std::find_if(counts.begin(), counts.end(), [&](const graph::Count& n) { return n.name == name; });
    if (it == counts.end()) continue;
    const std::uint64_t per =
        it->worst ? *it->worst : (ext ? sat_mul(it->total, graph::kCostMargin) / ext + 1 : it->total);
    std::uint64_t term = sat_mul(ps, std::min(it->total, sat_mul(e, per)));
    if (it->per_dispatch) term = sat_mul(term, times);
    t = sat_add(t, term);
  }
  return t;
}
}  // namespace

std::uint64_t estimate_ps(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts,
                          const StreamsLayout& l, std::uint64_t e) {
  return charged(p, c, counts, l, e, kDispatches[int(p)]);
}

std::uint64_t single_ps(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts,
                        const StreamsLayout& l, std::uint64_t e) {
  return charged(p, c, counts, l, e, 1);
}

std::uint64_t extent(Pass p, const StreamsLayout& l) { return per_step(p, l) * l.steps; }

std::vector<Rect> rects(Pass p, const StreamsLayout& l, std::uint64_t begin, std::uint64_t end) {
  std::vector<Rect> out;
  const std::uint64_t n = per_step(p, l), g = main_groups(l);
  end = std::min(end, n * l.steps);
  if (n == 0 || begin >= end) return out;
  // One dispatch's range [lo, hi) of a grid with `width` groups a step, offset `at` inside each step's units.
  const auto cover = [&](bool seam, std::uint64_t at, std::uint64_t width) {
    if (width == 0) return;
    // Per step s, the units [s n + at, s n + at + width) intersected with [begin, end).
    const std::uint64_t s0 = begin / n, s1 = (end - 1) / n;
    std::uint64_t run_first = 0, run_steps = 0;  // a run of steps whose whole grid row is covered
    const auto flush = [&] {
      if (run_steps) out.push_back({seam, 0, std::uint32_t(width), std::uint32_t(run_first), std::uint32_t(run_steps)});
      run_steps = 0;
    };
    for (std::uint64_t s = s0; s <= s1; ++s) {
      const std::uint64_t lo = std::max(begin, s * n + at), hi = std::min(end, s * n + at + width);
      if (lo >= hi) {
        flush();
        continue;
      }
      if (lo == s * n + at && hi == s * n + at + width) {
        if (!run_steps) run_first = s;
        ++run_steps;
        continue;
      }
      flush();
      out.push_back({seam, std::uint32_t(lo - s * n - at), std::uint32_t(hi - lo), std::uint32_t(s), 1});
    }
    flush();
  };
  cover(false, 0, g);
  if (p != Pass::Evaluate) cover(true, g, seam_groups(l));
  return out;
}

}  // namespace palladion::render::exprnodes
