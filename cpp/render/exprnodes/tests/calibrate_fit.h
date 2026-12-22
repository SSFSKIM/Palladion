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
/// The spec of one fit, as calibration_specs builds it. `dispatches`: D, the measured template's declared
/// Cost::dispatches; none takes today's declaration (kDispatches), as a sitting does. A refit passes the D its artifact
/// recorded: D is a fact of the sitting (every point records the declaration it was measured under, and N3 checks them
/// equal), so a refit of an earlier sitting stays its own after the declaration moves.
graph::check::NamedSpec calibration_spec(Evaluator ev, Pass p, const std::string& run_id,
                                         std::optional<gpu::DeviceClass> cls,
                                         std::optional<std::uint32_t> dispatches = std::nullopt);

/// Where the sitting was refused after its measurement (check.sh's quiet(), over N3's GPU-quiet guard, writes REFUSED beside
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
  /// Each determining point: its shape and K, the target it entered at (ps), its share, and whether it is tight at the
  /// single check (its single row) rather than at stage 1.
  struct Point {
    std::string shape;
    std::uint32_t chunks = 0;
    double target_ps = 0, share = 0;
    bool single = false;
  };
  std::vector<Point> points;
  /// E, the error propagated into the fixed term (the coordinator's form, 2026-12-16; calibrate_fit.cpp states it and
  /// its looseness): each other term's e = min(1, (1 - s)/s) from its best own share s at a determining point, E(Q) the
  /// sum of c x e at a tight point Q (c the term's part over the fixed part there), the fixed term's best point the one
  /// of least E. Identified where E <= kFixedError, or (`today`, the sufficient case kept tonight) where some determining
  /// point's fixed share reaches kFixedShareToAccept. The amendment (at P, the largest share: s(P) >=
  /// kFixedShareRestated and every term with c > small_part pinned at kTermPinnedShare) is reported, never a gate.
  struct Term {
    std::string name;
    std::size_t index = 0;          // in CostCalibration::fit
    double best_own_share = 0;      // s
    double e = 1;                   // min(1, (1 - s)/s)
    double c_at_e = 0, c_at_p = 0;  // its part over the fixed part at the least-E point and at P
    std::string best_at;
    std::uint32_t best_k = 0;
    bool pinned = false;            // s >= kTermPinnedShare
  };
  std::vector<Term> terms;
  double error_bound = 0;  // E at its least point
  std::string e_shape;
  std::uint32_t e_chunks = 0;
  double e_share = 0;
  std::string p_shape;
  std::uint32_t p_chunks = 0;
  double p_share = 0, rest_over_fixed = 0;
  bool today = false, by_error = false;
  bool amendment = false, amendment_strict = false;  // the amendment's column at small_part and at 0
  std::string form;     // "80%", "E" or "none"
  std::string refusal;  // why neither test accepts a Calibrated fit; "" where accepted
};
/// E's bound (the headroom, 1.10, covers a fixed term understated by it); the amendment's constants (P's floor, a term's
/// pinning share, and the part of the fixed term at P under which a term need not be pinned).
inline constexpr double kFixedError = 0.10;
inline constexpr double kFixedShareRestated = 0.50;
inline constexpr double kTermPinnedShare = 0.80;
inline constexpr double kSmallPart = 0.10;
FixedDetermination fixed_determination(const std::string& fit_name, std::span<const graph::check::SweepPoint> points,
                                       const graph::check::CostCalibration& c, double small_part = kSmallPart);

/// A sitting refitted from its artifacts as pld-exprnodes-refit refits it: each artifact's spec rebuilt
/// (calibration_spec), the sitting's between-pass verdict pooled over every artifact (judge_sitting) and handed to each
/// fit. Empty with `error` set where an artifact does not read, holds other than one spec, is refused, or names another
/// run or an unknown fit.
struct SittingFit {
  std::string name;
  Evaluator ev = Evaluator::Tape;
  Pass pass = Pass::Evaluate;
  graph::check::CalibrationArtifact art;
  graph::check::CostCalibration c;
};
/// With `before_verdict`, each fit is calibrate_cost's own (the rebuilt spec with the pooled verdict) and not the
/// reader's: refit_calibration withholds Calibrated from a version-3 artifact whose verdict is not Calibrated, and the
/// sitting decides that verdict from the numerical fit (record_verdicts, calibrate_sweep.h).
std::vector<SittingFit> refit_sitting(const std::vector<std::string>& artifact_paths, std::string* error,
                                      bool before_verdict = false);

