// The stamp-free calibration's synthetic recovery test (the coordinator's rule for every calibration sweep: a plan
// meets a device only after it recovers a known row). Every run of the design (calibrate_sweep.h, its 408 points)
// executes once on the trace device through N3's real column path (time_each_pass, run_times, measure_point), its
// brackets replaced by synthetic times from a known row, and N3's calibrate_cost fits all six rows (Tape and Kernel x
// evaluate, fix-up, flags). Noise-free, the fit must return the known row exactly (the LP's unique minimum), but for
// fix-up's and flags' fixed term, which the whole-chunk bound raises; perturbed (a 1% slower pass, B read from the
// intercepts, whole-ns rounding), each term must come back at or above its truth and within the factor stated for it
// below (factor()); noisy (each run's work off by up to 2% either way per pass, B exact), B must still be read and
// every term recovered the same way. A term that cannot is not Calibrated by this plan. It also
// checks every run is cut as the design says (K chunks over its extent, the counts recorded and within the
// declaration), rank for every term, and the form of the single check that proves each pass.
#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <map>

#include "calibrate_sweep.h"
#include "palladion/graph/check/calibrate_io.h"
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
  /// Noisy: each run's work, in each pass over the sweep, off by up to this fraction either way (a fixed pseudo-random
  /// draw per run and pass, the same over its executions), B exact: the intercepts of the large-chunk shapes spread.
  double noise = 0;
  /// Kernel's evaluate row where it differs from Tape's (empty: the same).
  std::map<std::string, double> kernel_evaluate = {};
  double at(Evaluator ev, Pass p, const std::string& column) const {
    const auto& m = ev == Evaluator::Kernel && p == Pass::Evaluate && !kernel_evaluate.empty() ? kernel_evaluate : pass[int(p)];
    const auto it = m.find(column);
    return it == m.end() ? 0 : it->second;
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
    // Noisy: the table's units and counts per evaluator, with fixed terms of the order the tiny shapes assume
    // (kNominalDispatchPs), the premise under which a tiny shape is tiny on the device (the mini's B lines show it).
    {"noisy",
     {{{"fixed", 1e7}, {"unit", 2.4e4}, {kEvaluations, 150}, {kDepth, 6e5}},
      {{"fixed", 1.5e7}, {"unit", 1.6e4}},
      {{"fixed", 5e6}, {"unit", 8e3}, {kSeamScan, 900}}},
     false, 1.0, 0, 0.02,
     {{"fixed", 1e7}, {"unit", 2.4e4}, {kEvaluations, 10}, {kDepth, 8e3}}},
};

/// A draw in [-1, 1], fixed per run and pass over the sweep (FNV-1a).
double draw(const std::string& run, std::uint32_t pass) {
  std::uint64_t h = 1469598103934665603ull;
  for (char c : run + "#" + std::to_string(pass)) h = (h ^ std::uint8_t(c)) * 1099511628211ull;
  return double(h % 2'000'001) / 1e6 - 1.0;
}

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

