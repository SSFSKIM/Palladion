// GraphCost.CalibrateFilter's arm (test-only; cost_runs.cpp): the sweep that calibrates the test filter's Cost
// (g.run.filter, kinds.cpp) on the stamp-free form (palladion/graph/check/calibrate.h), the first user of
// measure_point and calibrate_cost. Run by the on-demand job graph-cost-calibrate-filter on the mini (run_calibrate_
// filter.sh), validated first and then unvalidated under tools/measure. graph-cost-preflight runs the same
// form without a sweep, cold arm or fit. The diagnostic reports even a failing verdict without failing its job.
//
// The sweep, two full passes within the one run, every point at Node granularity (the filter is one pass, so a
// node's bracket is its pass's), its K chunks cut by the instance's own time rule (chunk_runs.h: dispatch_ns set so
// the cut is exactly K full-width chunks), between g.source and g.encode, the filter alone bracketed beside the empty
// pair. On Apple a hand-over pair precedes both (6 stamps, 7 commits including g.encode, within
// kCalibrationMaxCommits), the unit submitted behind a single unbracketed filler dispatch (keep_awake.h).
//   tiny     at radius 0 to 4 (2, 10, 26, 50 and 82 taps a pixel: the kind's whole domain, kFilterMaxRadius), K equal
//            chunks of 80 x 2 (160 pixels), K = 1, 2, 4, 8, 12: calibrate.h's tiny growing shape, under about
//            200 us at its largest K. Its intercept reads B and its empty brackets are B's (i); it keeps the fixed
//            and depth terms priced, which large chunks alone let the volume terms cover. A chunk this small is
//            latency-bound, not volume-bound: one thread's serial loop of taps (8 x 8 groups, a runtime radius) sets
//            its time, so fewer pixels do not shorten it (80 x 2 at radius 4 took 14.5 us a chunk on the mini, 1920 x 2
//            about 16 us, 2560 x 8 31.7 us), and the cap is on K, not the pixels. Expected K = 12 medians, from the
//            mini's per-chunk slopes (run 20261215-135200-c12-n3-gate-cal-2520277-67680, pass 1, K <= 12): radius 1
//            about 52 us (3.9 us a chunk), radius 2 about 80 us (6.2), radius 4 about 175 us (14.4). At K = 36 they
//            were 151 to 214, 240 and 522 us. At radius 3 and 0, from the same slopes (about 2.5 us + 0.145 us a tap
//            a pixel, a chunk), about 120 us (9.7 us a chunk) and about 38 us (2.8).
//   and at radius 1, 2 and 4 (10, 26 and 82 taps a pixel)
//   growing  K equal chunks of 1920 x 16 and 2560 x 8 (30,720 and 20,480 pixels), K = 1, 4, 12, 36, 128: ordinary points
//            whose slope carries every term (K=128 only extends the fit, never the intercept); K = 1 is the
//            one-dispatch run the single check needs (seventeen a pass with the tiny and whole shapes)
//   split    the sizes graph-cost renders, 2560 x 1440 and 3840 x 2160, each whole and split K = 4, 12, 36 ways (360/120/40 and
//            540/180/60 rows a chunk): the fixed term against the volume terms at a fixed total
// 79 points a pass, 158 in all, each 1 warm-up and 7 judged executions. Before pass 0 the heaviest run
// warms the device until two successive medians agree within kWarmupAgreement, bounded at warmup_ms. The
// cold arm idles cold_idle_ms and times one mid-size run (reported against its later warm median). On Apple,
// 50 executions of a tight point must then pass judge_preflight. Neither control arm enters the fit.
// The columns are fixed (the dispatches), taps (pixels x taps a pixel), texels (pixels) and depth (taps
// a pixel, charged per dispatch: a thread's serial loop), the last two the RunCosts::Sweep form's zero-priced counts,
// so the volume terms separate through the radius and the shapes, and the fixed term through K at a fixed total. It
// fits the one candidate row {fixed, taps, texels, depth} and, beside it as a comparison and not a Cost, {fixed, taps,
// texels} (calibrate_filter_fit.h), each printed with (i) the tiny shapes' empty bracket against (ii) every growing
// shape's intercept, the row's swept ranges, its tight points and its slack.
// Its points go to an artifact (calibrate_io.h) as they are measured, the warm-up's lines as notes before them; the
// artifact is ended before fitting. The timed job lowers the candidate for its tight points and judges the
// production chains twice at 1440p and 4K. A failing chain withholds the row, not the artifact. The CPU refit
// repeats the factor check, not the lowering or timing, and honours pending and failed verdicts. The submission
// and cold comparisons are report-only notes. No Cost is written: the coordinator names the fit kinds.cpp takes.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "calibrate_filter_fit.h"
#include "harness.h"
#include "palladion/graph/check/calibrate.h"

