// The stamp-free calibration's synthetic recovery test (the coordinator's rule for every calibration sweep: a plan
// meets a device only after it recovers a known row). Every run of the design (calibrate_sweep.h, its 408 points)
// executes once on the trace device through N3's real column path (time_each_pass, run_times, measure_point), its
// brackets replaced by synthetic times from a known row, and N3's calibrate_cost fits all six rows (Tape and Kernel x
// evaluate, fix-up, flags). Noise-free, the fit must return the known row exactly (the LP's unique minimum), but for
// fix-up's and flags' fixed term, which the whole-chunk bound raises; perturbed (a 1% slower pass, B read from the
// intercepts, whole-ns rounding), each term must come back at or above its truth and within the factor stated for it
// below (factor()). A term that cannot is not Calibrated by this plan. It also
// checks every run is cut as the design says (K chunks over its extent, the counts recorded and within the
// declaration), rank for every term, and the form of the single check that proves each pass.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <map>

#include "calibrate_sweep.h"
#include "palladion/gpu/trace.h"

namespace palladion::render::exprnodes::test {
namespace {

namespace check = graph::check;

constexpr std::uint64_t kB = 6'000;  // ns: the synthetic bracket constant

/// A known row, per pass picoseconds per column, and how its synthetic times are taken.
struct Truth {
  const char* name;
  std::map<std::string, double> pass[3];
  /// Noise-free: every coefficient a whole nanosecond's multiple of picoseconds, so every target is a whole ns (no
  /// rounding), both passes over the sweep identical, and the empty bracket exactly B. Perturbed: the second pass 1%
  /// slower, the empty bracket `empty_extra_ns` over B (so B is read from the growing shapes' intercepts), and the
  /// targets rounded to whole ns.
  bool noise_free = true;
  double slow = 1.0;               // the second pass's factor
  std::uint64_t empty_extra_ns = 0;
  double at(Pass p, const std::string& column) const {
    const auto it = pass[int(p)].find(column);
    return it == pass[int(p)].end() ? 0 : it->second;
  }
};

/// The noise-free case: with targets from the same charged columns and full rank, the true row is the LP's unique
/// minimum, so the fit must return it exactly (before the headroom), but for fix-up's and flags' fixed term (below).
/// The perturbed case has the table's own balance (cost.cpp: large fixed terms, small units), where depth and the scan
/// must separate from much larger fixed terms.
const Truth kTruths[] = {
    {"noise-free",
     {{{"fixed", 4e6}, {"unit", 2e5}, {kEvaluations, 1000}, {kDepth, 8e5}},
      {{"fixed", 4e6}, {"unit", 1e5}},
      {{"fixed", 4e6}, {"unit", 1e5}, {kSeamScan, 2000}}},
     true, 1.0, 0},
    {"perturbed table-like",
     {{{"fixed", 6e7}, {"unit", 2.4e4}, {kEvaluations, 150}, {kDepth, 6e5}},
      {{"fixed", 9e7}, {"unit", 1.6e4}},
      {{"fixed", 8e6}, {"unit", 8e3}, {kSeamScan, 900}}},
     false, 1.01, 500},
};

/// Fix-up's and flags' fixed term is proved by N3's whole-chunk bound (single >= median - B at a K = 1 run of two
/// dispatches, grid and seam), which charges it once against a bracket holding two: it comes back about twice its truth
/// before the headroom, never exact. The over-charge the coordinator accepted.
bool whole_chunk_fixed(Pass p, const std::string& term) { return term == "fixed" && p != Pass::Evaluate; }

/// The LP's tolerance on an exact recovery (relative).
constexpr double kExact = 1e-6;

/// The stated factor per pass and term: recovered / truth must lie in [1, factor]. The headroom is 1.10 on every term;
/// 1.15 leaves the LP's rounding. Fix-up's and flags' fixed term is proved by N3's whole-chunk bound, which charges it
/// once against a bracket holding two dispatches (grid and seam): it comes back about twice its truth, 2.2 with the
/// headroom (the over-charge the coordinator accepted); 2.3 leaves the rounding.
double factor(Pass p, const std::string& term) { return whole_chunk_fixed(p, term) ? 2.3 : 1.15; }

std::string shape_of(const CalRun& r) { return r.name.substr(0, r.name.rfind(".K")); }

bool ours(const check::RunTime& t) {
  return !t.empty && (t.implementation == kTapeImplementation || t.implementation == kKernelImplementation);
}

TEST(ExprCalibrate, ThePlanRecoversKnownRowsWithinStatedFactors) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const CalDesign d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(d.error, "");
  for (const std::string& l : d.manifest) std::printf("%s\n", l.c_str());
  ASSERT_FALSE(d.runs.empty());