/// The stated factor under noise (each run's work off by up to 2% either way per pass): the minimum-sum envelope covers
/// a noisy run's excess through whichever terms are cheapest over the sweep, so terms rise past the headroom. Seen at
/// 9a301eb12 plus the tiny-shape B: evaluate's unit up to 2.10 (Tape: a small term beside depth, 24 ns a group,
/// carrying S200's ms-long runs' excess), whole-chunk fixed up to 2.38, every other term up to 1.22. Stated: 2.5 on
/// evaluate's unit and fix-up's whole-chunk fixed term, 1.3 on the rest. Flags' whole-chunk fixed term: 3.0 (the
/// coordinator's ruling, 2026-12-16). It comes back twice its truth by the whole-chunk bound before any noise, and a
/// widened design's large flags grids (2 x 8,192 and up: thousands of units and millions of seam words a chunk)
/// dominate the fit, so the small grids' noise moves it furthest: 2.56 and 2.74 on two widened designs (sizing at
/// 9e08d4976). This is the over-charge side only: every term's floor stays 1.0 (recovered at or above its truth).
double noisy_factor(Pass p, const std::string& term) {
  if (p == Pass::Flags && whole_chunk_fixed(p, term)) return 3.0;
  return whole_chunk_fixed(p, term) || (p == Pass::Evaluate && term == "unit") ? 2.5 : 1.3;
}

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
        for (const CalRun::Point& q : r.points) point = point || q.pass == p;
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
      const Evaluator ev = key.first.rfind("kernel.", 0) == 0 ? Evaluator::Kernel : Evaluator::Tape;
      for (const auto& [name, v] : columns) ps += truth.at(ev, key.second, name) * double(v);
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
          const double ps = double(r.K) * it->second * (sweep_pass == 1 ? truth.slow : 1.0) *
                            (1.0 + truth.noise * draw(r.name, sweep_pass));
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
      p.point.executor = "hardware", p.point.validated = false, p.point.timestamps = true;
    }
    const std::string run_id = std::string("synthetic-") + truth.name;
    const std::vector<CalFit> fits = fit_design(points, gpu::DeviceClass::AppleTile, run_id);
    // The refit's path: the six artifacts written as the sitting writes them, read back and refitted through the same
    // specs, give the same rows.
    {
      const std::filesystem::path dir = std::filesystem::path(::testing::TempDir()) / ("exprnodes-artifacts-" + std::string(truth.name));
      std::filesystem::remove_all(dir);
      std::filesystem::create_directories(dir);
      CalArtifacts artifacts;
      std::string e;
      ASSERT_TRUE(artifacts.open(dir.string(), run_id, gpu::DeviceClass::AppleTile, &e)) << e;
      for (const CalPoint& p : points) ASSERT_TRUE(artifacts.add(p, &e)) << e;
      ASSERT_TRUE(artifacts.close(&e)) << e;
      for (const CalFit& f : fits) {
        const std::string name = calibration_fit_name(f.ev, f.pass);
        const auto art = check::read_calibration_artifact((dir / calibration_artifact_file(name)).string(), &e);
        ASSERT_TRUE(art) << name << ": " << e;
        const check::CostCalibration again =
            check::refit_calibration(*art, name, calibration_spec(f.ev, f.pass, art->run_id, art->device_class).spec);
        ASSERT_EQ(again.refusal, f.c.refusal) << name;
        ASSERT_EQ(again.fit.size(), f.c.fit.size()) << name;
        for (std::size_t i = 0; i < again.fit.size(); ++i)
          EXPECT_EQ(again.fit[i].envelope_ps, f.c.fit[i].envelope_ps) << name << " " << again.fit[i].name;
        EXPECT_EQ(again.provenance, f.c.provenance) << name;
        EXPECT_EQ(again.bracket_ns, f.c.bracket_ns) << name;
        // A spec rebuilt otherwise is refused by name.
        check::CalibrationSpec other = calibration_spec(f.ev, f.pass, art->run_id, art->device_class).spec;
        other.dispatches += 1;
        EXPECT_EQ(check::refit_calibration(*art, name, other).refusal.rfind("refit refused: ", 0), 0u) << name;
      }
      // PLD_EXPRNODES_KEEP_ARTIFACTS: a copy of the six (eligible, synthetic) for pld-exprnodes-refit's own read.
      if (const char* keep = std::getenv("PLD_EXPRNODES_KEEP_ARTIFACTS"); keep && *keep) {
        const std::filesystem::path to = std::filesystem::path(keep) / truth.name;
        std::filesystem::create_directories(to);
        std::filesystem::copy(dir, to, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
      }
      // A sitting the GPU-quiet guard refused after its measurement (REFUSED beside the artifacts) is refused by name.
      EXPECT_FALSE(calibration_sitting_refused(dir.string()));
      { std::ofstream(dir / "REFUSED") << "the sitting is refused: the GPU was not quiet after the measurement\n"
                                       << "a palladiond is alive (pid 7)\n"; }
      const auto why = calibration_sitting_refused((dir / calibration_artifact_file("tape.fixup")).string());
      ASSERT_TRUE(why);
      EXPECT_NE(why->find("a palladiond is alive (pid 7)"), std::string::npos) << *why;
      std::filesystem::remove_all(dir);
    }
    ASSERT_EQ(fits.size(), 6u);
    for (const CalFit& f : fits) {
      SCOPED_TRACE(std::string(evaluator_name(f.ev)) + " " + pass_name(f.pass));
      ASSERT_FALSE(f.c.refused) << f.c.refusal;
      EXPECT_LE(f.c.bracket_ns, kB);
      // Under noise B is the least of the qualifying intercepts and the empty median: below kB, never refused.
      EXPECT_GE(f.c.bracket_ns, truth.noise ? kB / 2 : kB - 1) << f.c.bracket_source;
      if (truth.empty_extra_ns) EXPECT_NE(f.c.bracket_source.find("intercept"), std::string::npos) << f.c.bracket_source;
      for (const check::TermFit& t : f.c.fit) EXPECT_TRUE(t.fitted) << t.name << ": " << t.note;
      EXPECT_EQ(f.c.provenance, graph::Cost::Provenance::Calibrated) << f.c.refusal;
      // What fixes the fixed term is named (fixed_determination). Without noise a determining point accepts it on
      // fix-up and flags; under noise which points the LP's row meets moves, and the verdict is printed, not asserted.
      EXPECT_GT(f.fixed.determining, 0u);
      if (!truth.noise && f.pass != Pass::Evaluate) EXPECT_TRUE(f.fixed.accepted) << "best share " << f.fixed.best_share;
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
        const double stated = truth.noise ? noisy_factor(f.pass, t.name) : factor(f.pass, t.name);
        const double want = truth.at(f.ev, f.pass, t.name), fitted = t.fitted_ps / want,
                     ratio = double(t.envelope_ps) / want;
        std::printf("calibrate-expr recovery case=\"%s\" evaluator=%s pass=%s term=%s truth_ps=%.0f fitted_ps=%.3f "
                    "fitted_ratio=%.7f raised_from_ratio=%s recovered_ps=%llu ratio=%.4f factor=%.2f%s\n",
                    truth.name, evaluator_name(f.ev), pass_name(f.pass), t.name.c_str(), want, t.fitted_ps, fitted,
                    t.raised_from_ps ? std::to_string(*t.raised_from_ps / want).c_str() : "na",
                    (unsigned long long)t.envelope_ps, ratio, stated,
                    whole_chunk_fixed(f.pass, t.name) ? " whole-chunk-fixed" : "");
        if (truth.noise_free) {
          if (whole_chunk_fixed(f.pass, t.name)) {
            EXPECT_GE(fitted, 1.0 - kExact) << t.name;
            EXPECT_LE(fitted, 2.0 + kExact) << t.name;
            // Where N3's two-stage fit raised it, its stage-1 figure (the LP's own) is the truth exactly.
            if (t.raised_from_ps) EXPECT_NEAR(*t.raised_from_ps / want, 1.0, kExact) << t.name << ": stage 1 not exact";
          } else {
            EXPECT_NEAR(fitted, 1.0, kExact) << t.name << ": not recovered exactly from noise-free targets";
          }
        }
        EXPECT_GE(ratio, 1.0) << t.name << ": recovered under its truth";
        EXPECT_LE(ratio, stated) << t.name << ": recovered past its stated factor";
      }
    }
  }
}