namespace palladion::graph::check {

/// The warm-up stops once two successive medians of the heaviest run are this close (max / min - 1).
inline constexpr double kWarmupAgreement = 0.02;

struct CalibrateFilterConfig {
  bool preflight_only = false;   // diagnostic job: print the verdict, no cold arm, sweep, artifact of points or fit
  bool validate_only = false;    // exercise both forms under actual validation; no timing verdict or fit
  std::vector<std::uint32_t> radii{1, 2, 4};
  /// The tiny growing shape (a chunk's width x rows), its K and its radii (the kind's whole domain, 0 to
  /// kFilterMaxRadius); none: no tiny shape of its own. The other shapes take `radii`.
  std::optional<std::pair<std::uint32_t, std::uint32_t>> tiny{{80, 2}};
  std::vector<std::uint32_t> tiny_k{1, 2, 4, 8, 12};
  std::vector<std::uint32_t> tiny_radii{0, 1, 2, 3, 4};
  std::vector<std::pair<std::uint32_t, std::uint32_t>> growing{{1920, 16}, {2560, 8}};  // a chunk's width x rows
  std::vector<std::uint32_t> growing_k{1, 4, 12, 36, 128};
  std::vector<std::pair<std::uint32_t, std::uint32_t>> split{{2560, 1440}, {3840, 2160}};  // the raster
  std::vector<std::uint32_t> split_k{1, 4, 12, 36};
  std::uint32_t passes = 2;
  std::uint32_t warmup_ms = 2000;     // the warm-up's bound
  std::uint32_t cold_idle_ms = 5000;  // the cold arm's idle (where the device measures; else none)
  std::string run_id = "local";
  /// Where the sweep's artifact goes (calibrate_io.h): its specs first (where they do not write, nothing is measured),
  /// each point as it is measured, its end line before the fits run and only when every planned point was written.
  /// Empty: none.
  std::string points_file;
};

class KeepAwake;

struct FilterChecks {
  FilterPlanCharges planned;
  std::vector<std::string> failures;
  std::size_t judged = 0;  // production filter brackets given an (a) verdict
};

/// Lower this sitting's candidate (not the installed row) for every tight point and judge the production chains
/// in two passes. Sizes are the production rasters in the job; a trace test uses smaller stand-ins.
FilterChecks check_filter_candidate(const Exec& base, const CostCalibration& candidate, std::span<const SweepPoint> points,
                                    std::span<const std::pair<std::uint32_t, std::uint32_t>> sizes,
                                    const KeepAwake* awake = nullptr);

struct CalibrateFilterResult {
  FilterChecks checks;
  std::vector<SweepPoint> points;
  std::vector<std::pair<std::string, CostCalibration>> fits;  // per spec: its name and its calibration
  bool measured = false;  // unvalidated, with timestamps, on a hardware executor
};

/// Check the tight charges against the lowered plan, print the fits and append both verdicts when recording.
void finish_filter_checks(CalibrateFilterResult& out, CalibrationArtifactWriter* record);

/// The points a sitting of `cfg` plans: passes x (tiny radii x tiny K + radii x (growing shapes x K + split rasters x K)).
inline std::size_t planned_points(const CalibrateFilterConfig& cfg) {
  return std::size_t(cfg.passes) *
         ((cfg.tiny ? cfg.tiny_radii.size() * cfg.tiny_k.size() : 0) +
          cfg.radii.size() * (cfg.growing.size() * cfg.growing_k.size() + cfg.split.size() * cfg.split_k.size()));
}

/// Single-dispatch ceiling on the raw filter bracket; a K-chunk run is not a single dispatch.
std::string filter_dispatch_refusal(const RunTime& t);

/// Measures the sweep and fits it, printing every point (its raw samples too) and both fits' lines. Every point must
/// be measured (none refused): a refusal fails the arm by name. Under validation, or on a device that is not hardware,
/// it prints that it is not a measurement. validate_only exercises the form and the submission pair alone.
CalibrateFilterResult calibrate_filter_arm(const Exec& base, const CalibrateFilterConfig& cfg);

}  // namespace palladion::graph::check
