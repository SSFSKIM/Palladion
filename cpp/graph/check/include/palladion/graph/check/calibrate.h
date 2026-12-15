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
//  - One point per measured run. Its columns are the run's sums of the charged columns over its chunks (RunTime::
//    columns: "fixed", the dispatches; "unit", the units; each count, a per-dispatch one times the dispatches), exactly
//    what PassSite::estimate_ps sums, so the fit and judge_runs price a run identically. Both sweep designs give such
//    points: K equal chunks of fixed content (the total grows with K), and a fixed total split K ways (only the fixed
//    and per-dispatch terms grow with K). Runs that cannot be repeated K times (mixed runs) are ordinary points.
//  - Its target is the run's median less B times its brackets (one). B is the bracket constant, the time one Timestamp
//    pair adds around any work (about 6 us on Metal). It is never a free column: an uncharged constant would absorb
//    cost and leave the terms low. It must err small, since a B too large lowers every term and the judge would be
//    blind to it. So B = min((i), (ii)), floored at 0: (i) the sitting's empty-bracket median (every point's empty
//    samples together); (ii) each growing shape's least-squares intercept at K -> 0 of its medians against K, per pass
//    over the sweep. A growing shape is K equal chunks of fixed content, so its slope carries every per-chunk term and
//    the bracket constant cancels in it: what is left at K -> 0 is the constant as seen around work. The call prints
//    (i) and every (ii); it calibrates nothing without a growing shape for each granularity its points use, or where
//    any (ii) and (i) differ by more than a factor of 2 (the disagreement is named in `refusal`).
//  - The envelope is a linear program over every point of every pass: minimise the summed charged estimate subject to
//    estimate >= target at each point and every coefficient >= 0, on columns scaled to their largest value and rows
//    to their own target; solved by a dense simplex (Bland's rule) on its dual, which is feasible at the origin, its
//    optimum certified (primal and dual feasible, no gap) or else found by enumerating the vertices where affordable.
//    A solver failure on a feasible program is refused as numerical, named apart from infeasibility (envelope_lp).
//    The whole-chunk rows below constrain the envelope but do not enter its objective, the runs' summed estimate. It is the tightest per-term
//    upper envelope: an outlier raises only the terms that bind it, never every term by one multiplier (a uniform raise
//    came out 7 to 20 times too high). Then every term gets the headroom (+10%) and is rounded up to a whole picosecond;
//    a positive term under a thousandth of a picosecond is dropped only where the row still covers every target. The
//    integer row is checked through the columns against every target, and refused by name where it misses one.
//  - The fixed term and every per-dispatch count are charged at the dispatches each chunk recorded (InstanceContext::
//    count_dispatches), never at the declared Cost::dispatches D: a chunk recording fewer than D would otherwise fit
//    them at about 1/D of their worth, and PassCut::single, which charges one of each, would under-read a one-dispatch
//    chunk by up to D times. The totals the judge sums keep D, as production's estimate does. D itself is the measured
//    template's declaration (SweepPoint::declared_dispatches): one over the points, equal to the spec's, never 0, and
//    at least every chunk's recorded count, each refused by name otherwise. A point whose chunks'
//    counts are unknown is ineligible. The single check, in either of two forms,
//    at every K = 1 run: the row's single figure (the envelope, +10%, at the run's chunk at one dispatch) must cover the
//    run's target. A run recording one dispatch brackets that dispatch alone; a run recording several (a template whose
//    every record call makes several, as grid and seam, with no split in production) brackets them whole, and a bracket
//    bounds each dispatch inside it, so single >= its median - B there (the whole-chunk bound), entered as one more
//    constraint of the envelope per such point. Each pass over the sweep needs one run of either form, else the
//    per-dispatch terms (fixed and the per-dispatch counts) stay Provisional, named; `single_forms` records which form
//    proved each pass. The whole-chunk bound prices the fixed term once where a run prices it per dispatch, so a sweep
//    of large chunks alone lets the envelope cover it through the area terms and zero-price it: such a sweep needs a
//    small chunk content too.
//  - Calibrated only where every term's column varies across the points independently of the others (the fitted
//    columns have full rank over them), and only over the range it covered (`fit`'s ranges, printed in `lines`). A
//    column constant over the sweep (indistinguishable from B) or collinear with earlier ones is left unfitted, a term
//    the envelope prices at 0 is zero-priced, and either keeps the Cost Provisional, named. At least two passes over
//    the sweep (the same points in each) are required, whatever CalibrationSpec::min_passes asks below that; a single
//    pass is never Calibrated, by name. The Cost's comment
//    names the run id and the passes (`lines` print it).
//
// Refused outright (no envelope, `refusal` names the first): a point not measured (its own refusal), an ineligible one
// (a trace device, a validated device, a CPU executor, no timestamps, another class than the spec's), fewer than
// kTimingRepeats samples or empty-bracket samples, a median that is not its samples' (recomputed, never trusted), a
// missing median, a point without columns or without a spec term's column, a chunk whose recorded dispatch count is
// unknown, a declared D that is 0, differs between points or from the spec's, or is below a chunk's recorded count, a
// key twice in a pass, passes whose keys differ, a target no fitted column can cover, and a numerical failure of the
// linear program.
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
#include "palladion/graph/exec.h"

