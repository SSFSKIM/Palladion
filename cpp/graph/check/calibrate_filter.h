// GraphCost.CalibrateFilter's arm (test-only; cost_runs.cpp): the sweep that calibrates the test filter's Cost
// (g.run.filter, kinds.cpp) on the stamp-free form (palladion/graph/check/calibrate.h), the first user of
// measure_point and calibrate_cost. Run by the on-demand job graph-cost-calibrate-filter on the mini (run_calibrate_
// filter.sh), unvalidated, under tools/measure.
//
// The sweep, two full passes within the one run, every point at Node granularity (the filter is one pass, so a
// node's bracket is its pass's), its K chunks cut by the instance's own time rule (chunk_runs.h: dispatch_ns set so
// the cut is exactly K full-width chunks), between g.source and g.encode, the filter alone bracketed beside the empty
// pair (4 stamps, 5 commits a submission, within kCalibrationMaxCommits), its dispatches counted:
//   radius 1, 2 and 4 (10, 26 and 82 taps a pixel), each with
//   growing  K equal chunks of fixed content, 80 x 2, 1920 x 16 and 2560 x 8 (160, 30,720 and 20,480 pixels),
//            K = 1, 4, 12, 36: the slope across K carries every term and the intercept at K -> 0 reads B; K = 1 is the
//            one-dispatch run the single check needs (three a radius, nine a pass); the small 80 x 2 chunk keeps the
//            fixed term priced, which large chunks alone let the volume terms cover (left at 0, so Provisional)
//   split    the sizes graph-cost renders, 2560 x 1440 and 3840 x 2160, each split K = 4, 12, 36 ways (360/120/40 and
//            540/180/60 rows a chunk): the fixed term against the volume terms at a fixed total
// 54 points a pass, 108 in all, each 1 warm-up and 7 judged executions (864 executions). The columns are fixed (the
// dispatches), taps (pixels x taps a pixel) and texels (pixels, the RunCosts::Sweep form's zero-priced count), so the
// two volume terms separate through the radius and the fixed term through K at a fixed total. It fits {fixed, taps,
// texels} and {fixed, taps} and prints both, with (i) the empty bracket against (ii) every growing shape's intercept.
// Its points go to an artifact (calibrate_io.h) as they are measured, from which graph-calibrate-refit fits them again
// on the CPU through the same specs (calibrate_filter_fit.h). It writes no Cost: the coordinator names the run whose fit kinds.cpp takes (its CALIBRATION HOOK).
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "harness.h"
#include "palladion/graph/check/calibrate.h"

namespace palladion::graph::check {

struct CalibrateFilterConfig {
  std::vector<std::uint32_t> radii{1, 2, 4};
  std::vector<std::pair<std::uint32_t, std::uint32_t>> growing{{80, 2}, {1920, 16}, {2560, 8}};  // a chunk's width x rows
  std::vector<std::uint32_t> growing_k{1, 4, 12, 36};
  std::vector<std::pair<std::uint32_t, std::uint32_t>> split{{2560, 1440}, {3840, 2160}};  // the raster
  std::vector<std::uint32_t> split_k{4, 12, 36};
  std::uint32_t passes = 2;
  std::string run_id = "local";
  /// Where the sweep's artifact goes (calibrate_io.h): its specs first (where they do not write, nothing is measured),
  /// each point as it is measured, its end line before the fits run and only when every planned point was written.
  /// Empty: none.
  std::string points_file;
};

struct CalibrateFilterResult {
  std::vector<SweepPoint> points;
  std::vector<std::pair<std::string, CostCalibration>> fits;  // per spec: its name and its calibration
  bool measured = false;  // unvalidated, with timestamps, on a hardware executor
};

/// Measures the sweep and fits it, printing every point (its raw samples too) and both fits' lines. Every point must
/// be measured (none refused): a refusal fails the arm by name. Under validation, or on a device that is not hardware,
/// it runs the same sweep and prints that it is not a measurement.
CalibrateFilterResult calibrate_filter_arm(const Exec& base, const CalibrateFilterConfig& cfg);

}  // namespace palladion::graph::check