/// The six artifacts' paths in a sitting's directory, in (evaluator, pass) order.
std::vector<std::string> calibration_artifact_paths(const std::string& dir);

/// What a sitting's state means for its rows (N3's CalibrationState, artifact version 3): "calibrated", "fitted, chain
/// verdict owed" (the sweep's over-charge verdict passed; the chain verdict, a later guarded job's, is owed), "sweep
/// verdict pending", "refused", "legacy record, no verdict" (version 1 or 2: never Calibrated) or "unreadable".
const char* calibration_state_phrase(graph::check::CalibrationState s);

/// The state a sitting's rows are consumed by (pld-exprnodes-refit's exit): N3's calibration_status per artifact, a line
/// each; the sitting's state is the least of its artifacts' (unreadable, refused, pending, legacy, chain owed,
/// calibrated, in that order). Exit: the state's code (0 calibrated, 2 unreadable, 3 refused, 4 pending, 5 legacy, 6
/// chain owed). A row counts as Calibrated only at 0. A passing state (0 or 6) holds only over the whole sitting:
/// exactly one artifact of each of the six fits (calibration_fit_name), all of one run id. Anything else (a subset, a
/// fit twice, a fit of another name, two runs) is `incomplete`, named, and exits kIncompleteSittingExit (7) in place of
/// the passing code; a subset stays readable for diagnosis, each artifact's own state printed.
inline constexpr int kIncompleteSittingExit = 7;
struct SittingStatus {
  graph::check::CalibrationState state = graph::check::CalibrationState::Unreadable;
  std::string incomplete;  // why the paths are not the whole sitting; "" when they are
  std::vector<std::string> lines;
  bool passing_state() const {
    return state == graph::check::CalibrationState::Calibrated || state == graph::check::CalibrationState::ChainOwed;
  }
  int exit() const { return passing_state() && !incomplete.empty() ? kIncompleteSittingExit : int(state); }
  /// calibration_state_phrase, or "incomplete sitting" where exit() is kIncompleteSittingExit.
  const char* phrase() const;
};
SittingStatus sitting_status(const std::vector<std::string>& artifact_paths);

/// The sitting's between-pass verdict (N3's judge_sitting over every point of its artifacts): its counts, each bound's
/// verdict, and each disagreeing point with both passes and the pass it enters at.
void print_sitting_verdict(const std::string& run_ids, std::size_t artifacts, const graph::check::SittingVerdict& v);

/// The sitting's largest measured single dispatch (the coordinator's ruling, 2026-12-16), reported and never a refusal:
/// over the points whose run is one chunk that recorded one dispatch (K = 1, so the template's bracket holds that
/// dispatch alone), the one of the largest median, with its largest judged sample. A run's chunks are equal, so no K > 1
/// run holds a larger single dispatch than its shape's K = 1 point. N3's single-dispatch ceiling is called on it once
/// its generic export lands; nothing here judges it.
struct LargestSingle {
  std::string shape;
  std::uint32_t pass = 0;  // the pass over the sweep
  std::uint64_t median_ps = 0, max_ns = 0;
  std::size_t singles = 0;  // the single-dispatch points it was chosen among
};
std::optional<LargestSingle> largest_single_dispatch(std::span<const graph::check::SweepPoint> points);
/// "calibrate-expr largest-single-dispatch point=<shape> pass=<n> median_ns=... max_ns=... singles=<n> (reported, never
/// refused)", or with none "... point=none singles=0".
std::string largest_single_line(const std::optional<LargestSingle>& l);

}  // namespace palladion::render::exprnodes