namespace palladion::graph::check {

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
};

/// One term of the fit.
struct TermFit {
  std::string name;
  double fitted_ps = 0;        // the envelope's optimum, before the headroom
  std::uint64_t envelope_ps = 0;  // with the headroom, rounded up
  bool fitted = false;         // its column varied independently of the others over the points
  bool calibrated = false;     // fitted, and priced above 0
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
};

/// Which form of the single check proved a pass over the sweep's `single` (PassCut::single): a K = 1 run recording one
/// dispatch (its bracket is that dispatch), or a K = 1 run recording several (the whole-chunk bound: a bracket bounds
/// each dispatch inside it, so single >= its median - B); None where the pass holds neither.
enum class SingleForm : std::uint8_t { None, OneDispatchRun, WholeChunkBound };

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
  std::optional<std::uint64_t> empty_median_ns;  // (i)
  std::vector<BracketReading> intercepts;        // (ii)
  /// Per pass over the sweep, the form of the single check that proved `single` there (OneDispatchRun where it holds
  /// both). A pass with None keeps the fixed and per-dispatch terms Provisional, named.
  std::map<std::uint32_t, SingleForm> single_forms;
};

/// Pure: fits the points as the header says. CPU-testable.
CostCalibration calibrate_cost(std::span<const SweepPoint> points, const CalibrationSpec& spec);

/// The envelope's linear program's result: the terms where Optimal; Infeasible only where a positive target lies on a
/// row no column reaches (X >= 0, so nothing else is); Numerical where the solver failed on a feasible program (no
/// pivot, the iteration limit, or an optimum that reads back short of a target), named apart from infeasibility.
struct EnvelopeSolution {
  enum class Status : std::uint8_t { Optimal, Infeasible, Numerical };
  Status status = Status::Optimal;
  std::vector<double> terms;  // per column, unscaled (Optimal)
  std::string why;            // what failed (otherwise)
  explicit operator bool() const { return status == Status::Optimal; }
};

/// The envelope's linear program alone (exposed for its tests): minimise the summed estimate of the first
/// `objective_rows` rows of X c (every row by default; the rest constrain only) subject to X c >= t and c >= 0, X given
/// row-major (rows x columns, every entry >= 0). Columns are scaled to their largest entry. A dense simplex on the
/// dual (Bland's rule, rows divided by their own targets) puts every positive entry of the entering column into the
/// ratio test and never steps by a limiting pivot too small to trust; its final basis is returned only once certified
/// (the vertex feasible, its multipliers >= 0, no gap between the two objectives). Where the simplex fails or its
/// basis is not certified, every vertex is enumerated where their count is affordable (2e6); otherwise Numerical.
EnvelopeSolution envelope_lp(const std::vector<std::vector<double>>& X, const std::vector<double>& t,
                             std::size_t objective_rows = SIZE_MAX);

}  // namespace palladion::graph::check
