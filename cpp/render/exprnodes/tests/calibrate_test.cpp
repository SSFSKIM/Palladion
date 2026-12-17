// The stamp-free calibration's synthetic recovery test (the coordinator's rule for every calibration sweep: a plan
// meets a device only after it recovers a known row). Every run of the design (calibrate_sweep.h, its 440 points)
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

#include <algorithm>
#include <cmath>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <span>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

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

/// The flags pass's seam-scan price the perturbed and noisy truths run at, each its own arm. Primary: the device's
/// measured price, about 20 ps a word (sitting 125436's record on apple_tile). Stress: 100 ps, the re-sit design's own
/// price (calibrate_sweep.h, kDesignAppleScanPs), five times the device's. The noise-free truth keeps its own scan
/// price (2000 ps, a whole nanosecond's multiple), since it tests the LP's exactness: at a price under a nanosecond a
/// chunk's target falls off the whole ns and the recovery is exact only to the rounding.
struct ScanArm {
  const char* name;
  double ps;
};
constexpr ScanArm kScanArms[] = {{"device price", 20}, {"stress", 100}};

/// A draw in [-1, 1], fixed per run and pass over the sweep (FNV-1a).
double draw(const std::string& run, std::uint32_t pass) {
  std::uint64_t h = 1469598103934665603ull;
  for (char c : run + "#" + std::to_string(pass)) h = (h ^ std::uint8_t(c)) * 1099511628211ull;
  return double(h % 2'000'001) / 1e6 - 1.0;
}

/// The LP's tolerance on an exact recovery (relative).
constexpr double kExact = 1e-6;

/// The stated factor per pass and term: recovered / truth must lie in [1, factor]. The headroom is 1.10 on every term;
/// 1.15 leaves the LP's rounding. Fused, every pass's K = 1 run is one dispatch, so N3's single check proves every
/// fixed term by its first form (a one-dispatch run is its own single row) and raises none: the whole-chunk bound's
/// two-fold over-charge on fix-up's and flags' fixed term is gone with the separate form.
double factor(Pass, const std::string&) { return 1.15; }