  // One trace execution a run, the structure checked: each point's template is K chunks over the pass's extent, every
  // count recorded, within the declared dispatches, and (one-step chunks) the evaluate chunks one dispatch each, the
  // fix-up and flags chunks two (main and seam).
  std::map<std::string, check::RunExecution> once;
  // Per shape and template, the K = 1 run's columns.
  std::map<std::pair<std::string, Pass>, std::vector<std::pair<std::string, std::uint64_t>>> k1;
  for (const CalRun& r : d.runs) {
    check::RunExecution x = execute_run(*dev, d, r);
    ASSERT_EQ(x.error, "") << r.name;
    for (const check::RunTimes& u : x.units) {
      ASSERT_EQ(u.error, "") << r.name;
      for (const check::RunTime& t : u.runs) {
        if (!ours(t)) continue;
        ASSERT_LT(t.pass, 3u) << r.name;
        const Pass p = Pass(t.pass);
        ASSERT_TRUE(t.recorded) << r.name << " " << pass_name(p);
        for (std::uint32_t n : t.chunk_dispatches) EXPECT_LE(n, kDispatches[t.pass]) << r.name << " " << pass_name(p);
        bool point = false;
        for (const auto& [q, shape] : r.points) point = point || q == p;
        if (!point) continue;
        EXPECT_EQ(t.chunks, r.K) << r.name << " " << pass_name(p);
        EXPECT_EQ(t.units, extent(p, r.l)) << r.name << " " << pass_name(p);
        for (std::uint32_t n : t.chunk_dispatches)
          EXPECT_EQ(n, p == Pass::Evaluate ? 1u : 2u) << r.name << " " << pass_name(p);
        if (r.K != 1) continue;
        k1[{shape_of(r), p}] = t.columns;
      }
    }
    once.emplace(r.name, std::move(x));
  }
  for (const Truth& truth : kTruths) {
    SCOPED_TRACE(truth.name);
    // Synthetic times: a growing shape's run is K times its K = 1 run (the GPU's work is linear in K; the charged
    // columns need not be: the seam scan's min(total, worst x units) grows past K times at K > 1), plus the bracket
    // constant.
    std::map<std::pair<std::string, Pass>, double> per_chunk;
    for (const auto& [key, columns] : k1) {
      double ps = 0;
      for (const auto& [name, v] : columns) ps += truth.at(key.second, name) * double(v);
      per_chunk[key] = ps;
    }
    std::uint32_t sweep_pass = 0;  // which pass over the sweep the execution belongs to
    const ExecuteRun synthetic = [&](const CalRun& r) {
      check::RunExecution x = once.at(r.name);
      for (check::RunTimes& u : x.units)
        for (check::RunTime& t : u.runs) {
          if (t.empty) {
            t.measured_ns = kB + truth.empty_extra_ns;
            continue;
          }
          if (!ours(t)) continue;
          const auto it = per_chunk.find({shape_of(r), Pass(t.pass)});
          if (it == per_chunk.end()) continue;
          const double ps = double(r.K) * it->second * (sweep_pass == 1 ? truth.slow : 1.0);
          if (truth.noise_free) EXPECT_EQ(std::fmod(ps, 1000.0), 0.0) << r.name << ": a target off the whole ns";
          t.measured_ns = kB + std::uint64_t(std::llround(ps / 1000));
        }
      return x;
    };
    // measure_design runs every run of pass 0, then of pass 1: the pass is told by the run count.
    std::size_t executed = 0;
    const std::size_t per_pass = d.runs.size() * (check::kTimingWarmups + check::kTimingRepeats);
    const ExecuteRun counted = [&](const CalRun& r) {
      sweep_pass = std::uint32_t(executed++ / per_pass);
      return synthetic(r);
    };
    std::vector<CalPoint> points = measure_design(*dev, d, 2, counted);
    EXPECT_EQ(points.size(), 408u);
    for (CalPoint& p : points) {
      EXPECT_EQ(p.point.refusal, "");
      EXPECT_FALSE(p.point.eligible) << "a trace device's point is never eligible";
      p.point.eligible = true;  // the synthetic times stand in for a hardware device's
    }
    const std::vector<CalFit> fits = fit_design(points, gpu::DeviceClass::AppleTile, std::string("synthetic ") + truth.name);
    ASSERT_EQ(fits.size(), 6u);
    for (const CalFit& f : fits) {
      SCOPED_TRACE(std::string(evaluator_name(f.ev)) + " " + pass_name(f.pass));
      ASSERT_FALSE(f.c.refused) << f.c.refusal;
      EXPECT_LE(f.c.bracket_ns, kB);
      EXPECT_GE(f.c.bracket_ns, kB - 1);
      if (truth.empty_extra_ns) EXPECT_NE(f.c.bracket_source.find("intercept"), std::string::npos) << f.c.bracket_source;
      for (const check::TermFit& t : f.c.fit) EXPECT_TRUE(t.fitted) << t.name << ": " << t.note;
      EXPECT_EQ(f.c.provenance, graph::Cost::Provenance::Calibrated) << f.c.refusal;
      // Evaluate's K = 1 runs record one dispatch; fix-up's and flags' record two (grid and seam), proved by N3's
      // whole-chunk bound.
      const check::SingleForm form =
          f.pass == Pass::Evaluate ? check::SingleForm::OneDispatchRun : check::SingleForm::WholeChunkBound;
      for (std::uint32_t sweep : {0u, 1u}) {
        ASSERT_TRUE(f.c.single_forms.count(sweep));
        EXPECT_EQ(f.c.single_forms.at(sweep), form) << "sweep pass " << sweep;
      }
      // Recovery, per term. The large grids (128 x 128, 256 x 256: many units, little scan) keep flags' envelope off a
      // unit-only cover, which priced the scan at 0. Noise-free: the optimum (before the headroom) is the truth
      // exactly, but the whole-chunk fixed term, at or above its truth and within twice it. Perturbed: the envelope
      // (with the headroom) at or above its truth and within its stated factor.
      for (const check::TermFit& t : f.c.fit) {
        const double want = truth.at(f.pass, t.name), fitted = t.fitted_ps / want,
                     ratio = double(t.envelope_ps) / want;
        std::printf("calibrate-expr recovery case=\"%s\" evaluator=%s pass=%s term=%s truth_ps=%.0f fitted_ps=%.3f "
                    "fitted_ratio=%.7f recovered_ps=%llu ratio=%.4f factor=%.2f%s\n",
                    truth.name, evaluator_name(f.ev), pass_name(f.pass), t.name.c_str(), want, t.fitted_ps, fitted,
                    (unsigned long long)t.envelope_ps, ratio, factor(f.pass, t.name),
                    whole_chunk_fixed(f.pass, t.name) ? " whole-chunk-fixed" : "");
        if (truth.noise_free) {
          if (whole_chunk_fixed(f.pass, t.name)) {
            EXPECT_GE(fitted, 1.0 - kExact) << t.name;
            EXPECT_LE(fitted, 2.0 + kExact) << t.name;
          } else {
            EXPECT_NEAR(fitted, 1.0, kExact) << t.name << ": not recovered exactly from noise-free targets";
          }
        }
        EXPECT_GE(ratio, 1.0) << t.name << ": recovered under its truth";
        EXPECT_LE(ratio, factor(f.pass, t.name)) << t.name << ": recovered past its stated factor";
      }
    }
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
