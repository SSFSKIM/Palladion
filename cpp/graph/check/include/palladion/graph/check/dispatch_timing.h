// Case (f): graph-check's comparison of measured GPU time with the estimates (exec.h, Cost; PassSite::estimate_ps) and
// the bound on one dispatch. One rule, shared by N3's graph-check arm over its fixture nodes and every lane's judge job.
// Test-only: pld_graph_dispatch_timing links pld_graph alone and is in no production library.
//
// The judged form (binding on case f and on every lane's judge job): medians judge, single samples are printed. One
// warm-up execution of the job is discarded, then at least kTimingRepeats repeats, matched across them by key. Two
// rules, each from its own executions of the job:
//  (b) the bound, per dispatch (judge_dispatches): whatever its provenance, a dispatch fails where its median exceeds
//      the bound in force for its plan (dispatch_ns as the preset resolved it). Bracketed per dispatch
//      (InstanceContext::time_each_dispatch). A call that recorded n > 1 dispatches is bracketed whole: at or under the
//      bound it passes (each of its dispatches is); above it, each per-dispatch interval the caller supplies is judged
//      against the bound, and with none supplied the call fails, by name.
//  (a) the envelope, per run (judge_runs): a run is K consecutive chunks of one pass or node as production records
//      them, bracketed once (no stamp inside: on Metal each stamp ends a commit, and stamping each dispatch measured
//      commit artefacts, not the kernel). A run whose every chunk is Calibrated fails where its median, less the
//      bracket constant, exceeds the sum of its chunks' estimates (no margin). Per-dispatch (a) is not judged: its
//      figures are printed as calibration findings and fail nothing.
// A single sample above its estimate or the bound, and a Provisional figure above its estimate, are printed and fail
// nothing.
//
// Where it judges: judge_dispatches reads the device's own validation (Device::validationState), never a caller's flag.
// Under validation it records every figure and judges none, since no row is timed under validation (design section 17).
// graph-check runs every case under validation, so there case (f) only records; it judges in graph-cost's timed row
// (GraphCost.TimestampsAgainstEstimates, PALLADION_GRAPH_COST=1), which runs unvalidated.
//
// The contract:
//  - The unit is one of an instance made with InstanceContext::time_each_dispatch, so each dispatch (a Work pass that
//    is not a Copy or a Fill) lies between two Timestamp passes of its own. Call after the wait on the unit's last
//    submission, with the device it ran on, the instance and the unit's index, its recording and a name the lines
//    start with.
//  - `keep` chooses the dispatches by their PassSite (its work, an index into Instance::works, and its template); none
//    keeps every dispatch.
//  - A "dispatch" here is a graph pass: one record call, which may make up to its Cost::dispatches dispatches. Its
//    bracket spans them all and its estimate is their sum (exec.h, Cost), so the two are compared as they are.
//  - Each kept dispatch gets one line, the strict per-sample comparison: its measured interval against its estimate
//    (with its Cost's provenance) and the bound in force. One execution judges nothing: the judgement is
//    judge_dispatches's, over the job's repeats.
//  - A bracketed dispatch whose stamps the device did not answer (Vulkan answers 64 stamps a list) counts in
//    `unanswered`, apart from the failures; the caller fails its arm when it is above 0 ("the device did not answer N of
//    M brackets; lower the dispatch count"), so the rule never compares the first dispatches alone. A stamp still pending
//    after its retries, or a pair reversed or zero-length, is `error`, named by the shared validator (take.h,
//    stampInterval); no such bracket gives an interval.
//  - A kept dispatch without a bracket of its own (an instance made without the option) is `error`, not compared; a
//    device whose facts report no timestamps compares nothing and says so in `lines`.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/instance.h"