/// The stated factor under noise (each run's work off by up to 2% either way per pass): the minimum-sum envelope covers
/// a noisy run's excess through whichever terms are cheapest over the sweep, so terms rise past the headroom. Seen at
/// 9a301eb12 plus the tiny-shape B: evaluate's unit up to 2.10 (Tape: a small term beside depth, 24 ns a group,
/// carrying S200's ms-long runs' excess), every other term up to 1.22. Stated: 2.5 on evaluate's unit, 1.3 on the
/// rest. This is the over-charge side only: every term's floor stays 1.0 (recovered at or above its truth).
double noisy_factor(Pass p, const std::string& term) { return p == Pass::Evaluate && term == "unit" ? 2.5 : 1.3; }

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
          EXPECT_EQ(n, 1u) << r.name << " " << pass_name(p);  // fused: one dispatch a chunk on every pass
        if (r.K != 1) continue;
        k1[{shape_of(r), p}] = t.columns;
      }
    }
    once.emplace(r.name, std::move(x));
  }
  for (const ScanArm& arm : kScanArms)
  for (Truth truth : kTruths) {
    if (truth.noise_free && &arm != &kScanArms[0]) continue;  // the exactness case runs once, at its own price
    if (!truth.noise_free) truth.pass[int(Pass::Flags)][kSeamScan] = arm.ps;
    const std::string label = truth.noise_free ? std::string(truth.name)
                                               : std::string(truth.name) + ", scan " + arm.name;
    SCOPED_TRACE(label);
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
    EXPECT_EQ(points.size(), 632u);  // 616, and Kernel's epicycles 200 at kWideRowsK (2 k x 4 K x 2 passes)
    for (CalPoint& p : points) {
      EXPECT_EQ(p.point.refusal, "");
      EXPECT_FALSE(p.point.eligible) << "a trace device's point is never eligible";
      p.point.eligible = true;  // the synthetic times stand in for a hardware device's
      p.point.executor = "hardware", p.point.validated = false, p.point.timestamps = true;
    }
    const std::string run_id = "synthetic-" + label;
    const std::vector<CalFit> fits = fit_design(points, gpu::DeviceClass::AppleTile, run_id);
    // tape.evaluate's identification (E, the error propagated into the fixed term, beside today's 80% case), with the
    // plane and without it (the plane's points left out, as pld-exprnodes-refit --without "plane u,v,u" refits): the
    // noisy truth is identified by E both ways; the noise-free truth's E is over the bound both ways, so it is refused
    // (its exact recovery is asserted apart); the perturbed one passes today's 80% case.
    {
      std::vector<CalPoint> without;
      for (const CalPoint& p : points)
        if (p.point.shape.find(".rows.plane u,v,u.") == std::string::npos) without.push_back(p);
      ASSERT_LT(without.size(), points.size());
      const std::vector<CalFit> fits_without = fit_design(without, gpu::DeviceClass::AppleTile, run_id + "-without-plane");
      const auto tape_evaluate = [](const std::vector<CalFit>& fs) -> const FixedDetermination* {
        for (const CalFit& f : fs)
          if (f.ev == Evaluator::Tape && f.pass == Pass::Evaluate) return &f.fixed;
        return nullptr;
      };
      const FixedDetermination* with = tape_evaluate(fits);
      const FixedDetermination* wo = tape_evaluate(fits_without);
      ASSERT_TRUE(with && wo);
      for (const auto& [arm, f] : {std::pair{"with", with}, std::pair{"without", wo}})
        std::printf("calibrate-expr witness %s tape.evaluate %s the plane: E=%.4f at=\"%s\" best_share=%.1f%% form=%s "
                    "today=%d by_E=%d amendment(%.2f)=%d amendment(0)=%d\n", label.c_str(), arm, f->error_bound,
                    f->e_shape.c_str(), 100 * f->best_share, f->form.c_str(), f->today, f->by_error, kSmallPart,
                    f->amendment, f->amendment_strict);
      const std::string name = truth.name;
      if (truth.noise_free) {
        EXPECT_FALSE(with->accepted);
        EXPECT_GT(with->error_bound, kFixedError);
        EXPECT_FALSE(wo->accepted);
        EXPECT_GT(wo->error_bound, kFixedError);
      } else if (name == "noisy") {
        EXPECT_EQ(with->form, "E");
        EXPECT_TRUE(with->accepted);
        EXPECT_EQ(wo->form, "E");
        EXPECT_TRUE(wo->accepted) << wo->refusal;
      } else if (name == "perturbed table-like") {
        EXPECT_EQ(with->form, "80%");
        EXPECT_TRUE(with->accepted);
      }
    }
    // The refit's path: the six artifacts written as the sitting writes them, read back and refitted through the same
    // specs, give the same rows.
    {
      const std::filesystem::path dir = std::filesystem::path(::testing::TempDir()) / ("exprnodes-artifacts-" + label);
      std::filesystem::remove_all(dir);
      std::filesystem::create_directories(dir);
      CalArtifacts artifacts;
      std::string e;
      ASSERT_TRUE(artifacts.open(dir.string(), run_id, gpu::DeviceClass::AppleTile, &e)) << e;
      for (const CalPoint& p : points) ASSERT_TRUE(artifacts.add(p, &e)) << e;
      ASSERT_TRUE(artifacts.close(&e)) << e;
      // Sealed, version 3: every artifact's verdict pending, so no row of it is Calibrated.
      const std::vector<std::string> paths = calibration_artifact_paths(dir.string());
      for (const std::string& path : paths)
        EXPECT_EQ(check::calibration_status(path).state, check::CalibrationState::Pending) << path;
      EXPECT_EQ(sitting_status(paths).exit(), 4);
      // The sitting's verdicts: covers=overcharge at each fit's tight points, the chain owed, every fit judged on its
      // merits. A fit passes, reading ChainOwed (6), exactly where it is Calibrated, its fixed term is accepted by the
      // share rule and its lowered plan charges each tight point as the fit does; else it reads refused (3) with the
      // reason. Without noise each fit is Calibrated and charged exactly, so its verdict follows its share rule alone:
      // the noise-free truth's evaluate fixed term (4 us beside 0.8 us an operation of depth) holds no point at 80%,
      // so its evaluate fits read refused by name and its fix-up and flags fits ChainOwed.
      const SittingVerdicts verdicts = record_verdicts(artifacts, dir.string(), gpu::DeviceClass::AppleTile, true);
      for (const std::string& l : verdicts.lines) std::printf("%s\n", l.c_str());
      ASSERT_EQ(verdicts.error, "");
      // The guard's clearance (N3's clear_calibration_guard; the wrapper's guard_clear after a quiet after-read).
      // Before it no verdict reads as recorded: every one reads pending (4). The refusal-only clearance (a failed
      // battery's) takes a refused verdict, which then reads 3, and refuses a passing one; the full clearance (a passing
      // battery's) takes the passing ones, which then read 6. A second clearance is refused by name.
      std::map<std::string, check::CalibrationState> uncleared;
      std::set<std::string> refusal_cleared;
      for (const std::string& path : paths) {
        const check::CalibrationStatus st = check::calibration_status(path);
        uncleared[path] = st.state;
        EXPECT_EQ(st.state, check::CalibrationState::Pending) << "uncleared: " << path << " " << st.line();
        std::string ce;
        if (check::clear_calibration_guard(path, false, &ce, /*refusal_only=*/true)) {
          refusal_cleared.insert(path);
          EXPECT_EQ(check::calibration_status(path).state, check::CalibrationState::Refused) << path;
        } else {
          ASSERT_TRUE(check::clear_calibration_guard(path, false, &ce)) << path << ": " << ce;
        }
        EXPECT_FALSE(check::clear_calibration_guard(path, false, &ce)) << path << ": cleared twice";
      }
      std::map<std::string, check::CalibrationState> states;
      std::vector<std::string> owed;
      for (const std::string& path : paths) {
        const check::CalibrationStatus st = check::calibration_status(path);
        states[path] = st.state;
        if (st.state == check::CalibrationState::ChainOwed) {
          owed.push_back(path);
          EXPECT_FALSE(refusal_cleared.count(path)) << "the refusal-only clearance took a passing verdict: " << path;
        }
        EXPECT_TRUE(st.state == check::CalibrationState::ChainOwed ||
                    (st.state == check::CalibrationState::Refused && !st.reason.empty()))
            << path << " " << st.line();
      }
      if (truth.noise_free)
        for (const CalFit& f : fits) {
          const std::string path = (dir / calibration_artifact_file(calibration_fit_name(f.ev, f.pass))).string();
          const check::CalibrationStatus st = check::calibration_status(path);
          EXPECT_EQ(st.state, f.fixed.accepted ? check::CalibrationState::ChainOwed : check::CalibrationState::Refused)
              << path << " " << st.line();
          if (!f.fixed.accepted) EXPECT_NE(st.reason.find("fixed term is not identified"), std::string::npos);
          if (f.pass != Pass::Evaluate) EXPECT_EQ(st.state, check::CalibrationState::ChainOwed) << path;
        }
      // The sitting is its least artifact: 6, "fitted, chain verdict owed", only over the whole sitting. Its ChainOwed
      // artifacts alone, where fewer than six (four of six where both evaluate fits are refused), read incomplete
      // (7) with the missing fits named, never 6; one fit given twice beside the six is incomplete too.
      EXPECT_EQ(sitting_status(paths).exit(), owed.size() == paths.size() ? 6 : 3);
      ASSERT_FALSE(owed.empty());
      const SittingStatus status = sitting_status(owed);
      if (owed.size() == paths.size()) {
        EXPECT_EQ(status.exit(), 6);
        EXPECT_NE(status.lines.back().find("fitted, chain verdict owed"), std::string::npos) << status.lines.back();
        std::vector<std::string> twice = paths;
        twice.push_back(paths.front());
        const SittingStatus t = sitting_status(twice);
        EXPECT_EQ(t.exit(), kIncompleteSittingExit) << t.lines.back();
        EXPECT_NE(t.incomplete.find("twice"), std::string::npos) << t.incomplete;
      } else {
        EXPECT_EQ(status.state, check::CalibrationState::ChainOwed);
        EXPECT_EQ(status.exit(), kIncompleteSittingExit) << status.lines.back();
        EXPECT_NE(status.lines.back().find("incomplete sitting"), std::string::npos) << status.lines.back();
        EXPECT_NE(status.incomplete.find("missing"), std::string::npos) << status.incomplete;
        for (const std::string& path : paths)  // every fit left out is named missing
          if (std::find(owed.begin(), owed.end(), path) == owed.end()) {
            const std::string file = std::filesystem::path(path).filename().string();  // calibrate-expr-<fit>.txt
            const std::string fit = file.substr(15, file.size() - 19);
            EXPECT_NE(status.incomplete.find(fit), std::string::npos) << fit << ": " << status.incomplete;
          }
      }
      // The over-charge decides the verdict: the same sitting, one fit's tight charge made to differ from its lowered
      // plan's by a femtosecond and another's charges dropped, reads refused (3) at those two and as before elsewhere.
      if (truth.noise_free) {
        const std::filesystem::path bent = dir.string() + "-bent";
        std::filesystem::remove_all(bent);
        std::filesystem::create_directories(bent);
        CalArtifacts again;
        ASSERT_TRUE(again.open(bent.string(), run_id, gpu::DeviceClass::AppleTile, &e)) << e;
        for (const CalPoint& p : points) ASSERT_TRUE(again.add(p, &e)) << e;
        ASSERT_TRUE(again.close(&e)) << e;
        const SittingVerdicts v = record_verdicts(
            again, bent.string(), gpu::DeviceClass::AppleTile, true, std::nullopt,
            [](const std::string& fit, check::CostCalibration& c) {
              if (fit == "tape.fixup" && !c.charges.empty()) c.charges.front().envelope_fs += 1;
              if (fit == "kernel.flags") c.charges.clear(), c.tight.clear();
            });
        for (const std::string& l : v.lines) std::printf("%s\n", l.c_str());
        ASSERT_EQ(v.error, "");
        const std::vector<std::string> bent_paths = calibration_artifact_paths(bent.string());
        for (const std::string& path : bent_paths)
          if (!check::clear_calibration_guard(path, false, &e, /*refusal_only=*/true))
            ASSERT_TRUE(check::clear_calibration_guard(path, false, &e)) << e;
        for (std::size_t i = 0; i < bent_paths.size(); ++i) {
          const std::string& path = bent_paths[i];
          const check::CalibrationStatus st = check::calibration_status(path);
          const bool bent_fit = path.find("tape.fixup") != std::string::npos || path.find("kernel.flags") != std::string::npos;
          EXPECT_EQ(st.state, bent_fit ? check::CalibrationState::Refused : states[paths[i]]) << st.line();
          if (path.find("tape.fixup") != std::string::npos)
            EXPECT_NE(st.reason.find("not the fit"), std::string::npos) << st.reason;
          if (path.find("kernel.flags") != std::string::npos)
            EXPECT_NE(st.reason.find("no tight point to charge"), std::string::npos) << st.reason;
        }
        EXPECT_EQ(sitting_status(bent_paths).exit(), 3);
        std::filesystem::remove_all(bent);
      }
      for (const CalFit& f : fits) {
        const std::string name = calibration_fit_name(f.ev, f.pass);
        const auto art = check::read_calibration_artifact((dir / calibration_artifact_file(name)).string(), &e);
        ASSERT_TRUE(art) << name << ": " << e;
        const check::CostCalibration again =
            check::refit_calibration(*art, name, calibration_spec(f.ev, f.pass, art->run_id, art->device_class).spec);
        ASSERT_EQ(again.fit.size(), f.c.fit.size()) << name;
        for (std::size_t i = 0; i < again.fit.size(); ++i)
          EXPECT_EQ(again.fit[i].envelope_fs, f.c.fit[i].envelope_fs) << name << " " << again.fit[i].name;
        // The numbers are the sitting's; the claim is withheld until the chain verdict (or refused with the sweep's).
        EXPECT_EQ(again.provenance, graph::Cost::Provenance::Provisional) << name;
        if (states[(dir / calibration_artifact_file(name)).string()] == check::CalibrationState::ChainOwed)
          EXPECT_NE(again.refusal.find("chain verdict owed"), std::string::npos) << again.refusal;
        EXPECT_EQ(again.bracket_ns, f.c.bracket_ns) << name;
        // A spec rebuilt otherwise is refused by name.
        check::CalibrationSpec other = calibration_spec(f.ev, f.pass, art->run_id, art->device_class).spec;
        other.dispatches += 1;
        EXPECT_EQ(check::refit_calibration(*art, name, other).refusal.rfind("refit refused: ", 0), 0u) << name;
      }
      // PLD_EXPRNODES_KEEP_ARTIFACTS: a copy of the six (eligible, synthetic) for pld-exprnodes-refit's own read.
      if (const char* keep = std::getenv("PLD_EXPRNODES_KEEP_ARTIFACTS"); keep && *keep) {
        const std::filesystem::path to = std::filesystem::path(keep) / label;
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
      // fix-up and flags (the noise-free truth's evaluate fixed term holds no point at 80%: its verdict says so); under
      // noise which points the LP's row meets moves, and the verdict is printed, not asserted.
      EXPECT_GT(f.fixed.determining, 0u);
      if (!truth.noise && f.pass != Pass::Evaluate) EXPECT_TRUE(f.fixed.accepted) << "best share " << f.fixed.best_share;
      // Fused, every pass's K = 1 runs record one dispatch: N3's single check's first form.
      const check::SingleForm form = check::SingleForm::OneDispatchRun;
      for (std::uint32_t sweep : {0u, 1u}) {
        ASSERT_TRUE(f.c.single_forms.count(sweep));
        EXPECT_EQ(f.c.single_forms.at(sweep), form) << "sweep pass " << sweep;
      }
      // Recovery, per term. The large grids (128 x 128, 256 x 256: many units, little scan) keep flags' envelope off a
      // unit-only cover, which priced the scan at 0. Noise-free: the optimum (before the headroom) is the truth
      // exactly. Perturbed: the envelope (with the headroom) at or above its truth and within its stated factor.
      for (const check::TermFit& t : f.c.fit) {
        const double stated = truth.noise ? noisy_factor(f.pass, t.name) : factor(f.pass, t.name);
        const double want = truth.at(f.ev, f.pass, t.name), fitted = t.fitted_ps / want,
                     ratio = double(t.envelope_fs) / 1000 / want;
        std::printf("calibrate-expr recovery case=\"%s\" evaluator=%s pass=%s term=%s truth_ps=%.0f fitted_ps=%.3f "
                    "fitted_ratio=%.7f raised_from_ratio=%s recovered_fs=%llu ratio=%.4f factor=%.2f\n",
                    label.c_str(), evaluator_name(f.ev), pass_name(f.pass), t.name.c_str(), want, t.fitted_ps, fitted,
                    t.raised_from_ps ? std::to_string(*t.raised_from_ps / want).c_str() : "na",
                    (unsigned long long)t.envelope_fs, ratio, stated);
        if (truth.noise_free) {
          EXPECT_NEAR(fitted, 1.0, kExact) << t.name << ": not recovered exactly from noise-free targets";
          EXPECT_FALSE(t.raised_from_ps) << t.name << ": raised by the single check";
        }
        EXPECT_GE(ratio, 1.0) << t.name << ": recovered under its truth";
        EXPECT_LE(ratio, stated) << t.name << ": recovered past its stated factor";
      }
    }
  }
}