// The warm-up's stopping rule (calibrate_sweep.h): rounds until two successive medians agree within 2% of the smaller,
// at most the bound; a round without a median stops it by name.
TEST(ExprCalibrate, TheWarmUpStopsOnTwoAgreeingMedians) {
  const auto seq = [](std::vector<std::optional<std::uint64_t>> v) {
    return [v](std::uint32_t round, std::string* e) -> std::optional<std::uint64_t> {
      if (round > v.size()) {
        *e = "past the sequence";
        return std::nullopt;
      }
      if (!v[round - 1]) *e = "the run failed";
      return v[round - 1];
    };
  };
  // A cold device settling (the sitting's 1.3 to 2.5x): steady on the first two medians within 2%.
  WarmUp w = warm_until_steady(seq({250, 180, 130, 101, 100, 100}), 16, 0.02);
  EXPECT_TRUE(w.steady);
  EXPECT_EQ(w.error, "");
  EXPECT_EQ(w.medians_ps, (std::vector<std::uint64_t>{250, 180, 130, 101, 100}));
  // The edge: 2% of the smaller agrees, past it does not.
  EXPECT_TRUE(warm_until_steady(seq({100, 102}), 2, 0.02).steady);
  EXPECT_TRUE(warm_until_steady(seq({102, 100}), 2, 0.02).steady);
  w = warm_until_steady(seq({100, 103}), 2, 0.02);
  EXPECT_FALSE(w.steady);
  EXPECT_EQ(w.medians_ps.size(), 2u);
  EXPECT_EQ(w.error, "") << "the bound reached is not an error: the sitting goes on";
  // One round never agrees with itself.
  EXPECT_FALSE(warm_until_steady(seq({100, 100}), 1, 0.02).steady);
  // Never settling: the bound, and no more rounds than it.
  w = warm_until_steady(seq({100, 150, 100, 150, 100, 150, 100, 150}), 6, 0.02);
  EXPECT_FALSE(w.steady);
  EXPECT_EQ(w.medians_ps.size(), 6u);
  // A round without a median stops the warm-up by name.
  w = warm_until_steady(seq({300, 200, std::nullopt, 100}), 16, 0.02);
  EXPECT_FALSE(w.steady);
  EXPECT_EQ(w.medians_ps.size(), 2u);
  EXPECT_NE(w.error.find("round 3"), std::string::npos) << w.error;
  EXPECT_NE(w.error.find("the run failed"), std::string::npos) << w.error;
}

