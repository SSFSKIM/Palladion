// The bound on one dispatch's case (f), one dispatch at a time: graph-check's comparison of each dispatch's estimate
// (exec.h, Cost; PassSite::estimate_ps) with its measured GPU time. One rule, shared by N3's graph-check arm over its
// fixture nodes and the advisor's n4-view3d arm over engine.view3d. Test-only: pld_graph_dispatch_timing links
// pld_graph alone and is in no production library.
//
// The judged form (binding on case f and on every lane's judge job): medians judge, single samples are printed. One
// warm-up execution of the job is discarded, then at least kTimingRepeats repeats, each dispatch matched across them by
// its key. Judged, a dispatch fails (a) where its Cost is Calibrated and its median exceeds its estimate (no margin: a
// calibrated row is an upper envelope), or (b) whatever its provenance, where its median exceeds the bound in force for
// its plan (dispatch_ns as the preset resolved it). A single sample above its estimate or the bound, and a Provisional
// median above its estimate, are printed and fail nothing.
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
//    M brackets; lower the dispatch count"), so the rule never compares the first dispatches alone.
//  - A kept dispatch without a bracket of its own (an instance made without the option) is `error`, not compared; a
//    device whose facts report no timestamps compares nothing and says so in `lines`.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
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
};

struct DispatchTimes {
  bool timestamps = false;               // the device reports timestamps; false: nothing was read
  std::vector<DispatchTime> dispatches;  // every kept dispatch, in pass order
  std::size_t compared = 0;              // of those, estimated and measured
  std::size_t unanswered = 0;            // of those, bracketed and not measured: a stamp the device did not answer
  /// The strict per-sample comparison (the primitive the judgement's lists come from): one line per kept dispatch, its
  /// measured interval against its estimate and the bound (or one saying the device has no timestamps).
  std::vector<std::string> lines;
  std::string error;                     // a kept dispatch without a bracket of its own
};

using DispatchFilter = std::function<bool(const PassSite&)>;

/// One execution of unit `unit` of `instance`, measured after the wait on its last submission.
DispatchTimes dispatch_times(const gpu::Device& device, const Instance& instance, std::uint32_t unit,
                             const gpu::Recording& recording, std::string_view name, const DispatchFilter& keep = {});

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
  std::vector<std::uint64_t> measured_ns;  // its answered intervals over the judged executions, in execution order
  std::size_t unanswered = 0;              // of the judged executions, those whose interval the device did not answer
  // Over measured_ns, when every interval was answered. The median in picoseconds: over an even count, the mean of
  // the middle two.
  std::optional<std::uint64_t> median_ps, min_ns, max_ns;
  bool over_envelope = false;  // a Calibrated Cost whose median exceeds its estimate: fails (a), judged
  bool over_bound = false;     // a median above the bound in force: fails (b), judged, whatever the provenance
};

/// What judge_dispatches found, in three outcomes each said by name in `lines`: vacuous (no timestamps: nothing
/// timed), recorded (the device validates: every figure printed, nothing judged, since no row is timed under
/// validation, design section 17), and judged (no validation).
///
/// Judged, a dispatch fails on its median alone: (a) the envelope, a Calibrated Cost whose median exceeds its estimate
/// (no margin: a calibrated row is an upper envelope, its headroom in the row); (b) the bound, any provenance, a median
/// above the bound in force for its plan. Printed and never failing by themselves: every single sample above its
/// estimate or the bound (`samples_over`), and every Provisional median above its estimate (`calibration_findings`).
struct DispatchJudgement {
  bool timestamps = false;  // the device reports timestamps
  bool judged = false;      // timestamps, and the device reports no validation
  std::string validation;   // the device's validation as it reports it
  std::vector<DispatchVerdict> dispatches;
  std::size_t compared = 0;    // dispatches with every judged interval answered
  std::size_t bracketed = 0;   // intervals asked for over the judged executions
  std::size_t unanswered = 0;  // of those, not answered (the caller fails its arm when above 0, as for dispatch_times)
  std::vector<std::string> lines;                 // the outcome's line, then one per dispatch, pass or fail
  std::vector<std::string> envelope_failures;     // (a), judged only
  std::vector<std::string> bound_failures;        // (b), judged only
  std::vector<std::string> samples_over;          // single samples above the estimate or the bound: printed
  std::vector<std::string> calibration_findings;  // Provisional medians above the estimate: printed
  std::string error;  // fewer than kTimingWarmups + kTimingRepeats executions, or a key one judged execution lacks or repeats
  bool failed() const { return !envelope_failures.empty() || !bound_failures.empty(); }
};

/// Judges each dispatch of a job executed at least kTimingWarmups + kTimingRepeats times: `executions[i]` is execution
/// i's kept dispatches (every unit's dispatch_times(...).dispatches), each dispatch matched across the judged ones by its
/// DispatchKey. The warm-ups are discarded before matching. Whether to judge is read from the device itself (Device::validationState,
/// never a flag of the caller's).
DispatchJudgement judge_dispatches(const gpu::Device& device, std::string_view name,
                                   std::span<const std::vector<DispatchTime>> executions);

}  // namespace palladion::graph::check