// The rows' states (artifact version 3, N3's calibration_status), as pld-exprnodes-refit reads them (sitting_status): a
// sealed sweep whose verdict is pending (4), a refused sweep verdict (3), a sitting refused after its preflight (3) and
// a version-2 record (5, legacy) each read as not Calibrated, and the sitting's exit is that state's code. ChainOwed (6,
// "fitted, chain verdict owed") is what a passing over-charge verdict reads as (ThePlanRecoversKnownRowsWithin...).
TEST(ExprCalibrate, APendingRefusedOrLegacySittingIsNotCalibrated) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::path(::testing::TempDir()) / "exprnodes-states";
  fs::remove_all(dir);
  fs::create_directories(dir);
  const check::NamedSpec spec = calibration_spec(Evaluator::Tape, Pass::Fixup, "states", gpu::DeviceClass::AppleTile);
  const auto path_of = [&](const std::string& c) { return (dir / (c + "-" + calibration_artifact_file(spec.name))).string(); };
  std::string e;
  {
    check::CalibrationArtifactWriter w;
    ASSERT_TRUE(w.open(path_of("pending"), std::span<const check::NamedSpec>(&spec, 1), &e)) << e;
    ASSERT_TRUE(w.close(&e)) << e;
  }
  {
    check::CalibrationArtifactWriter w;
    ASSERT_TRUE(w.open(path_of("refused"), std::span<const check::NamedSpec>(&spec, 1), &e)) << e;
    ASSERT_TRUE(w.close(&e)) << e;
    ASSERT_TRUE(w.verdict(spec.name, graph::Cost{}, "over-charge: a tight point above its bound", std::nullopt, &e)) << e;
  }
  // A recorded refusal reads pending until a quiet after-read's clearance: the refusal-only one (a failed battery's)
  // takes it, and it reads refused.
  EXPECT_EQ(check::calibration_status(path_of("refused")).state, check::CalibrationState::Pending);
  ASSERT_TRUE(check::clear_calibration_guard(path_of("refused"), false, &e, /*refusal_only=*/true)) << e;
  {  // the refusal receipt (guard-refusal), never a guard-clear
    std::ifstream in(path_of("refused"));
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_NE(text.find("\nguard-refusal scope=sweep "), std::string::npos) << text;
    EXPECT_EQ(text.find("\nguard-clear "), std::string::npos) << text;
  }
  {
    check::CalibrationArtifactWriter w;
    ASSERT_TRUE(w.open(path_of("preflight"), std::span<const check::NamedSpec>(&spec, 1), &e)) << e;
    ASSERT_TRUE(w.close(&e, check::ArtifactRefusal{"after", "preflight", "work-spread"})) << e;
  }
  {
    std::ifstream in(path_of("pending"));
    std::string text, line;
    for (bool first = true; std::getline(in, line); first = false) {
      if (first) line = "palladion-calibration-artifact 2";
      if (line.rfind("pending ", 0) == 0) continue;
      if (line.rfind("run ", 0) == 0) line = line.substr(0, line.find(" publish="));  // version 3 binds the fit there
      text += line + "\n";
    }
    std::ofstream(path_of("legacy")) << text;
  }
  const std::pair<const char*, check::CalibrationState> cases[] = {{"pending", check::CalibrationState::Pending},
                                                                   {"refused", check::CalibrationState::Refused},
                                                                   {"preflight", check::CalibrationState::Refused},
                                                                   {"legacy", check::CalibrationState::Legacy}};
  for (const auto& [c, want] : cases) {
    SCOPED_TRACE(c);
    const check::CalibrationStatus st = check::calibration_status(path_of(c));
    EXPECT_EQ(st.state, want) << st.line();
    const SittingStatus sitting = sitting_status({path_of(c)});
    EXPECT_EQ(sitting.state, want);
    EXPECT_EQ(sitting.exit(), int(want));
    EXPECT_NE(sitting.exit(), 0) << "not Calibrated";
    EXPECT_NE(sitting.lines.back().find("no row of it is Calibrated"), std::string::npos) << sitting.lines.back();
  }
  EXPECT_STREQ(calibration_state_phrase(check::CalibrationState::ChainOwed), "fitted, chain verdict owed");
  EXPECT_EQ(int(check::CalibrationState::ChainOwed), 6);
  // The sitting is its least artifact: a pending one beside a refused one leaves it refused, beside a legacy one pending.
  EXPECT_EQ(sitting_status({path_of("pending"), path_of("refused")}).state, check::CalibrationState::Refused);
  EXPECT_EQ(sitting_status({path_of("legacy"), path_of("pending")}).state, check::CalibrationState::Pending);
  fs::remove_all(dir);
}

