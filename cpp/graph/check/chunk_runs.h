// K equal chunks of one pass (test-only, in pld_graph_check): one regional stage cut by the time rule into `chunks`
// consecutive dispatches of the same shape (L8's run of one node at band_bytes 0, each chunk `rows` full-width rows),
// between g.source and g.encode. Bracketed per dispatch (time_each_dispatch) or once around the K chunks (`timed`: on
// Metal the K chunks then lie inside one commit, so no per-dispatch stamp and no commit boundary falls between them).
// The stamp-free form is what a cost calibration fitted on the slope across K and extent reads; GraphCost.StampGaps is
// its first user. Nothing here adds a GPU code path: the kernels are register_runs' (kinds.h), the cut is the
// instance's own time rule, the brackets the instance's own Timestamp passes.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "arms.h"
#include "harness.h"
#include "palladion/graph/check/dispatch_timing.h"

namespace palladion::graph::check {

/// The kernels a chunk run records with: runs_exec(base) at a per-tap figure (texel_ps) high enough that, for any run
/// of up to `max_chunks` chunks, the bound that cuts the stage at `rows` rows keeps g.source and g.encode whole (their
/// placeholder is 0.5 ns a texel over the whole raster). One per stage and max_chunks; the extent is the run's.
struct ChunkKernels {
  Exec exec;
  RunStage stage;                // g.run.filter (with its radius) or a pointwise g.run.<op>.<form>
  std::uint32_t max_chunks = 0;
  std::uint64_t taps = 1;        // per pixel: filter_taps(radius) for the filter, 1 for a pointwise stage
  std::uint64_t texel_ps = 0;    // the stage's placeholder figure a tap
};
/// `costs`: how the stage is priced (kinds.h, RunCosts); the calibration sweep's form is RunCosts::Sweep.
ChunkKernels chunk_kernels(const Exec& base, const RunStage& stage, std::uint32_t max_chunks, std::string* error,
                           RunCosts costs = RunCosts::Taps);

/// One chunk run's shape: `chunks` dispatches of `width` x `rows` each; the raster is width x (chunks * rows).
struct ChunkRun {
  std::uint32_t chunks = 60;
  std::uint32_t width = 1920, rows = 2;
  std::uint32_t height() const { return chunks * rows; }
};

/// The dispatch_ns at which the time rule cuts the stage at exactly `rows` rows a dispatch; 0 when that is above
/// dispatch_ns's ceiling (kDispatchNsCeiling) at this figure.
std::uint64_t chunk_bound_ns(const ChunkKernels& k, std::uint32_t width, std::uint32_t rows);
/// The tallest chunk whose bound stays under the ceiling at `width`.
std::uint32_t chunk_rows_ceiling(const ChunkKernels& k, std::uint32_t width);

enum class ChunkBrackets : std::uint8_t {
  Each,     // InstanceContext::time_each_dispatch: a timestamp pair around every dispatch
  Once,     // tuning `timed`: one pair around each node's passes, so around the K chunks together
  PerPass,  // InstanceContext::time_each_pass: one pair around each pass template's chunks (the stage has one)
};
/// The granularity run_times reads a chunk run at: Once is RunGranularity::Node, PerPass ::Pass (Each is read by
/// dispatch_times, not as runs; Node for it).
RunGranularity granularity_of(ChunkBrackets b);
/// The run (null build, with `error`, when the chunk count is above max_chunks or the bound above the ceiling).
Run chunk_run(const ChunkKernels& k, const ChunkRun& c, const std::string& name, ChunkBrackets b, std::string* error);
/// "" when the instance cut the stage into exactly c.chunks full-width dispatches of c.rows rows, in one unit (for one
/// chunk, the stage whole: no run and no time cut).
std::string chunk_structure(const Outcome& o, const ChunkRun& c);

/// Per pass of a unit: its segment (one submission each) and, for a Timestamp pass, its ordinal among that segment's
/// timestamps (-1 otherwise). On Metal a submission's i-th timestamp ends its commit i (device_mtl.mm, submit).
struct StampSite {
  std::uint32_t segment = 0;
  std::int32_t ordinal = -1;
};
std::vector<StampSite> stamp_sites(const Unit& u);
/// Per segment of a unit: its timestamps.
std::vector<std::uint32_t> segment_stamps(const Unit& u);
/// A Timestamp pass's value, asked again briefly while the device answers kTimestampNotYet; none when unanswered.
std::optional<std::uint64_t> stamp_ns(const gpu::Recording& rec, std::uint32_t pass);

/// The K chunks bracketed once, as one execution saw them.
struct ChunkTiming {
  std::string error;  // the run failed, its cut is not c.chunks x c.rows, or the chunks do not share one bracket
  std::optional<std::uint64_t> bracket_ns;  // none where the device did not answer both stamps
  std::uint32_t segment = 0;                // the bracket's segment (submission) in the run's one unit
  std::uint32_t open_stamp = 0;             // the bracket's opening stamp, its ordinal in that segment
  std::vector<std::uint32_t> stamps;        // per segment: its timestamps
  Outcome outcome;
};
/// One execution of chunk_run(k, c, name, Once) on k.exec, its bracket read after the wait.
ChunkTiming time_chunks(const ChunkKernels& k, const ChunkRun& c, const std::string& name);

}  // namespace palladion::graph::check
