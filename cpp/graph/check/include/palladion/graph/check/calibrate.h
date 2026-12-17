// A pass's Cost calibrated on the stamp-free form (C12 N3): the sweep is measured as production records it, and the
// Cost is fitted as a per-term upper envelope. Test-support only: pld_graph_calibrate links pld_graph and
// pld_graph_dispatch_timing, never graph-check's kinds or shaders, so any lane can measure its own graph with it.
//
// What is measured (measure_point). A point is one run: K consecutive chunks of one pass or node, cut by the instance's
// own time rule and recorded in production's order, bracketed once (RunGranularity::Node, tuning `timed`; or ::Pass,
// InstanceContext::time_each_pass), beside the empty bracket of the same unit (InstanceContext::empty_bracket), over
// kTimingWarmups + kTimingRepeats executions of the caller's graph. Nothing is stamped inside the run, and no
// submission holds more than kCalibrationMaxCommits commits (dispatch_timing.h): a recording that would is refused by
// name and the point is not measured; a caller needing more splits the point across submissions.
//
// What is fitted (calibrate_cost), and why in this form:
//  - One row per point (shape, K, granularity), at its larger pass (below). Its columns sum the charged columns
//    over the run's chunks (RunTime::columns: "fixed", the dispatches; "unit", the units; each count, a per-dispatch
//    one times the dispatches). The fit prices those sums in fs, unrounded. For the same dispatch counts, judge_runs
//    sums the site's estimates rounded up to ps per chunk (PassSite::estimate_ps). Both sweep designs give such
//    points: K equal chunks of fixed content (the total grows with K), and a fixed total split K ways (only the fixed
//    and per-dispatch terms grow with K). Runs that cannot be repeated K times (mixed runs) are ordinary points.
//  - Its target is the run's median less B times its brackets (one). B is the bracket constant, the time one Timestamp
//    pair adds around any work (about 6 us on Metal). It is never a free column: an uncharged constant would absorb
//    cost and leave the terms low. It must err small, since a B too large lowers every term. So B = min((i), every
//    qualifying (ii)), floored at 0: (i) the tiny shapes' empty-bracket median (at each granularity the growing shapes
//    of the fewest units a chunk, their empty samples together; the sitting's pooled empty median is printed only, as
//    the empty bracket around nothing reads higher beside long work); (ii) each growing shape's least-squares intercept
//    at K -> 0 of its medians against K, per pass over the sweep (K equal chunks of fixed content: the slope carries
//    every per-chunk term, and what is left at K -> 0 is the constant as seen around work). An intercept qualifies only
//    where its standard error is under a quarter of (i): under a percent of scatter a long shape's intercept spreads
//    far wider than B, so a plan holds, at each granularity, a tiny growing shape (under about 200 us at its largest
//    K: a tightening, not a gate), and long shapes stay ordinary points. With none qualifying B is (i), said so. The
//    row records (i), the pooled median, every (ii) with its standard error and whether it qualified, and the
//    over-charge a bracket ((i) - B). With no growing shape at all there is no (i): refused by name.
//  - Between passes: each point enters the fit once, at the larger of its passes' corrected medians (its target,
//    below), in the run rows and the single check alike: a pass that ran slower for a reason the sitting did not see
//    is still work the row must cover, and the faster pass adds no row the larger does not bound. A point whose passes'
//    raw medians differ by more than both the relative threshold and the sitting's capped preflight spread disagrees
//    (`disagreeing`: both passes' medians and corrected figures, and the figure it entered at), and does not by itself
//    refuse the fit. The whole sitting is refused, each rule named, where (a) more than kMaxDisagreeingPercent of the
//    points disagree, (b) the disagreeing points are slower in one pass more often than chance allows
//    (same_pass_skew_refuses), or (c) a disagreeing point's larger median is kDisagreeingMedianCeilingPs or more: a
//    device still warming, or a sitting disturbed, is not measurement. (a) and (b) judge the sitting (one run id, every
//    artifact it wrote): CalibrationSpec::sitting where the fit is part of one, else the fit's own points. Only the
//    same work is one point: a point whose chunks recorded other dispatch counts in another pass is another run there,
//    and enters as its own row; a pair matched so whose run columns, chunk columns, charging, declared D or brackets
//    differ measured different work, refused by name. A K = 1 point is a single row where either of its passes makes
//    it one (below), held at its larger target.
//  - Stage 1, the envelope: a linear program over the run points alone: minimise the relatively weighted sum subject
//    to estimate >= target at each point and every coefficient >= 0, solved exactly in integers (envelope_lp, exact_lp.h:
//    no tolerance anywhere; its optimum certified), each term an exact ratio: an outlier raises only the terms that bind
//    it, never every term by one multiplier (a uniform raise came out 7 to 20 times too high). The columns and targets
//    are admitted up to 2^53 and the terms up to 8 (exact_lp.h derives its width from them); beyond, refused by name.
//  - The fixed term and every per-dispatch count are charged at the dispatches each chunk recorded (InstanceContext::
//    count_dispatches), never at the declared Cost::dispatches D: a chunk recording fewer than D would otherwise fit
//    them at about 1/D of their worth. The totals the judge sums keep D, as production's estimate does. D itself is the
//    measured template's declaration (SweepPoint::declared_dispatches): one over the points, equal to the spec's, never
//    0, and at least every chunk's recorded count, each refused by name otherwise. A point whose chunks' counts are
//    unknown is ineligible.
//  - Stage 2, the single check: the row's single figure (PassCut::single's columns, a chunk at one dispatch) must cover
//    the target of each single row. A K = 1 run recording one dispatch brackets that dispatch (its single row is its run
//    row). Only in a pass with no such run does a K = 1 run recording several give a single row, the whole-chunk bound
//    (a bracket bounds each dispatch inside it); in a pass with one-dispatch runs those points are ordinary run points
//    and nothing more. The single check and everything after it are exact, on the stage-1 row's ratios. Where the
//    stage-1 row leaves a single row short, the per-dispatch terms (fixed and the
//    per-dispatch counts) are raised together by the least common factor that covers every single row (a chunk's
//    further dispatches each pay them again, which single counts once); a short row with no per-dispatch part raises
//    the fixed term alone, by the least amount. Nothing is ever lowered; each raise is recorded ("raised by the single
//    check from X to Y") and `single_forms` names the form proving each pass. A pass with neither form keeps the
//    per-dispatch terms Provisional, named. The cost: in a pass with no one-dispatch chunk the raise over-charges every
//    total by the raise times its dispatches.
//  - The final row: every term +headroom (10%, read to a millionth), rounded up to a whole femtosecond (a positive term
//    under one femtosecond dropped only where every row still covers), then checked exactly, in integers, against every run
//    point's and every single row's target: the only thing the solver's output is trusted for. A miss is refused by
//    name. Slack is the final row's unrounded fs sum over the summed targets ("loose" above 1.5: fit
//    quality, not safety).
//  - Before a sweep meets a device its plan passes the synthetic recovery check below (plan_recovery).
//  - Calibrated only where every term's column varies across the points independently of the others (the fitted
//    columns have full rank over them, by an exact elimination), and only over the range it covered (`swept`: each term's column at one dispatch, a per-dispatch one a dispatch and a volume one a chunk; printed with the points the fitted row meets within kTightWithin, and the row says it claims nothing outside them). A
//    column constant over the sweep (indistinguishable from B) or collinear with earlier ones is left unfitted, a term
//    the envelope prices at 0 is zero-priced, and either keeps the Cost Provisional, named. At least two passes over
//    the sweep (the same points in each) are required, whatever CalibrationSpec::min_passes asks below that; a single
//    pass is never Calibrated, by name; more than two are refused by name (the between-pass rule compares two, so a
//    min_passes above 2 cannot be met). The Cost's comment
//    names the run id and the passes (`lines` print it).
//
// Refused outright (no envelope, `refusal` names the first): a point not measured (its own refusal), an ineligible one
// (a trace device, a validated device, a CPU executor, no timestamps, another class than the spec's), fewer than
// kTimingRepeats samples or empty-bracket samples, a median that is not its samples' (recomputed, never trusted), a
// missing median, a point without columns or without a spec term's column, a chunk whose recorded dispatch count is
// unknown, a declared D that is 0, differs between points or from the spec's, or is below a chunk's recorded count, a
// key twice in a pass, passes whose keys differ, more terms or points, or a larger column or target, than the exact
// program admits (exact_lp.h), the linear program finding no row, and a final row that misses a point.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "palladion/graph/check/exact_lp.h"
#include "palladion/graph/exec.h"

