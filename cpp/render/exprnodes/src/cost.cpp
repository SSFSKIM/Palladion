#include "palladion/render/exprnodes/cost.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>

#include "palladion/render/exprnodes/kernels.h"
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

Coefficients provisional_coefficients(Evaluator ev) {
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
  //     dispatch_ns, Cost::dispatches (1, fused) depths in totals (plan cost, the time rule, PassSite::estimate_ps).
  // The record holds one step and no chunk; the mini's sweep (grid, steps, operations, two chunk sizes) replaces these.
  // vulkan_core holds no bound unless a test sets dispatch_ns; its rows are the same figures.
  // The figures were set in whole picoseconds; held in femtoseconds (N3's Cost::Fs), each exactly 1,000 times.
  using Fs = graph::Cost::Fs;
  Coefficients c;
  c.dispatch_fs[int(Pass::Evaluate)] = Fs::fs(ev == Evaluator::Tape ? 130'000'000'000 : 25'000'000'000);
  // Fix-up's and flags' fixed figures are the separate form's two dispatches' (main and seam), charged once a fused
  // chunk: an upper bound on one dispatch until the fused re-sit measures it.
  c.dispatch_fs[int(Pass::Fixup)] = Fs::fs(100'000'000'000);
  c.dispatch_fs[int(Pass::Flags)] = Fs::fs(10'000'000'000);
  c.group_fs[int(Pass::Evaluate)] = Fs::fs(24'000'000);
  c.group_fs[int(Pass::Fixup)] = Fs::fs(16'000'000);
  c.group_fs[int(Pass::Flags)] = Fs::fs(8'000'000);
  c.operation_fs = Fs::fs(ev == Evaluator::Tape ? 320'000 : 10'000);
  c.scan_fs = Fs::fs(2'000'000);
  c.latency_fs = Fs::fs(ev == Evaluator::Tape ? 850'000'000 : 8'000'000);
  // N3's Cost::provenance: no sweep has calibrated these (by Pass; the default).
  return c;
}

Coefficients coefficients(gpu::DeviceClass, Evaluator ev) {
  // Provisional on every class and form. Sitting 125436's apple_tile fix-up and flags rows (sitting_125436_rows) were
  // withdrawn as Calibrated with the fused form (the coordinator's ruling, 2026-12-16): they were measured on the
  // separate kernels, whose chunks record 2 and 4 dispatches, so they claim nothing of the fused kernels, and no
  // constant declaration of the separate form equals what its chunks record. The fused re-sit's rows replace them.
  return provisional_coefficients(ev);
}

Coefficients sitting_125436_rows(Evaluator ev) {
  Coefficients c = provisional_coefficients(ev);
  // A record, priced nowhere in production (coefficients()): measured on the separate kernels (today's four fix-up and
  // flags pipelines), whose chunks recorded 2 dispatches inside a step and 4 across steps against the 6 declared.
  // apple_tile's fix-up and flags rows as the coordinator read them Calibrated (2026-12-16), from sitting
  // 20261216-125436-c12-n4-2d-mini-d239209-35696 (n4-expr-calibrate at d239209f6 on the mini; its artifacts record
  // the run id "artifacts", check.sh's directory name before 055fd4367), refitted by pld-exprnodes-refit at 49726664e
  // on N3's exact solver (d0b7275d7), each point entered at its larger pass, the sitting's between-pass verdict pooled
  // over its six artifacts: 8 of 204 pairs apart by more than 10%, sign p = 0.73, none at 1 ms (a, b, c hold). The
  // sitting: load 5.67 at launch; mediaanalysisd running after a reboot; the after-read logged 96% device
  // utilization. These rows price the awake device: the wake (about 85 us after the per-execution CPU stretch) lands
  // on the evaluate bracket ahead of these brackets and is not in them. A quiet re-sit is owed and replaces these rows
  // if it passes. Fixed is raised 2x by the whole-chunk bound (no one-dispatch chunk exists for these passes; every
  // grid has seam words). Calibrated holds only inside the swept ranges, one fixed a dispatch and a unit of 4 to 1,032
  // units a chunk (and for flags, expr.seam_scan 256 to 802,880 a chunk); nothing here enforces that yet: N3's
  // out-of-range line, its next row, lands before any consumer schedules on these rows. The evaluate rows stay
  // provisional: the sitting's evaluate terms carry the wake and are written nowhere. Withdrawn with the fused form.
  // Measured and written in whole picoseconds (the refit then rounded each term up to one); held in femtoseconds, each
  // exactly 1,000 times its picosecond figure, its record unchanged.
  using Fs = graph::Cost::Fs;
  if (ev == Evaluator::Tape) {
    // tape.fixup: 0 of 28 pairs disagree; B 4375 ns from the tiny shapes' empty median, over-charge 0.
    c.dispatch_fs[int(Pass::Fixup)] = Fs::fs(9'394'253'000);  // raised from 4,270,115 to 8,540,230 ps, + 10%
    c.group_fs[int(Pass::Fixup)] = Fs::fs(14'991'000);
    // tape.flags: 5 of 28 pairs disagree, a sweep whose shapes sit near the timer's noise: each point at its larger
    // pass, judged by the sitting. B 4375 ns from the tiny shapes' empty median, over-charge 0.
    c.dispatch_fs[int(Pass::Flags)] = Fs::fs(5'982'755'000);  // raised from 2,719,434 to 5,438,868 ps, + 10%
    c.group_fs[int(Pass::Flags)] = Fs::fs(703'000);
    c.scan_fs = Fs::fs(24'000);
  } else {
    // kernel.fixup: 1 of 28 pairs disagree; B 4017 ns from a qualifying intercept, over-charge 254 ns.
    c.dispatch_fs[int(Pass::Fixup)] = Fs::fs(11'618'040'000);  // raised from 5,280,927 to 10,561,854 ps, + 10%
    c.group_fs[int(Pass::Fixup)] = Fs::fs(9'697'000);
    // kernel.flags: 1 of 28 pairs disagree; B 3590 ns from a qualifying intercept, over-charge 681 ns.
    c.dispatch_fs[int(Pass::Flags)] = Fs::fs(5'927'001'000);  // raised from 2,694,091 to 5,388,182 ps, + 10%
    c.group_fs[int(Pass::Flags)] = Fs::fs(2'192'000);
    c.scan_fs = Fs::fs(19'000);
  }
  c.provenance[int(Pass::Fixup)] = graph::Cost::Provenance::Calibrated;
  c.provenance[int(Pass::Flags)] = graph::Cost::Provenance::Calibrated;
  return c;
}

Coefficients finest_fixture(std::uint64_t bound_ns) {
  Coefficients c;
  // Just over half the bound, in picoseconds as it was set, held in femtoseconds exactly.
  for (int p = 0; p < 3; ++p) c.group_fs[p] = graph::Cost::Fs::fs((bound_ns * 1000 / 2 + 1) * 1000);
  c.name = "finest-chunk fixture";
  return c;
}

graph::Cost cost_of(Pass p, const Coefficients& c, Form f) {
  graph::Cost k;
  k.dispatches = dispatches_of(p, f);
  k.fixed = c.dispatch_fs[int(p)];
  k.unit = c.group_fs[int(p)];
  if (p == Pass::Evaluate) k.counts = {{kEvaluations, c.operation_fs}, {kDepth, c.latency_fs}};
  if (p == Pass::Flags) k.counts = {{kSeamScan, c.scan_fs}};
  k.provenance = c.provenance[int(p)];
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
/// PassCut's estimate (instance.cpp's price and estimate): in femtoseconds, the fixed term and each per-dispatch count
/// `times` times, the rest once, every product saturating at the femtoseconds of the largest picosecond figure; the sum
/// ceiled to whole picoseconds once.
std::uint64_t charged(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts, const StreamsLayout& l,
                      std::uint64_t e, std::uint64_t times) {
  using U = unsigned __int128;
  constexpr U kMaxFs = U(std::numeric_limits<std::uint64_t>::max()) * 1000;
  const auto cap = [&](U v) { return std::min(v, kMaxFs); };
  const graph::Cost k = cost_of(p, c, Form::Fused);
  const std::uint64_t ext = std::max<std::uint64_t>(extent(p, l), 1);
  U t = cap(cap(U(times) * U(k.fixed.value())) + cap(U(k.unit.value()) * U(e)));
  for (const auto& [name, price] : k.counts) {
    auto it = std::find_if(counts.begin(), counts.end(), [&](const graph::Count& n) { return n.name == name; });
    if (it == counts.end()) continue;
    const std::uint64_t per =
        it->worst ? *it->worst
                  : std::uint64_t(std::min<U>((U(it->total) * graph::kCostMargin + ext - 1) / ext,
                                              U(std::numeric_limits<std::uint64_t>::max())));
    U term = cap(U(price.value()) * std::min<U>(U(it->total), U(per) * U(e)));
    if (it->per_dispatch) term = cap(term * U(times));
    t = cap(t + term);
  }
  return std::uint64_t((t + 999) / 1000);
}
}  // namespace

std::uint64_t estimate_ps(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts,
                          const StreamsLayout& l, std::uint64_t e, Form f) {
  return charged(p, c, counts, l, e, dispatches_of(p, f));
}

std::uint64_t single_ps(Pass p, const Coefficients& c, const std::vector<graph::Count>& counts,
                        const StreamsLayout& l, std::uint64_t e) {
  return charged(p, c, counts, l, e, 1);
}

std::uint64_t extent(Pass p, const StreamsLayout& l) { return per_step(p, l) * l.steps; }

FusedDispatch fused_dispatch(Pass p, const StreamsLayout& l, std::uint64_t begin, std::uint64_t end) {
  FusedDispatch d;
  const std::uint64_t whole = extent(p, l);
  end = std::min(end, whole);
  if (begin >= end) return d;
  if (whole > UINT32_MAX) throw std::logic_error("exprnodes: a pass's axis of " + std::to_string(whole) + " units");
  const std::uint64_t units = end - begin;
  d.begin = std::uint32_t(begin), d.end = std::uint32_t(end);
  d.units_a_step = std::uint32_t(per_step(p, l)), d.main_units = std::uint32_t(main_groups(l));
  d.x = std::uint32_t(std::min<std::uint64_t>(units, kFold));
  d.y = std::uint32_t((units + kFold - 1) / kFold);
  return d;
}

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