// The sitting's largest measured single dispatch: only K = 1 points whose chunk recorded one dispatch count; the one
// of the largest median is printed with its largest sample. A K = 2 run (two dispatches) and a K = 1 chunk of two
// dispatches (the separate form's rectangles) are passed over however long they are.
TEST(ExprCalibrate, TheLargestSingleDispatchIsAOneDispatchRunsLargestMedian) {
  const auto point = [](std::string shape, std::uint32_t K, std::vector<std::uint32_t> dispatches, std::uint64_t median_ns,
                        std::vector<std::uint64_t> samples) {
    check::SweepPoint p;
    p.shape = std::move(shape), p.chunks = K, p.chunk_dispatches = std::move(dispatches), p.pass = 1;
    p.median_ps = median_ns * 1000, p.samples_ns = std::move(samples);
    return p;
  };
  const std::vector<check::SweepPoint> points = {
      point("a", 1, {1}, 300, {290, 300, 310}), point("b", 1, {1}, 900, {880, 900, 1200}),
      point("c", 2, {1, 1}, 5000, {5000}), point("d", 1, {2}, 7000, {7000})};
  const auto l = largest_single_dispatch(points);
  ASSERT_TRUE(l);
  EXPECT_EQ(l->shape, "b");
  EXPECT_EQ(l->median_ps, 900'000u);
  EXPECT_EQ(l->max_ns, 1200u);
  EXPECT_EQ(l->singles, 2u);
  EXPECT_EQ(largest_single_line(l),
            "calibrate-expr largest-single-dispatch point=\"b\" K=1 pass=1 median_ns=900.0 max_ns=1200 singles=2 "
            "(reported, never refused)");
  EXPECT_FALSE(largest_single_dispatch(std::vector<check::SweepPoint>{points[2], points[3]}));
}

// N3's keep-awake form (keep_awake.h) on a trace apple_tile device, as the sitting runs it: at the occupancy pair's runs
// and the preflight's, in both forms, each unit is one measured submission of kAwakeCommits (11) commits, under the
// cap, with its hand-over pair answered and its empty pair after it; the plain form makes 9 with no hand-over. The
// preflight gives a verdict line after its kPreflightExecutions sample lines.
TEST(ExprCalibrate, TheKeepAwakeFormMakesElevenCommitsInBothForms) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  CalDesign d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(d.error, "");
  ASSERT_EQ(add_separate_form(*dev, d), "");
  const check::KeepAwake awake(*dev);
  static_assert(kAwakeCommits <= check::kCalibrationMaxCommits);
  std::vector<std::string> runs(std::begin(kOccupancyRuns), std::end(kOccupancyRuns));
  runs.push_back(kPreflightRun);
  for (const std::string& name : runs) {
    const CalRun* r = nullptr;
    for (const CalRun& x : d.runs)
      if (x.name == name) r = &x;
    ASSERT_TRUE(r) << name;
    for (Form f : {Form::Fused, Form::Separate}) {
      SCOPED_TRACE(name + (f == Form::Fused ? " fused" : " separate"));
      const check::RunExecution x = execute_run(*dev, d, *r, f, &awake);
      ASSERT_EQ(x.error, "");
      ASSERT_EQ(x.units.size(), 1u);
      const check::RunTimes& t = x.units.front();
      EXPECT_EQ(t.commits, std::vector<std::uint32_t>{kAwakeCommits});
      EXPECT_TRUE(t.handover_ns) << "the hand-over pair answered";
      ASSERT_FALSE(t.runs.empty());
      EXPECT_TRUE(t.runs.front().empty) << "the empty pair opens the runs, after the hand-over";
      const check::RunExecution plain = execute_run(*dev, d, *r, f);
      ASSERT_EQ(plain.error, "");
      ASSERT_EQ(plain.units.size(), 1u);
      EXPECT_EQ(plain.units.front().commits, std::vector<std::uint32_t>{kAwakeCommits - 2});
      EXPECT_FALSE(plain.units.front().handover_ns);
    }
  }
  const AwakePreflight pre =
      awake_preflight(d, [&](const CalRun& r) { return execute_run(*dev, d, r, Form::Fused, &awake, false); });
  ASSERT_EQ(pre.error, "");
  ASSERT_EQ(pre.lines.size(), check::kPreflightExecutions + 1);
  EXPECT_NE(pre.lines.back().find("calibrate-expr preflight verdict="), std::string::npos) << pre.lines.back();
  EXPECT_FALSE(pre.verdict.verdict.empty());
  std::printf("%s\n", pre.lines.back().c_str());
  // A trace device has no completed Metal submission to count: the tally says so, and the planned count is the check.
  EXPECT_NE(metal_commit_line().find("none read"), std::string::npos) << metal_commit_line();
}