namespace palladion::graph::check {

/// Which dispatch of a job a measurement is, the same across repeats of the job: its node (and whether in a shadow
/// production), its pass template, and where it sits along the pass's repetitions, a run's bands and rows, and its own
/// cut axis's chunks. The ruled key (node, pass, chunk index) is its projection where shadow, repetition, band and row
/// are trivial.
struct DispatchKey {
  std::uint32_t node = 0;
  bool shadow = false;
  std::uint32_t tmpl = 0, repetition = 0, band = 0, row = 0, chunk = 0;
  auto operator<=>(const DispatchKey&) const = default;
};

/// One kept dispatch as one execution measured it.
struct DispatchTime {
  DispatchKey key;
  std::uint32_t pass = 0;            // its index in the unit's passes
  std::uint32_t work = 0, tmpl = 0;  // PassSite::work and ::tmpl
  std::string label;                 // the unit's label for it
  std::optional<std::uint64_t> estimate_ps;  // none where its template declares no Cost
  Cost::Provenance provenance = Cost::Provenance::Provisional;  // its Cost's, where it has one (PassSite::provenance)
  std::uint64_t bound_ps = 0;                // the bound in force for its plan (Instance::dispatch_bound_ps); 0: none
  bool bracketed = false;                    // it lies between two Timestamp passes of its own
  std::optional<std::uint64_t> measured_ns;  // none where the device did not answer both of its stamps
  /// The dispatches its record call made, as InstanceContext::count_dispatches counted them (dispatch_times'
  /// `recorded`); none where not counted, and then the bracket is judged as one dispatch's.
  std::optional<std::uint32_t> recorded;
};

struct DispatchTimes {
  bool timestamps = false;               // the device reports timestamps; false: nothing was read
  std::vector<DispatchTime> dispatches;  // every kept dispatch, in pass order
  std::size_t compared = 0;              // of those, estimated and measured
  std::size_t unanswered = 0;            // of those, bracketed and not measured: a stamp the device did not answer
  /// The strict per-sample comparison (the primitive the judgement's lists come from): one line per kept dispatch, its
  /// measured interval against its estimate and the bound (or one saying the device has no timestamps).
  std::vector<std::string> lines;
  /// A kept dispatch without a pair of its own: the stamp right before it opening a pair (the instance places them in
  /// pairs, the empty pair first) and the one right after it closing that pair. Two stamps of different pairs around
  /// it (bracket_only leaving it out between two chosen dispatches) are not its pair, and it is not read.
  std::string error;
};

using DispatchFilter = std::function<bool(const PassSite&)>;

/// One execution of unit `unit` of `instance`, measured after the wait on its last submission.
/// `recorded`: the unit's per-pass dispatch counts (InstanceContext::recorded_dispatches; 0 where not counted).
DispatchTimes dispatch_times(const gpu::Device& device, const Instance& instance, std::uint32_t unit,
                             const gpu::Recording& recording, std::string_view name, const DispatchFilter& keep = {},
                             const std::vector<std::uint32_t>* recorded = nullptr);

/// The count rule read where the sample is taken: empty when every bracketed dispatch of `t` was answered, else
/// "<name>: the device did not answer N of M brackets; lower the dispatch count". A caller whose intervals are required
/// fails its take with it (take.h), so a sample that lost a stamp is never voided by a wait and then retaken clean.
std::string unanswered_error(const DispatchTimes& t, std::string_view name);

// ---- Case (f)'s judgement: repeats of one job, each dispatch judged on its median -------------------------------

/// Executions of a job made before the judged ones and discarded: the first pays once for what no estimate prices
/// (pipelines and caches still cold, memory made resident).
inline constexpr std::size_t kTimingWarmups = 1;
/// The fewest executions judged after the warm-ups: each dispatch on the median of its intervals over them. Seven, so
/// one or two intervals stretched by another process on a shared host move neither the median nor the verdict.
inline constexpr std::size_t kTimingRepeats = 7;

/// One dispatch across the judged executions.
struct DispatchVerdict {
  DispatchKey key;
  std::string label;
  std::optional<std::uint64_t> estimate_ps;
  Cost::Provenance provenance = Cost::Provenance::Provisional;
  std::uint64_t bound_ps = 0;              // the bound in force for its plan; 0: none held
  std::optional<std::uint32_t> recorded;   // the dispatches its call made (DispatchTime::recorded)
  std::vector<std::uint64_t> measured_ns;  // its answered intervals over the judged executions, in execution order
  std::size_t unanswered = 0;              // of the judged executions, those whose interval the device did not answer
  // Over measured_ns, when every interval was answered. The median in picoseconds: over an even count, the mean of
  // the middle two.
  std::optional<std::uint64_t> median_ps, min_ns, max_ns;
  bool over_estimate = false;  // a median above its estimate, whatever its provenance: a calibration finding, printed
  bool over_bound = false;     // fails (b), judged, whatever the provenance (DispatchJudgement)
};

/// Per call that recorded n > 1 dispatches, keyed by its DispatchKey: the median interval in ns of each of its
/// dispatches over the judged executions, in call order (the caller measures them its own way). Judged against the
/// bound only where the whole call's median is above it.
using DispatchIntervals = std::map<DispatchKey, std::vector<std::uint64_t>>;

/// What judge_dispatches found, in three outcomes each said by name in `lines`: vacuous (no timestamps: nothing
/// timed), recorded (the device validates: every figure printed, nothing judged, since no row is timed under
/// validation, design section 17), and judged (no validation).
///
/// Judged, a dispatch fails (b) on its median alone: any provenance, above the bound in force for its plan; a call of n
/// > 1 recorded dispatches above it fails on each supplied interval above the bound, or, with none supplied, as "whole
/// call of n dispatches over the bound, no per-dispatch intervals supplied". One failure list. Printed and never
/// failing by themselves: every single sample above its estimate or the bound (`samples_over`), and every median above
/// its estimate, whatever its provenance (`calibration_findings`: per-dispatch (a) is judged by judge_runs instead).
struct DispatchJudgement {
  bool timestamps = false;  // the device reports timestamps
  bool judged = false;      // timestamps, and the device reports no validation
  std::string validation;   // the device's validation as it reports it
  std::vector<DispatchVerdict> dispatches;
  std::size_t compared = 0;    // dispatches with every judged interval answered
  std::size_t bracketed = 0;   // intervals asked for over the judged executions
  std::size_t unanswered = 0;  // of those, not answered (the caller fails its arm when above 0, as for dispatch_times)
  std::vector<std::string> lines;                 // the outcome's line, then one per dispatch, pass or fail
  std::vector<std::string> bound_failures;        // (b), judged only
  std::vector<std::string> samples_over;          // single samples above the estimate or the bound: printed
  std::vector<std::string> calibration_findings;  // medians above their estimate: printed
  /// Fewer than kTimingWarmups + kTimingRepeats executions, a key one judged execution lacks or repeats, or a call
  /// whose recorded count differs between judged executions (refused before any supplied interval is used).
  std::string error;
  bool failed() const { return !bound_failures.empty(); }
};

/// Judges each dispatch of a job executed at least kTimingWarmups + kTimingRepeats times: `executions[i]` is execution
/// i's kept dispatches (every unit's dispatch_times(...).dispatches), each dispatch matched across the judged ones by its
/// DispatchKey. The warm-ups are discarded before matching. Whether to judge is read from the device itself (Device::validationState,
/// never a flag of the caller's).
DispatchJudgement judge_dispatches(const gpu::Device& device, std::string_view name,
                                   std::span<const std::vector<DispatchTime>> executions,
                                   const DispatchIntervals& intervals = {});

/// The judged median of intervals in nanoseconds, in picoseconds: the middle one, over an even count the mean of the
/// middle two (exact: their sum times 500). 0 for none.
std::uint64_t median_of_ns(std::vector<std::uint64_t> ns);

// ---- Case (f)'s envelope, stamp-free: runs of consecutive chunks, bracketed once ---------------------------------

/// The most commits a submission may make where runs are measured. On Metal each Timestamp pass ends a commit, and
/// fixed commit positions from the 13th on cost about 100 us (GraphCost.StampGaps); so a recording is refused, by name,
/// where a submission (a segment) would make more. Counted the same way on every backend, so a sweep behaves alike
/// everywhere: its stamps, plus 1 where any pass follows its last stamp. A caller needing more splits its runs across
/// submissions, each its own measured run.
inline constexpr std::uint32_t kCalibrationMaxCommits = 12;

/// What one bracket holds: a node's passes (tuning `timed`; a run's stages bracketed together), or one pass template's
/// consecutive dispatches within a node (InstanceContext::time_each_pass).
enum class RunGranularity : std::uint8_t { Node, Pass };

/// One bracket of a unit as one execution measured it.
struct RunTime {
  static constexpr std::uint32_t kNone = ~0u;
  std::uint32_t unit = 0;      // the unit's index in its instance
  std::uint32_t node = kNone;  // the canonical node of its first dispatch; kNone for the empty bracket
  bool shadow = false;
  /// The pass template its dispatches share (RunGranularity::Pass); kNone for a whole-node bracket and the empty one.
  /// Not SweepPoint::pass, which is a pass over a sweep.
  std::uint32_t pass = kNone;
  bool empty = false;           // the unit's empty bracket (InstanceContext::empty_bracket): nothing between its stamps
  std::string label;            // the node (and with `pass`, the pass's name)
  std::string implementation;   // its first dispatch's work's
  std::uint32_t chunks = 0;     // its dispatches (graph passes but Copy and Fill)
  std::uint64_t units = 0;      // the units of its chunks' axis, summed (PassSite::units)
  std::uint64_t estimate_ps = 0;  // its chunks' site estimates summed (saturating), at the declared Cost::dispatches
  bool estimated = false;       // every chunk declares an estimate
  bool calibrated = false;      // every chunk's estimate is Calibrated (PassSite::provenance: inside its swept ranges)
  /// The first chunk priced outside its Calibrated Cost's swept ranges, its reason (PassSite::cost_note); empty where
  /// none is.
  std::string outside;
  /// The first Calibrated chunk taken below a term's minimum, its clamp (PassSite::cost_note); empty where none is.
  /// A clamped run stays Calibrated and judged.
  std::string clamped;
  /// Its dispatches: each chunk's recorded count where known, else its Cost's declared dispatches.
  std::uint64_t dispatches = 0;
  /// The dispatches a run its chunks' Calibrated Costs swept (Cost::swept_run; the tightest where they differ); none
  /// where a chunk's Cost has none.
  std::optional<Cost::RunRange> swept_run;
  std::uint32_t brackets = 1;   // Timestamp pairs its interval spans
  /// The run-sum charged columns the calibration fits (PassCut::charged), named "fixed", "unit", then each count of
  /// the Cost, in its order: the fixed term and each per-dispatch count charged at the dispatches each chunk recorded
  /// (`chunk_dispatches`) where every chunk's count is known, else at the declared Cost::dispatches. Empty where its
  /// chunks do not share one Cost (a node of several templates, a run of several stages).
  std::vector<std::pair<std::string, std::uint64_t>> columns;
  std::vector<std::string> per_dispatch;  // the columns charged per dispatch: "fixed" and the per-dispatch counts
  bool recorded = false;  // every chunk's dispatch count is known (InstanceContext::recorded_dispatches)
  std::vector<std::uint32_t> chunk_dispatches;  // per chunk, its recorded count (empty unless `recorded`)
  /// The template's declared Cost::dispatches (PassCut::dispatches), where its chunks share one Cost; 0 where not.
  std::uint32_t declared_dispatches = 0;
  std::vector<std::uint64_t> chunk_units;       // per chunk, its units
  /// Per chunk, its columns at one dispatch (what PassCut::single charges), in `columns`' order.
  std::vector<std::vector<std::uint64_t>> chunk_columns;
  /// Set on every bracket run_times returns: an invalid bracket refuses the whole reading by name (RunTimes::error).
  /// None only in a RunTime made otherwise (judge_runs reads none as an interval not answered).
  std::optional<std::uint64_t> measured_ns;
};

struct RunTimes {
  /// The optional hand-over control, separate from runs so no selector can fit it or take it for B.
  std::optional<std::uint64_t> handover_ns;
  bool timestamps = false;
  RunGranularity granularity = RunGranularity::Node;
  std::vector<RunTime> runs;            // the empty bracket first where the unit holds one, then each bracket in pass order
  std::vector<std::uint32_t> commits;   // per segment (submission): its commits, counted as kCalibrationMaxCommits says
  std::vector<std::string> lines;       // one per bracket
  std::string error;  // refused (nothing read): over kCalibrationMaxCommits, a bracket against the granularity, an
                      // unbracketed dispatch, or a bracket the shared validator refuses (take.h, stampInterval: a stamp
                      // missing or pending, the pair reversed, or a bracket of work zero-length; the hand-over and
                      // the empty bracket, empty by construction, may read zero), named
};

/// Per segment of a unit, the commits its submission makes, counted as kCalibrationMaxCommits says.
std::vector<std::uint32_t> segment_commits(const Unit& u);

/// One execution of unit `unit`, read after the wait on its last submission: each bracket, at `granularity` (Node: an
/// instance with tuning `timed`; Pass: with InstanceContext::time_each_pass), and the unit's empty bracket where it
/// holds one. Refused by name (`error`) where a submission exceeds kCalibrationMaxCommits, where no unit of the instance
/// holds a bracket of work (a pair other than the empty one with a dispatch inside: empty pairs alone are controls, and
/// such an instance was instantiated without brackets), or where a bracket does not hold exactly the dispatches its granularity names (a node's or a run's
/// every dispatch; a template's every dispatch in the node), so a per-dispatch instance, or a node bracketed in part,
/// is never read as runs. A work InstanceContext::bracket_only left unbracketed is not read, and a unit it left out
/// whole yields its empty pair alone (or nothing). `recorded`:
/// the unit's per-pass dispatch counts (InstanceContext::recorded_dispatches; 0 where not counted).
RunTimes run_times(const gpu::Device& device, const Instance& instance, std::uint32_t unit, const gpu::Recording& recording,
                   const std::string& name, RunGranularity granularity = RunGranularity::Node,
                   const std::vector<std::uint32_t>* recorded = nullptr);

struct RunJudgeOptions {
  /// B, the bracket constant the calibration recorded (CostCalibration::bracket_ns), carried from the constant beside
  /// the calibrated Cost, which names the same run id as the Cost's comment (kinds.h's filter_bracket_ns, say). Where
  /// the judged graph holds Costs calibrated in different sittings, the smallest of their Bs: the smaller subtracts
  /// less, the safe direction. None: no run with a Calibrated chunk gets an (a) verdict ("a Calibrated run with no
  /// calibrated bracket: B not supplied"); a sitting's own empty-bracket median is never subtracted uncapped from one.
  std::optional<std::uint64_t> calibrated_bracket_ns;
  /// Where (a) runs: none for graph-check's and the calibration's placements, which give it a verdict; a reason for
  /// graph-cost's TimestampsAgainstEstimates, an unguarded job, where (a) is print-only and says so by that reason:
  /// each Calibrated run's comparison is printed, decides nothing and fails nothing. (b) and the device-read
  /// validation rule are the same in either placement.
  std::optional<std::string> print_only;
};

/// (a)'s one comparison: the run's median less what is subtracted, against the sum of its chunks' estimates, no margin.
/// True when above. All in picoseconds; a subtraction past the median leaves 0.
bool run_over_estimate(std::uint64_t median_ps, std::uint64_t subtracted_ps, std::uint64_t estimate_ps);

/// One run across the judged executions.
struct RunVerdict {
  RunTime run;                             // as the first judged execution read it (its measured_ns that one's)
  std::vector<std::uint64_t> measured_ns;  // its answered intervals over the judged executions
  std::size_t unanswered = 0;
  std::optional<std::uint64_t> median_ps, min_ns, max_ns;
  std::optional<std::uint64_t> empty_median_ps;  // its unit's empty bracket over the same executions
  /// What was subtracted from its median: for a Calibrated run min(the empty median, B); otherwise the empty median,
  /// for the printed figure alone.
  std::uint64_t subtracted_ps = 0;
  bool verdict = false;        // (a) decided: judged, every chunk Calibrated, B and the empty median known
  bool over_envelope = false;  // (a) failed
  bool over_estimate = false;  // corrected median above its sum, whatever its provenance (printed)
  std::string no_verdict;      // why a Calibrated run got none
};

/// What judge_runs found, the outcome said by name in `lines` as judge_dispatches says it: vacuous (no timestamps),
/// recorded (the device validates: "not judged: the device validates"), or judged.
struct RunJudgement {
  bool timestamps = false;
  bool judged = false;
  std::string validation;
  RunGranularity granularity = RunGranularity::Node;
  std::vector<RunVerdict> runs;   // every bracket but the empty ones
  std::size_t compared = 0;       // runs with every judged interval answered
  std::size_t bracketed = 0;      // intervals asked for over the judged executions (the empty brackets' included)
  std::size_t unanswered = 0;     // of those, not answered
  std::vector<std::string> lines;
  std::vector<std::string> envelope_failures;     // (a), judged only
  std::vector<std::string> calibration_findings;  // Provisional runs above their sum: printed
  std::vector<std::string> no_verdicts;           // Calibrated runs given no verdict, each with why
  std::vector<std::string> print_only;            // (a) under RunJudgeOptions::print_only: each comparison, printed
  /// Too few executions, a key one judged execution lacks or repeats, a bracket of the other granularity, or a run
  /// whose chunks, units, summed estimate, calibrated status or recorded counts differ between judged executions.
  std::string error;
  bool failed() const { return !envelope_failures.empty(); }
};

/// Judges each run of a job executed at least kTimingWarmups + kTimingRepeats times: `executions[i]` is execution i's
/// runs (every unit's run_times(...).runs, the empty brackets with them), matched across the judged ones by (unit,
/// node, shadow, pass, empty). Each run's median less the subtraction RunVerdict states is compared with its sum
/// (run_over_estimate). A run whose unit's empty bracket went unanswered in any judged execution, or that holds none,
/// gets no verdict, by name; so does a Calibrated run without `options.calibrated_bracket_ns`, and one whose dispatches
/// are above its Costs' swept run range ("outside the row's swept range (dispatches a run)", printed beside its median
/// and estimate whatever its status); a run with a chunk priced outside its swept ranges is not Calibrated (printed
/// with the reason), and a clamped one is (printed with the clamp). Whether to judge is read from the device
/// (Device::validationState); under `options.print_only` a judged (a) is printed alone, and the banner says so.
RunJudgement judge_runs(const gpu::Device& device, const std::string& name,
                        const std::vector<std::vector<RunTime>>& executions,
                        RunGranularity granularity = RunGranularity::Node, const RunJudgeOptions& options = {});

}  // namespace palladion::graph::check
