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
/// The least share of a point's estimate its fixed term must hold for the point to accept it (the coordinator's ruling,
/// 2026-12-16).
inline constexpr double kFixedShareToAccept = 0.80;

/// What fixes a fit's `fixed` term, and whether the sitting may accept it (the coordinator's rule, 2026-12-16). The
/// determining points are the tight ones: stage 1, the points the LP's row (before any raise and the headroom) meets
/// within N3's kTightWithin; and where the single check raised the term, the K = 1 points whose single row
/// (chunk_columns, as N3's single check prices it) the raised row meets within the same. Each point enters at its
/// larger pass's target, as N3's fit enters it: median less min(its empty median, B) a bracket. A point's fixed share is
/// its fixed part over its estimate, the estimate computed with the fitted non-fixed terms (each at its fitted figure)
/// beside the fixed term the point is tight at. The term is accepted where at least one determining point's share is
/// kFixedShareToAccept or more: there the point is mostly fixed term, so the term is measured, not inferred from what
/// the other terms leave. Every fit is judged alike; a fit that is not Calibrated has nothing to accept.
struct FixedDetermination {
  std::vector<std::string> lines;  // "calibrate-expr fixed <fit> ...", and "calibrate-expr unaccepted <fit> ..." where not
  std::size_t determining = 0;     // the points named
  std::size_t accepting = 0;       // of those, with a share of kFixedShareToAccept or more
  double best_share = 0;           // the largest share among them
  bool accepted = true;
};
FixedDetermination fixed_determination(const std::string& fit_name, std::span<const graph::check::SweepPoint> points,
                                       const graph::check::CostCalibration& c);

/// The sitting's between-pass verdict (N3's judge_sitting over every point of its artifacts): its counts, each bound's
/// verdict, and each disagreeing point with both passes and the pass it enters at.
void print_sitting_verdict(const std::string& run_ids, std::size_t artifacts, const graph::check::SittingVerdict& v);

}  // namespace palladion::render::exprnodes