// The occupancy pair (calibrate_sweep.h) on a trace device: both runs are in the design; per run, executions alternate
// fused and separate, 1 + 15 of each; every arm (run, form, pass template) has its 15 judged brackets; and the separate
// form records each fix-up and flags chunk as its rectangles (more than one dispatch where a chunk holds main and seam
// units), the fused one dispatch a chunk.
// The both-forms sweep (measure_design_forms): within a pass each run's executions alternate fused and separate, fused
// first; each template gets a point per form; the separate point's shape names its form (separate_shape, undone by
// fused_shape) and its dispatches are the separate form's recorded ones (2 a fix-up or flags chunk, 1 an evaluate
// chunk), the fused point's 1. The separate six declare kSeparateDispatches and take only separate points.
TEST(ExprCalibrate, TheBothFormsSweepAlternatesTheFormsAndMarksTheSeparatePoints) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  CalDesign d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(d.error, "");
  ASSERT_EQ(add_separate_form(*dev, d), "");
  std::vector<CalRun> kept;
  for (const CalRun& r : d.runs)
    if (r.name == kPreflightRun || r.name == "tape.steps.sqrt edge.2x1024.K2" || r.name == "kernel.steps.sqrt edge.64x8.K1")
      kept.push_back(r);
  ASSERT_EQ(kept.size(), 3u);
  d.runs = kept;
  std::vector<std::pair<std::string, Form>> order;
  const std::vector<CalPoint> points = measure_design_forms(*dev, d, 1, [&](const CalRun& r, Form f) {
    order.emplace_back(r.name, f);
    return execute_run(*dev, d, r, f);
  }, true);
  const std::size_t each = check::kTimingWarmups + check::kTimingRepeats;
  ASSERT_EQ(order.size(), d.runs.size() * 2 * each);
  for (std::size_t i = 0; i < order.size(); ++i) {
    EXPECT_EQ(order[i].first, d.runs[i / (2 * each)].name) << i;
    EXPECT_EQ(order[i].second, i % 2 ? Form::Separate : Form::Fused) << i;
  }
  std::size_t templates = 0;
  for (const CalRun& r : d.runs) templates += r.points.size();
  ASSERT_EQ(points.size(), 2 * templates);
  std::size_t separate = 0;
  for (const CalPoint& p : points) {
    SCOPED_TRACE(p.point.shape);
    EXPECT_EQ(p.point.refusal, "");
    const bool sep = p.form == Form::Separate;
    separate += sep;
    EXPECT_EQ(p.point.shape.find("-separate.") != std::string::npos, sep);
    EXPECT_EQ(separate_shape(fused_shape(p.point.shape)), sep ? p.point.shape : separate_shape(p.point.shape));
    EXPECT_EQ(fused_shape(separate_shape(fused_shape(p.point.shape))), fused_shape(p.point.shape));
    ASSERT_FALSE(p.point.chunk_dispatches.empty());
    for (std::uint32_t n : p.point.chunk_dispatches) EXPECT_EQ(n, sep && p.pass != Pass::Evaluate ? 2u : 1u);
    EXPECT_FALSE(p.point.samples_ns.empty());
    EXPECT_FALSE(p.point.empty_samples_ns.empty());
  }
  EXPECT_EQ(separate, templates);
  EXPECT_EQ(separate_shape("tape.steps.sqrt edge.2x1024.fixup"), "tape.steps-separate.sqrt edge.2x1024.fixup");
  // The over-charge of a separate fit is lowered in the separate form, its point found by its fused run: a tight
  // separate fix-up point is rebuilt and charged (whatever the charge comes to), not refused as unknown.
  {
    std::vector<check::SweepPoint> mine;
    for (const CalPoint& p : points)
      if (p.form == Form::Separate && p.ev == Evaluator::Tape && p.pass == Pass::Fixup) mine.push_back(p.point);
    ASSERT_FALSE(mine.empty());
    check::CostCalibration c;
    c.envelope.fixed = graph::Cost::Fs::fs(10'000'000'000);
    c.envelope.unit = graph::Cost::Fs::fs(10'000'000);
    c.tight = {"the separate point"};
    check::TightCharge q;
    q.input = 0, q.target_ps = 1'000'000, q.fitted_ps = 1'000'000, q.envelope_fs = 1, q.headroom = 0.1;
    c.charges = {q};
    for (Form f : {Form::Separate, Form::Fused}) {
      const Overcharge oc = overcharge_at_tight_points(gpu::DeviceClass::AppleTile, Evaluator::Tape, Pass::Fixup, c, mine, f);
      for (const std::string& l : oc.lines) std::printf("%s\n", l.c_str());
      EXPECT_EQ(oc.judged, 1u) << oc.failure;
      EXPECT_EQ(oc.failure.find("the design holds no run"), std::string::npos) << oc.failure;
      EXPECT_NE(oc.failure.find("not the fit's"), std::string::npos) << oc.failure;
    }
  }
  // The separate six: D is the separate form's, and a fused point is refused there.
  namespace fs = std::filesystem;
  const fs::path dir = fs::path(::testing::TempDir()) / "exprnodes-separate";
  fs::remove_all(dir);
  fs::create_directories(dir);
  CalArtifacts a;
  std::string e;
  ASSERT_TRUE(a.open(dir.string(), "forms", gpu::DeviceClass::AppleTile, &e, Form::Separate)) << e;
  for (const CalPoint& p : points)
    if (p.form == Form::Separate) EXPECT_TRUE(a.add(p, &e)) << e;
    else EXPECT_FALSE(a.add(p, &e)) << p.point.shape;
  ASSERT_TRUE(a.close(&e)) << e;
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
      const auto art = check::read_calibration_artifact((dir / calibration_artifact_file(calibration_fit_name(ev, p))).string(), &e);
      ASSERT_TRUE(art) << e;
      EXPECT_EQ(art->specs.front().spec.dispatches, kSeparateDispatches[int(p)]);
      for (const check::SweepPoint& q : art->points) EXPECT_NE(q.shape.find("-separate."), std::string::npos) << q.shape;
    }
  fs::remove_all(dir);
}