namespace palladion::graph::check {

/// Relative threshold (max / min - 1); disagreement must also clear the preflight spread.
inline constexpr double kMaxBetweenPassSpread = 0.10;
/// (a): more disagreeing points than this percent of the points (count x 100 > this x points, in integers) refuses.
inline constexpr std::uint64_t kMaxDisagreeingPercent = 5;
/// (c): a disagreeing point whose larger median is this or more (1 ms) refuses.
inline constexpr std::uint64_t kDisagreeingMedianCeilingPs = 1'000'000'000;
/// A point is printed as tight where the fitted row (before the headroom) is within this of its target.
inline constexpr long double kTightWithin = 0.005L;
/// A term whose rounding up to a whole femtosecond (TermFit::rounding) adds more than this to its fit times the headroom
/// is a finding, printed by name for the coordinator before the row is offered; printed, never refused.
inline constexpr double kRoundingFindingAbove = 0.05;

/// One measured run of a sweep, and what the fit reads of it.
struct SweepPoint {
  std::string shape;     // the sweep shape: its points differ in `chunks` alone
  bool growing = false;  // K equal chunks of fixed content, the total growing with K: its intercept is a reading of B
  RunGranularity granularity = RunGranularity::Node;
  std::uint64_t extent = 0;       // the run's units along its axis, its chunks' summed
  std::uint64_t chunk_units = 0;  // each chunk's units where they are equal; 0 where not (a mixed run)
  std::uint32_t chunks = 0;       // K: the run's dispatches
  /// Which pass over the sweep this point belongs to (0, 1, ...). Not RunTime::pass, which is a pass template.
  std::uint32_t pass = 0;
  /// The run-sum charged columns (RunTime::columns): "fixed", "unit", then each count, the fixed term and each
  /// per-dispatch count charged at the dispatches each chunk recorded, never at the declared Cost::dispatches.
  std::vector<std::pair<std::string, std::uint64_t>> columns;
  std::vector<std::string> per_dispatch_columns;  // the columns charged per dispatch: "fixed" and per-dispatch counts
  std::vector<std::uint32_t> chunk_dispatches;    // per chunk, the dispatches its record call made (recorded)
  /// D: the measured template's declared Cost::dispatches (RunTime::declared_dispatches); 0 where unknown.
  std::uint32_t declared_dispatches = 0;
  /// Per chunk, its columns at one dispatch (PassCut::single's), in `columns`' order: what the single check prices.
  std::vector<std::vector<std::uint64_t>> chunk_columns;
  std::uint32_t brackets = 1;    // Timestamp pairs its interval is measured through
  std::uint64_t estimate_ps = 0;  // its chunks' estimates summed, as declared when measured (printed)
  bool calibrated = false;        // every chunk's Cost was Calibrated when measured (printed)
  std::vector<std::uint64_t> samples_ns;  // its bracket over the judged executions, the warm-ups discarded
  std::optional<std::uint64_t> median_ps;  // of samples_ns (median_of_ns), recomputed by calibrate_cost
  std::vector<std::uint64_t> empty_samples_ns;  // its unit's empty bracket over the same executions
  std::optional<std::uint64_t> empty_median_ps;
  /// Measured with timestamps, unvalidated, on a hardware executor: only such timings are fitted.
  bool eligible = false;
  std::optional<gpu::DeviceClass> device_class;
  std::string device;   // the device as printed: its class, executor and validation
  std::string refusal;  // why it was not measured; "" when it was
  /// The device's facts behind `eligible`, as measure_point read them (each recorded per point, calibrate_io.h):
  /// "hardware", "translated", "cpu" or "trace" ("" where not measured by measure_point); its validation as the device
  /// reported it; whether it had timestamps.
  std::string executor;
  bool validated = false;
  bool timestamps = false;
};

/// What one execution of the caller's graph hands measure_point: run_times of every unit it waited on, read in that
/// unit's wait (before the recording is let go) with the point's granularity.
struct RunExecution {
  std::vector<RunTimes> units;
  std::string error;  // the execution failed
};

/// Which run of the executions a point measures, and how the sweep names it.
struct PointShape {
  std::string shape;
  bool growing = false;
  RunGranularity granularity = RunGranularity::Node;
  /// Chooses the point's run among every unit's runs (the empty brackets are never offered); exactly one must match.
  std::function<bool(const RunTime&)> select;
};

/// Measures one point: kTimingWarmups + kTimingRepeats calls of `execute_once`, the point's run (chosen by
/// `shape.select`) and its unit's empty bracket read from each. Refused by name (`refusal`, nothing measured) where
/// the first execution's recording exceeds kCalibrationMaxCommits in a submission, where an execution fails, where
/// not exactly one run matches, where its unit holds no empty bracket, where the run holds other than `chunks`
/// dispatches over `extent` units, or where a chunk's recorded dispatch count is unknown (the caller instantiates with
/// InstanceContext::count_dispatches and hands run_times the counts). The point's figures (columns, counts, declared D,
/// estimate) are the first judged execution's; a later judged one declaring another D or recording other counts is
/// refused by name, and the warm-ups are discarded whole. `pass` is which pass over the sweep the point belongs to.
SweepPoint measure_point(const gpu::Device& device, const std::function<RunExecution()>& execute_once,
                         std::uint64_t extent, std::uint32_t chunks, std::uint32_t pass, const PointShape& shape);

/// A point whose raw medians clear both disagreement thresholds (CostCalibration::disagreeing).
struct PassDisagreement {
  std::string shape;
  std::uint32_t chunks = 0;  // K
  RunGranularity granularity = RunGranularity::Node;
  struct Reading {
    std::uint32_t pass = 0;
    std::uint64_t median_ps = 0;    // as measured: what the spread is measured on
    std::int64_t corrected_ps = 0;  // less what the judge subtracts (min(its empty median, B) a bracket), unclamped
  };
  std::vector<Reading> readings;   // per pass over the sweep, in pass order
  double spread = 0;               // the largest median over the least, less 1
  std::uint32_t slower_pass = 0;   // the pass of the largest median (the first where several are)
  std::uint32_t entered_pass = 0;  // the pass of the largest corrected median, which the fit took
  std::uint64_t entered_ps = 0;    // that corrected median, clamped at 0: the row's target
};

/// One point of a sitting as its passes measured it, for judge_sitting: its identity and each pass's figures.
struct PassPoint {
  std::string shape;
  std::uint32_t chunks = 0;  // K
  RunGranularity granularity = RunGranularity::Node;
  /// Per pass over the sweep: its median as measured (the spread is measured on it) and its corrected median (less
  /// what the judge subtracts; the point enters a fit at its largest).
  std::vector<PassDisagreement::Reading> readings;
};

/// The between-pass judgment of a whole sitting: its disagreeing points, and each bound's verdict.
struct SittingVerdict {
  std::size_t points = 0;                     // the points judged
  std::uint64_t preflight_spread_ns = 0;       // effective work spread, capped at the awake band
  std::vector<PassDisagreement> disagreeing;  // in the order given
  /// Each bound's refusal, naming the rule; absent where it holds. (a) more than kMaxDisagreeingPercent of the points
  /// disagree; (b) same_pass_skew_refuses over the disagreeing points, split by which of the two passes was slower;
  /// (c) a disagreeing point's larger median is kDisagreeingMedianCeilingPs or more.
  std::optional<std::string> a, b, c;
  /// The pairing the bounds stand on, refused by name where it fails: the sitting compares exactly two passes over
  /// the sweep, and each point's readings are one each of those two (a point with one reading is not a pair, and never
  /// disagrees). Where it fails, (b) is not computed: a sign test has no even null over other than two passes.
  std::optional<std::string> pairing;
  bool refused() const { return pairing || a || b || c; }
  std::string refusal() const;  // every refusing bound's text (pairing, (a), (b), (c)), "; " between; "" where none
};

/// What calibrate_cost fits, and how the result is named.
struct CalibrationSpec {
  /// The terms fitted, by column name ("fixed", "unit", a count's name), in the order the envelope declares them. A
  /// column of the points that is not named here is not fitted and is absent from the envelope.
  std::vector<std::string> terms;
  /// The Cost's Cost::dispatches: must equal the measured template's declaration (SweepPoint::declared_dispatches),
  /// which bounds every chunk's recorded count; neither may be 0.
  std::uint32_t dispatches = 1;
  double headroom = 0.10;
  std::string run_id;  // the sweep job's run, which the Cost's comment and the constant beside it name
  std::optional<gpu::DeviceClass> device_class;  // where set, a point of another class is refused
  std::size_t min_passes = 2;  // passes over the sweep a Calibrated Cost needs; below 2 it is taken as 2
  /// The sitting's pooled between-pass verdict (judge_sitting over every point pair of the run id, across every
  /// artifact it wrote), where the fit's points are only part of the sitting. Set, the fit takes the pairing, (a) and
  /// (b) from it; unset, the fit judges its own points as the whole sitting (judge_sitting over them), and either way
  /// follows the one path below. (c) is per point: always judged on the fit's own points. A runtime input, never
  /// recorded in an artifact (calibration_spec_text omits it).
  std::optional<SittingVerdict> sitting;
};

/// One term of the fit.
struct TermFit {
  std::string name;
  double fitted_ps = 0;           // the envelope's optimum, before the headroom
  std::uint64_t envelope_fs = 0;  // with the headroom, rounded up
  /// The rounding factor: envelope_fs over 1000 x fitted_ps x (1 + headroom), what the rounding up to a whole femtosecond adds
  /// on top of the headroom, from the final row (0 for a term dropped as negligible); none where the term is unfitted or
  /// fits at 0. Printed on its term line, and above 1 + kRoundingFindingAbove as a finding.
  std::optional<double> rounding;
  bool fitted = false;         // its column varied independently of the others over the points
  bool calibrated = false;     // fitted, and priced above 0
  /// Its stage-1 figure where the single check raised it (fitted_ps is then the raised figure).
  std::optional<double> raised_from_ps;
  std::string note;            // why not: constant, collinear, zero-priced
  /// The range it covered: its column per point (the run's sum) and per chunk (each chunk's own column, a per-dispatch
  /// one times the chunk's recorded count: a mixed run's extremes, not its average).
  std::uint64_t run_min = 0, run_max = 0;
  double chunk_min = 0, chunk_max = 0;
};

/// One reading of B from a growing shape: its medians against K, least squares, at K -> 0.
struct BracketReading {
  std::string shape;
  std::uint32_t pass = 0;  // over the sweep
  RunGranularity granularity = RunGranularity::Node;
  std::size_t ks = 0;      // distinct K values (at least 2 to read one)
  double intercept_ns = 0;
  double se_ns = -1;       // its least-squares standard error (-1: not read)
  bool qualified = false;  // se_ns under a quarter of the empty bracket's median: a reading of B
  std::string why;         // why not read or not qualified
};

/// Which form of the single check proved a pass over the sweep's `single` (PassCut::single): a K = 1 run recording one
/// dispatch (its bracket is that dispatch), or a K = 1 run recording several (the whole-chunk bound: a bracket bounds
/// each dispatch inside it, so single >= its median - B); None where the pass holds neither.
enum class SingleForm : std::uint8_t { None, OneDispatchRun, WholeChunkBound };

/// One term's swept range (CostCalibration::swept).
struct SweptRange {
  std::string name;
  bool per_dispatch = false;  // charged a dispatch (else a chunk)
  std::uint64_t min = 0, max = 0;
};

/// The charged columns at the larger pass: the exact rounded row in fs before any per-chunk ps ceiling.
struct TightCharge {
  std::size_t input = 0;  // index in the original sweep
  std::uint64_t target_ps = 0;
  long double fitted_ps = 0;
  unsigned __int128 envelope_fs = 0;
  long double headroom = 0;
};

struct CostCalibration {
  std::vector<TermFit> fit;  // per spec term
  Cost envelope;             // the fitted Cost (its provenance Calibrated only with no refusal)
  std::size_t points = 0;
  std::vector<std::string> varied;  // the terms calibrated
  std::vector<std::uint32_t> passes;
  std::string run_id;
  Cost::Provenance provenance = Cost::Provenance::Provisional;
  std::string refusal;  // "" when Calibrated; else every reason, "; " between
  bool refused = false;  // the input itself was refused: no envelope
  std::vector<std::string> lines;
  /// B, the bracket constant subtracted at every point (and recorded for judge_runs: RunJudgeOptions::
  /// calibrated_bracket_ns), and how it was chosen.
  std::uint64_t bracket_ns = 0;
  std::string bracket_source;
  std::optional<std::uint64_t> empty_median_ns;  // (i): the tiny shapes' empty-bracket median
  std::uint64_t pooled_empty_median_ns = 0;      // every point's empty samples together (printed only)
  std::uint64_t bracket_overcharge_ns = 0;       // (i) - B, a bracket: what each target keeps of the empty bracket
  std::vector<BracketReading> intercepts;        // (ii)
  /// Per pass over the sweep, the form of the single check that proved `single` there (OneDispatchRun where it holds
  /// both). A pass with None keeps the fixed and per-dispatch terms Provisional, named.
  std::map<std::uint32_t, SingleForm> single_forms;
  /// The final row's unrounded fs sum over the summed targets of the run points (evidence of fit quality, not
  /// of safety: above 1.5 the lines print "loose").
  double slack = 0;
  /// Per spec term, its column's least and largest value over the fitted points at one dispatch: a per-dispatch column
  /// (fixed, a per-dispatch count) as charged a dispatch, a volume column a chunk. The row is Calibrated inside these
  /// ranges and claims nothing outside them (its lines say so).
  std::vector<SweptRange> swept;
  /// The points the fitted row (before the headroom) meets within kTightWithin of their targets, by name.
  std::vector<std::string> tight;
  std::vector<TightCharge> charges;  // aligned with tight
  /// The points whose passes disagree, each with both passes' figures and the one it entered at; recorded also where
  /// the sitting is refused on them.
  std::vector<PassDisagreement> disagreeing;
  std::uint64_t preflight_spread_ns = 0;  // effective work spread used to judge these points
};

/// Lists pairs exceeding both kMaxBetweenPassSpread (max / min - 1) and the preflight work spread
/// (max - min, capped at 20 us), with both passes' figures and the figure each enters a fit at (its largest
/// corrected median), and gives (a), (b) and (c). (a) and (b) are judged per sitting: a sitting is one run id, so
/// callers pass every point measured in the sitting, across every artifact that sitting wrote (every point pair of the
/// run id), each point once with all its passes; never one fit's or one artifact's alone. (c) is judged per point. A
/// point with fewer than two readings never disagrees. A caller fitting part of a sitting hands the verdict to each fit
/// (CalibrationSpec::sitting); without one, calibrate_cost judges its own points as the sitting (the filter: one
/// artifact is one sitting).
SittingVerdict judge_sitting(std::span<const PassPoint> points, std::uint64_t preflight_spread_ns = 0);

/// (b), same-pass skew over the disagreeing points, `slower_first` of them slower in one pass and `slower_second` in
/// the other: true (refuse) where a two-sided exact sign test (binomial, p = 1/2) gives p < 0.01. Exact, in integers:
/// with n points and k the larger count, refuse where 200 x sum_{i >= k} C(n, i) < 2^n (any n: the sums are as wide as
/// they need). Under 8 points it never refuses.
bool same_pass_skew_refuses(std::uint32_t slower_first, std::uint32_t slower_second);

/// Pure: fits the points as the header says. CPU-testable.
/// The work spread is live input only. Without a preflight (including numerical refits) it is zero.
/// A pooled sitting supplies its own spread, also used for this fit's per-point judgment.
CostCalibration calibrate_cost(std::span<const SweepPoint> points, const CalibrationSpec& spec,
                               std::uint64_t preflight_spread_ns = 0);

// ---- The plan check: synthetic recovery before a sweep meets a device -------------------------------------------
//
// A sweep's plan calibrates a term only if, given times made from a known true row through the fit's own run-sum
// columns, the fit's FINAL row (after the headroom and the rounding) prices that term at or above its truth and within
// a stated factor of it: once noise-free (exactly truth x (1 + headroom), rounded up; anything else is a defect or a
// model mismatch), and once perturbed as a sitting is (each pass's work scaled independently by up to the between-pass
// spread, the empty bracket off B by a nanosecond, every median in whole ns), over fixed seeds. A term under its truth
// there is a finding whose cure is points that separate it, never a larger margin; such a term is not Calibrated by
// that plan.

/// How one synthetic sitting is made from a plan.
struct SyntheticSitting {
  std::map<std::string, double> truth_ps;  // per spec term, picoseconds a unit of its column (absent: 0)
  std::uint64_t bracket_ns = 6000;         // B: each point's median carries it once a bracket
  std::vector<double> pass_scale;          // per pass over the sweep, its work's factor (absent: 1)
  std::int64_t empty_offset_ns = 0;        // the empty bracket's samples read B plus this
  /// Each point's work further scaled by 1 + a uniform draw in [-point_noise, point_noise] (seeded by `seed`): the
  /// scatter within a pass that a long growing shape's intercept magnifies.
  double point_noise = 0;
  std::uint32_t seed = 0;
};

/// One term's recovery: its truth, the final row's figure, and their ratio.
struct TermRecovery {
  std::string name;
  double truth_ps = 0;
  std::uint64_t final_fs = 0;
  double ratio = 0;   // final / truth (0 where the truth is 0)
  bool ok = false;    // final >= truth and final <= factor x truth (a 0 truth: final 0 too)
};

struct PlanRecovery {
  CostCalibration fit;
  std::vector<TermRecovery> terms;  // per spec term
  bool ok = false;                  // the fit not refused, and every term ok
  std::vector<std::string> lines;   // one per term, and the fit's refusal where there is one
};

/// The plan's points (as measure_point hands them; their samples are replaced) given the sitting's synthetic times:
/// each point's median is llround((sum over spec terms of truth x its run-sum column) x its pass's scale / 1000 + B x
/// brackets) ns over kTimingRepeats equal samples, its empty bracket B + empty_offset_ns; then calibrate_cost, and
/// each term of the final row judged against its truth within `factor`.
PlanRecovery plan_recovery(std::span<const SweepPoint> plan, const CalibrationSpec& spec, const SyntheticSitting& sitting,
                           double factor);

/// The envelope's linear program's result: an optimum (Fitted), or Failed with the reason named (no row found, a
/// negative input, an input beyond the admitted range). The final row the caller builds from it is still checked
/// exactly against every point (calibrate_cost does, in integers): the independent guard.
struct EnvelopeSolution {
  enum class Status : std::uint8_t { Fitted, Failed };
  Status status = Status::Fitted;
  std::vector<double> terms;  // per column, row.num[i] / row.den to a double's precision (Fitted; display only)
  ExactRow row;               // the optimum, exactly (Fitted)
  std::string why;            // what failed (Failed)
  explicit operator bool() const { return status == Status::Fitted; }
};

/// Minimise the weighted sum of estimates, so long runs cannot put their noise into a short run's fixed price.
/// For objective row j, b_j is the bit length of max(t_j, B, 1 us) in ps. Weight 2^(max b - b_j) is exact,
/// proportional to the reciprocal of that floored target to within a factor of two. The target is a median less
/// the bracket B, itself uncertain by a fraction of B (filter intercepts 3.9–6.2 us against B = 3.1 us). Above B
/// the relative error this adds is bounded by that fraction; below B it is unbounded, so give a point there no
/// more weight than one at B. The 1 us minimum protects even a sitting whose B floors at zero.
/// The maximum and the sum range over the first
/// `objective_rows` rows of X c (every row by default; the rest constrain only) subject to X c >= t and c >= 0, X given
/// row-major (rows x columns; every entry and target a whole number in the admitted 0 to 2^53, a negative one Failed by
/// name). Solved exactly on its dual (exact_lp.h), its optimum certified.
EnvelopeSolution envelope_lp(const std::vector<std::vector<std::int64_t>>& X, const std::vector<std::int64_t>& t,
                             std::size_t objective_rows = SIZE_MAX, std::uint64_t bracket_ns = 0);

}  // namespace palladion::graph::check
