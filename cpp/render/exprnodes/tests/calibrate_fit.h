// engine.expr_surface's six calibration fits apart from any device (C12 N4 M3): the specs, one function for the sitting
// (Check.CalibrateStampFree), the refit (pld-exprnodes-refit) and the recovery test (calibrate_test.cpp), so they cannot
// drift; and how a fit is printed. CPU only: cost.h and N3's calibrate_io.h.
//
// The artifacts (N3's calibrate_io.h, version 1): one a fit, `calibrate-expr-<evaluator>.<pass>.txt` (tape.evaluate,
// ..., kernel.flags), each holding its one spec, named as the file, and that fit's points alone, since a refit fits
// every point of its artifact. Written as the points are measured, so a fit refused at the sitting is refitted on the
// CPU from its artifact; a Calibrated row reaches cost.cpp only from that refit.
#pragma once

#include <span>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "palladion/gpu/device_class.h"
#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/render/exprnodes/cost.h"

namespace palladion::render::exprnodes {

/// "tape.evaluate", ..., "kernel.flags".
std::string calibration_fit_name(Evaluator ev, Pass p);
/// The artifact's file name of a fit: "calibrate-expr-<fit name>.txt".
std::string calibration_artifact_file(const std::string& fit_name);

/// The fit's terms: evaluate fixed, unit, kEvaluations, kDepth; fix-up fixed, unit; flags fixed, unit, kSeamScan.
std::vector<std::string> calibration_terms(Pass p);
/// The six specs, in (evaluator, pass) order, for the run and the class: the terms, D = kDispatches, N3's defaults else.
std::vector<graph::check::NamedSpec> calibration_specs(const std::string& run_id, std::optional<gpu::DeviceClass> cls);
/// The spec of one fit, as calibration_specs builds it.
graph::check::NamedSpec calibration_spec(Evaluator ev, Pass p, const std::string& run_id,
                                         std::optional<gpu::DeviceClass> cls);

/// Where the sitting was refused after its measurement (check.sh's GPU-quiet guard, gpu_quiet.sh, writes REFUSED beside
/// the artifacts): its first line, the reason; none where the directory of `path` (an artifact, or the directory
/// itself) holds no REFUSED.
std::optional<std::string> calibration_sitting_refused(const std::string& path);

/// The reason fix-up's and flags' single figure is proved by N3's whole-chunk bound alone (the coordinator's words).
inline constexpr char kNoOneDispatch[] = "no one-dispatch chunk exists for this pass; every grid has seam words";

/// A fit's lines, as the sitting and the refit print them (`calibrate-expr fit|row|raise|bracket <name> ...`): N3's
/// lines, the row with each term (its raise where the single check raised it), single_forms, provenance, B with its
/// source, and each intercept with its standard error.
void print_calibration_fit(const std::string& fit_name, std::size_t points, const graph::check::CostCalibration& c);
/// The small grids (64 x 2, 64 x 8, 64 x 32 in the steps design: 4, 10 and 34 units a step), whose runs are mostly fixed
/// term: the points that keep it priced (calibrate_sweep.h).
inline constexpr std::uint64_t kSmallGridMaxUnits = 34;

/// What fixes a fit's `fixed` term (the coordinator's ruling, 2026-12-16): the tight points that determine it, each with
/// its grid. Stage 1: the points the LP's row (before any raise and the headroom) meets within N3's kTightWithin.
/// Where the single check raised the term: the K = 1 points whose single row (chunk_columns, as N3's single check
/// prices it) the raised row meets within the same. Each point enters at its larger pass's target, as N3's fit enters
/// it: median less min(its empty median, B) a bracket. Flags' fixed term is accepted as Calibrated from the sitting only
/// where one of its determining points is a small grid (its chunk at most kSmallGridMaxUnits units); otherwise
/// `accepted` is false and a line says so by name.
struct FixedDetermination {
  std::vector<std::string> lines;  // "calibrate-expr fixed <fit> ...", and "calibrate-expr unaccepted <fit> ..." where not
  std::size_t determining = 0;     // the points named
  std::size_t small = 0;           // of those, small grids
  bool accepted = true;
};
FixedDetermination fixed_determination(const std::string& fit_name, Pass p, std::span<const graph::check::SweepPoint> points,
                                       const graph::check::CostCalibration& c);

/// The sitting's between-pass verdict (N3's judge_sitting over every point of its artifacts): its counts, each bound's
/// verdict, and each disagreeing point with both passes and the pass it enters at.
void print_sitting_verdict(const std::string& run_ids, std::size_t artifacts, const graph::check::SittingVerdict& v);

}  // namespace palladion::render::exprnodes