// Form C (overcharge_at_tight_points): a tight point's frame is lowered through the production lowering with its chunks
// forced as the sweep forced them, and the emitted partition is read, not assumed. Forced as the sweep was, the
// emitted chunks are the measured ones and their price is the fit's charge. A lowering that emits another partition
// (here dispatch_ns halved: each step's chunk cut in two or more) refuses the point by name, though its price is equal
// (a row with no fixed term and no count prices the same units the same however they are cut). Beside it, production's
// own partition under the candidate is printed against the row's swept ranges and never judged.
TEST(ExprCalibrate, FormCRefusesAPartitionTheSweepDidNotMeasureAtAnEqualPrice) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  CalDesign d = calibration_design(*dev, {Evaluator::Tape});
  ASSERT_EQ(d.error, "");
  std::vector<CalRun> kept;
  for (const CalRun& r : d.runs)
    if (r.name == "tape.steps.sqrt edge.2x1024.K2") kept.push_back(r);
  ASSERT_EQ(kept.size(), 1u);
  d.runs = kept;
  const std::vector<CalPoint> points =
      measure_design_forms(*dev, d, 1, [&](const CalRun& r, Form f) { return execute_run(*dev, d, r, f); }, false);
  std::vector<check::SweepPoint> mine;
  for (const CalPoint& p : points)
    if (p.pass == Pass::Fixup) mine.push_back(p.point);
  ASSERT_EQ(mine.size(), 1u);
  const check::SweepPoint& pt = mine.front();
  ASSERT_EQ(pt.chunks, 2u);
  std::size_t unit_at = 0;
  while (unit_at < pt.columns.size() && pt.columns[unit_at].first != "unit") ++unit_at;
  ASSERT_LT(unit_at, pt.columns.size());
  std::uint64_t units = 0;
  for (const auto& chunk : pt.chunk_columns) units += chunk[unit_at];
  ASSERT_GE(units / pt.chunks, 2u) << "a chunk the halved bound can cut";
  constexpr std::uint64_t kUnitFs = 7'000'000;  // 7 ns a unit, nothing else
  check::CostCalibration c;
  c.envelope.unit = graph::Cost::Fs::fs(kUnitFs);
  c.swept = {{"fixed", true, 1, 1}, {"unit", false, 1, 2}};  // the unit range below every chunk: the diagnostic says so
  c.tight = {"the K2 point"};
  check::TightCharge q;
  q.input = 0, q.envelope_fs = kUnitFs * units, q.target_ps = q.envelope_fs / 1000, q.fitted_ps = double(q.target_ps);
  c.charges = {q};
  const Overcharge same = overcharge_at_tight_points(gpu::DeviceClass::AppleTile, Evaluator::Tape, Pass::Fixup, c, mine);
  for (const std::string& l : same.lines) std::printf("%s\n", l.c_str());
  EXPECT_EQ(same.judged, 1u);
  EXPECT_EQ(same.failure, "");
  ASSERT_GE(same.lines.size(), 3u);
  EXPECT_NE(same.lines[0].find(" partition=same "), std::string::npos) << same.lines[0];
  EXPECT_NE(same.lines[1].find("calibrate-expr production tape.fixup "), std::string::npos) << same.lines[1];
  EXPECT_NE(same.lines.back().find("production_outside_swept tape.fixup "), std::string::npos) << same.lines.back();
  EXPECT_NE(same.lines.back().find("unit=+"), std::string::npos) << same.lines.back();
  OverchargeForcing halved;
  halved.dispatch_ns = [](const CalRun& r) { return r.dispatch_ns / 2; };
  const Overcharge other =
      overcharge_at_tight_points(gpu::DeviceClass::AppleTile, Evaluator::Tape, Pass::Fixup, c, mine, Form::Fused, halved);
  for (const std::string& l : other.lines) std::printf("%s\n", l.c_str());
  EXPECT_EQ(other.judged, 1u);
  ASSERT_FALSE(other.lines.empty());
  const std::string plan = "plan_fs=" + std::to_string(kUnitFs * units) + " ";
  EXPECT_NE(other.lines[0].find(plan), std::string::npos) << "the price is equal: " << other.lines[0];
  EXPECT_NE(other.lines[0].find(" partition=MISMATCH "), std::string::npos) << other.lines[0];
  EXPECT_NE(other.failure.find("the lowering emits a partition the sweep did not measure"), std::string::npos)
      << other.failure;
  EXPECT_EQ(other.failure.find("not the fit's"), std::string::npos) << other.failure;
}