// The warm-up's run is Tape's epicycles 200 at its largest k and K = 8, and runs on a device; and each evaluator's
// evaluate fit holds one-chunk (K = 1) points of two rows (k = 2) at deep surfaces, beside sqrt edge's at the same k:
// the same fixed and unit columns, the depth column apart (the sitting saw a tiny chunk's cost follow its depth).
TEST(ExprCalibrate, TheDesignWarmsOnItsHeaviestRunAndSeparatesDepthFromFixed) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const CalDesign d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(d.error, "");
  const CalRun* h = heaviest_run(d);
  ASSERT_NE(h, nullptr);
  EXPECT_EQ(d.sets[h->set].ev, Evaluator::Tape);
  EXPECT_EQ(h->surface, "epicycles 200 (a loop)");
  EXPECT_EQ(h->K, 8u);
  for (const CalRun& r : d.runs)
    if (r.rows && d.sets[r.set].ev == Evaluator::Tape && r.surface == h->surface) EXPECT_LE(r.k, h->k) << r.name;
  const WarmUp w = warm_device(*dev, d, [&](const CalRun& r) { return execute_run(*dev, d, r); });
  EXPECT_EQ(w.error, "");
  EXPECT_GE(w.medians_ps.size(), 1u);

  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
    SCOPED_TRACE(evaluator_name(ev));
    std::map<std::string, std::uint64_t> depth;  // surface -> its k = 2, K = 1 evaluate point's operations
    for (const CalRun& r : d.runs)
      if (r.rows && d.sets[r.set].ev == ev && r.k == 2 && r.K == 1) depth[r.surface] = r.ops;
    ASSERT_TRUE(depth.count("sqrt edge"));
    std::string deep;
    for (const char* n : {"S5 E09", "S5 E15", "epicycles 200 (a loop)"})
      if (depth.count(n) && depth[n] >= 10 * depth["sqrt edge"]) deep += std::string(deep.empty() ? "" : ", ") + n;
    std::printf("calibrate-expr depth shapes evaluator=%s k=2 K=1: sqrt edge (%llu operations) beside %s\n",
                evaluator_name(ev), (unsigned long long)depth["sqrt edge"], deep.c_str());
    EXPECT_NE(deep, "") << "no deep surface at k = 2, K = 1 separates depth from fixed";
  }
}

// fixed_determination: a fit whose only determining point is mostly scan and units (the fixed term 31.6% of its
// estimate) is not accepted from the sitting; with a point 99.9% fixed tight beside it, it is, and that point's line
// carries its non-fixed part in ns.
TEST(ExprCalibrate, AFixedTermNoPointHoldsAt80PercentIsNotAccepted) {
  check::CostCalibration c;
  c.provenance = graph::Cost::Provenance::Calibrated;
  c.bracket_ns = 0;
  for (const auto& [name, ps] : std::vector<std::pair<std::string, double>>{{"fixed", 5e6}, {"unit", 1000}, {kSeamScan, 20}}) {
    check::TermFit t;
    t.name = name, t.fitted_ps = ps, t.fitted = t.calibrated = true;
    c.fit.push_back(t);
  }
  const auto point = [](const std::string& grid, std::uint64_t units, std::uint64_t scan, std::uint64_t median_ps) {
    check::SweepPoint q;
    q.shape = "tape.steps.sqrt edge." + grid + ".flags";
    q.chunks = 1;
    q.columns = {{"fixed", 2}, {"unit", units}, {kSeamScan, scan}};
    q.median_ps = median_ps, q.empty_median_ps = 0;
    return q;
  };
  // 2 x 8,192 met exactly (31.685 us, 10 us of it fixed); 64 x 2's estimate (10.009 us) far over its target (5 us).
  std::vector<check::SweepPoint> pts = {point("2x8192", 385, 1'065'024, 2 * 5'000'000ull + 385 * 1000ull + 1'065'024ull * 20),
                                        point("64x2", 4, 256, 5'000'000)};
  FixedDetermination d = fixed_determination("tape.flags", pts, c);
  for (const auto& l : d.lines) std::printf("%s\n", l.c_str());
  EXPECT_EQ(d.determining, 1u);
  EXPECT_EQ(d.accepting, 0u);
  EXPECT_NEAR(d.best_share, 10.0 / 31.685, 1e-3);
  EXPECT_FALSE(d.accepted);
  EXPECT_NE(d.lines.front().find("grid=2x8192"), std::string::npos) << d.lines.front();
  EXPECT_EQ(d.lines.front().find("accepting"), std::string::npos) << d.lines.front();
  // 64 x 2 met too: 99.9% fixed, accepted, its non-fixed part (9 ns) printed.
  pts[1].median_ps = 2 * 5'000'000ull + 4 * 1000ull + 256ull * 20;
  d = fixed_determination("tape.flags", pts, c);
  for (const auto& l : d.lines) std::printf("%s\n", l.c_str());
  EXPECT_EQ(d.determining, 2u);
  EXPECT_EQ(d.accepting, 1u);
  EXPECT_TRUE(d.accepted);
  bool named = false;
  for (const auto& l : d.lines) named = named || (l.find("grid=64x2") != std::string::npos && l.find("accepting (non-fixed part 9 ns)") != std::string::npos);
  EXPECT_TRUE(named);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