TEST(ExprCalibrate, TheOccupancyPairInterleavesTheFormsAtItsTwoRuns) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  CalDesign d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(d.error, "");
  ASSERT_EQ(add_separate_form(*dev, d), "");
  std::vector<std::pair<std::string, Form>> order;
  std::map<std::pair<std::string, Form>, std::uint32_t> most;  // the most dispatches a fix-up or flags chunk recorded
  const std::vector<OccupancyArm> arms = occupancy_pair(d, [&](const CalRun& r, Form f) {
    order.emplace_back(r.name, f);
    check::RunExecution x = execute_run(*dev, d, r, f);
    for (const check::RunTimes& u : x.units)
      for (const check::RunTime& t : u.runs)
        if (!t.empty && t.pass != std::uint32_t(Pass::Evaluate))
          for (std::uint32_t n : t.chunk_dispatches) most[{r.name, f}] = std::max(most[{r.name, f}], n);
    return x;
  });
  ASSERT_EQ(arms.size(), std::size(kOccupancyRuns) * 2 * 3);
  for (const OccupancyArm& a : arms) {
    EXPECT_EQ(a.refusal, "") << a.run;
    EXPECT_EQ(a.samples_ns.size(), kOccupancyJudged) << a.run;
    EXPECT_TRUE(a.median_ps) << a.run;
  }
  const std::size_t each = kOccupancyWarmups + kOccupancyJudged;
  ASSERT_EQ(order.size(), std::size(kOccupancyRuns) * 2 * each);
  for (std::size_t i = 0; i < order.size(); ++i) {
    EXPECT_EQ(order[i].first, kOccupancyRuns[i / (2 * each)]) << i;
    EXPECT_EQ(order[i].second, i % 2 ? Form::Separate : Form::Fused) << i;
  }
  for (const char* run : kOccupancyRuns) {
    EXPECT_EQ(most[std::make_pair(std::string(run), Form::Fused)], 1u) << run;
    EXPECT_GT(most[std::make_pair(std::string(run), Form::Separate)], 1u) << run << ": the separate form's rectangles";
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
    // The plane (design-only): the least depth an evaluate point has, 5 tape and 2 kernel operations a sample.
    ASSERT_TRUE(depth.count("plane u,v,u"));
    EXPECT_EQ(depth["plane u,v,u"], ev == Evaluator::Tape ? 5u : 2u);
    for (const auto& [n, ops] : depth) EXPECT_LE(depth["plane u,v,u"], ops) << n;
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
  EXPECT_EQ(d.form, "80%");
}

// E (fixed_determination): each other term's e = min(1, (1 - s)/s) from its best own share s at a determining point,
// E the least over tight points of sum c x e (c its part over the fixed part there); identified where E <= kFixedError
// or some point is 80% fixed. Four constructed fits, each point met exactly: every term pinned yet E over the bound
// (fixed a small part of its best point); a share of 60% beside an unpinned term (e = 1, c 0.667); a 70% share beside
// a term pinned at 98% (E 0.009, identified by E); and the amendment's column (accepted at small_part 0.10, refused at
// 0) where E refuses.
TEST(ExprCalibrate, TheFixedTermIsIdentifiedByThePropagatedError) {
  const auto calibration = [] {
    check::CostCalibration c;
    c.provenance = graph::Cost::Provenance::Calibrated;
    c.bracket_ns = 0;
    for (const auto& [name, ps] : std::vector<std::pair<std::string, double>>{{"fixed", 1e6}, {"unit", 1000}, {kDepth, 1000}}) {
      check::TermFit t;
      t.name = name, t.fitted_ps = ps, t.fitted = t.calibrated = true;
      c.fit.push_back(t);
    }
    return c;
  }();
  // A point of `units` and `depth` beside one fixed dispatch (1 us), its median its row.
  const auto point = [](const std::string& surface, std::uint64_t units, std::uint64_t depth) {
    check::SweepPoint q;
    q.shape = "tape.rows." + surface + ".64x2-rows.evaluate";
    q.chunks = 1;
    q.columns = {{"fixed", 1}, {"unit", units}, {kDepth, depth}};
    q.median_ps = 1'000'000 + 1000 * (units + depth), q.empty_median_ps = 0;
    return q;
  };
  const auto judge = [&](std::vector<check::SweepPoint> pts, double small_part = kSmallPart) {
    const FixedDetermination d = fixed_determination("tape.evaluate", pts, calibration, small_part);
    for (const auto& l : d.lines) std::printf("%s\n", l.c_str());
    return d;
  };
  // Every term pinned (unit 90% at b: e 0.111), yet a is 40% fixed beside 60% unit: E = 1.5 x 0.111 = 0.167. Refused.
  {
    const FixedDetermination d = judge({point("a", 1500, 0), point("b", 9000, 0)});
    EXPECT_EQ(d.determining, 2u);
    ASSERT_EQ(d.terms.size(), 2u);
    EXPECT_TRUE(d.terms[0].pinned) << d.terms[0].name;
    EXPECT_NEAR(d.terms[0].e, 1.0 / 9, 1e-9);
    EXPECT_NEAR(d.error_bound, 1.5 / 9, 1e-9);
    EXPECT_NE(d.e_shape.find(".a."), std::string::npos) << d.e_shape;
    EXPECT_FALSE(d.by_error);
    EXPECT_FALSE(d.accepted);
    EXPECT_NE(d.refusal.find("E 0.1667 is over 0.10"), std::string::npos) << d.refusal;
  }
  // 60% fixed beside 40% unit, unit dominating no point (e 1): E = 0.667. Refused; the amendment refuses it too.
  {
    const FixedDetermination d = judge({point("a", 667, 0)});
    EXPECT_GE(d.p_share, kFixedShareRestated);
    EXPECT_NEAR(d.error_bound, 0.667, 1e-9);
    EXPECT_FALSE(d.accepted);
    EXPECT_FALSE(d.amendment);
  }
  // 70% fixed beside 30% depth, depth 98% at b (e 0.0204): E = 0.4286 x 0.0204 = 0.0087. Identified by E.
  {
    const FixedDetermination d = judge({point("a", 0, 429), point("b", 0, 49000)});
    EXPECT_FALSE(d.today);
    EXPECT_TRUE(d.by_error);
    EXPECT_EQ(d.form, "E");
    EXPECT_TRUE(d.accepted);
    EXPECT_NEAR(d.error_bound, 0.429 * (1 - 0.98) / 0.98, 1e-9);
  }
  // The amendment's column: 70% fixed, unit 5% of it (c 0.071, e 1), depth 25% (c 0.357, 85% at b, e 0.176): E 0.134,
  // refused; the amendment accepts it at small_part 0.10 (the unit exempt) and refuses it at 0. Never a gate.
  {
    const std::vector<check::SweepPoint> small = {point("a", 71, 357), point("b", 0, 5700)};
    FixedDetermination d = judge(small, 0.10);
    EXPECT_GT(d.error_bound, kFixedError);
    EXPECT_TRUE(d.amendment);
    EXPECT_FALSE(d.amendment_strict);
    EXPECT_FALSE(d.accepted);
    EXPECT_EQ(d.form, "none");
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
