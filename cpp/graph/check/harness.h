// graph-check's harness (C12 N3, M3 part 1): a graph of the g.* kinds planned, instantiated and run on a device as N4
// will run one, its roots read back. The same code runs on the trace device (the CPU test: structure, no bytes) and on
// each GPU executor (graph-check: bytes), so the structure is proved before a GPU sees it.
//
// The threading model, as this runner keeps it: the instance is immutable once recording starts; each list of a segment
// is recorded on a thread of its own (the cuts: lists_per_frame), its record callbacks reading only the instance, their
// nodes' parameters, their list and the warmed pipelines; CPU work and stream regions are taken in `prepare`, before
// any list is recorded; pipelines are made by `Exec::warm`, an Owner's call, before any frame; the onSegment hook only
// copies readback bytes; the runner waits only from its own thread. Each run admits one frame, copies its roots out of
// the readback, and lets the frame and its recording go before it returns: no handle outlives the run (the third
// condition on M3's first part).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "kinds.h"
#include "palladion/gpu/gpu.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"

namespace palladion::graph::check {

/// What every run reads: the g.* kinds registered on a builder and frozen, once per process.
std::shared_ptr<const RegistrySnapshot> world();

/// One device and its warmed pipelines (Pipelines::warm, an Owner's call before any frame).
struct Exec {
  gpu::Device* device = nullptr;
  std::shared_ptr<const Pipelines> pipelines;
  /// The trace device's: completes every pending submission (the test plays the GPU). Empty on a GPU: the runner waits.
  std::function<void()> settle;
  /// Each submission's Completion by its serial, read after the run's wait; empty: device->wait. The GPU interval is
  /// taken from it, never from a segment hook's completion, which carries none (the core fills a submission's
  /// interval after its hooks have run). A seam for the trace tests, which time nothing.
  std::function<gpu::Completion(gpu::Serial)> completion;
  /// Off forces separate slots for every run, including the shutter extension (poison control).
  bool reuse_scratch = true;
  /// InstanceContext::placed_by_lifetime for every run, as the frame loop sets it where the device's slots share memory:
  /// reuse then makes one slot of a recycled group's products alone.
  bool placed_by_lifetime = false;
  bool kernels = false;  // the device runs kernels, so the bytes mean something
  /// The snapshot `pipelines` was warmed from, which the runs are planned against; null: world(). graph-cost's warming
  /// arms set their salted copy of the world (salt.h).
  std::shared_ptr<const RegistrySnapshot> registry;
  /// InstanceContext::lifetime_fill for every run (0: none): graph-check's per-lifetime fill.
  std::uint32_t lifetime_fill = 0;
  /// LocalResolver's, for every run: what it answers for a shared product the store does not hold (empty: publish), and
  /// whether one it publishes has a unit of its own (empty: it has).
  std::function<Answer(const ProductRequest&)> policy;
  std::function<bool(const ProductRequest&)> own_unit;
  /// The store every run asks, with a policy of its own, where products outlive the run that made them; null: a fresh one
  /// a run.
  LocalResolver* store = nullptr;
};
/// Warms the world's pipelines on `device` (null, with `error`, when one cannot be made).
std::optional<Exec> make_exec(gpu::Device& device, bool kernels, std::function<void()> settle, std::string* error);

/// What Pipelines::warm makes of the world on `device` with no base set, as declarations in its order: every pipeline
/// of each implementation that runs on the device's class and whose needs hold, then of each fused form that runs on
/// the class. graph-cost's threaded warming creates them itself, each from its declaration, on a pool of threads.
using PipelineDecl = PipelineDesc;
std::vector<PipelineDecl> warm_declarations(const RegistrySnapshot& registry, const gpu::Device& device);
/// The distinct shader modules the declarations name.
std::size_t distinct_modules(const std::vector<PipelineDecl>& decls);
/// A declaration that names a pipeline again: the same module, entries and layout (on compute, the device's one layout;
/// on render, the targets and depth state too) as one earlier in warm_declarations's order. Pipelines::warm makes the two
/// as one where their labels are the same too.
/// `first` and `again` are the ids of the implementations or fused forms that declare it, in that order.
struct RepeatedPipeline {
  std::string first, again, module, entry;
};
std::vector<RepeatedPipeline> repeated_pipelines(const RegistrySnapshot& registry, const gpu::Device& device);

/// A one-dimensional dispatch of `n` records cut into ranges a device takes: each at most `max_groups` groups of
/// `threads` records (the device's DeviceLimits::maxDispatch[0], the entry's threads per group), the first `first`
/// records past the start. Every range but the last fills its groups. Empty when `threads` or `max_groups` is 0.
struct RecordRange {
  std::uint32_t first = 0, count = 0, groups = 0;
};
std::vector<RecordRange> record_ranges(std::uint32_t n, std::uint32_t threads, std::uint32_t max_groups);

class KeepAwake;

struct Run {
  std::string name;
  std::function<BuildResult(const RegistrySnapshot&)> build;
  std::vector<std::pair<std::string, std::uint64_t>> tuning;
  std::uint32_t pick = 0;  // the chooser's pick in every identity group
  /// InstanceContext::only, as the kinds of the nodes whose products the plan stores: no root is made, so none is captured.
  std::vector<std::string> only;
  std::uint32_t width = 128, height = 128;
  bool threads = true;  // a segment's lists on threads of their own
  std::uint32_t shutter_steps = 1;
  bool reuse_scratch = true;
  /// InstanceContext::time_each_dispatch: a timestamp pair around each dispatch (case f, dispatch_timing.h).
  bool time_each_dispatch = false;
  /// InstanceContext::time_each_pass, ::empty_bracket and ::bracket_only (the stamp-free runs, dispatch_timing.h's
  /// run_times).
  bool time_each_pass = false;
  bool empty_bracket = false;
  /// Calibration: add the hand-over and empty controls and submit each unit behind the filler.
  const KeepAwake* awake = nullptr;
  std::function<bool(const Work&)> bracket_only;
  /// InstanceContext::count_dispatches, with its counts kept per unit and per pass in `recorded` (resized and filled
  /// before `waited` runs; 0 where a pass was not counted) where it is set.
  bool count_dispatches = false;
  std::shared_ptr<std::vector<std::vector<std::uint32_t>>> recorded;
  /// Inspect the actual cuts without recording, submitting, or disturbing the next timed execution.
  std::function<void(const Instance&)> inspect_only;
  /// Called for each unit after the wait on its last submission, before its recording is let go: where case (f) reads
  /// its timestamps (dispatch_times, run_times).
  std::function<void(const gpu::Device&, const Instance&, std::uint32_t unit, const gpu::Recording&)> waited;
};

struct Capture {
  RootKind kind = RootKind::Output;
  std::string node;  // the root's node kind
  std::vector<std::uint8_t> bytes;
};

/// A run of regional nodes as a unit took it (instance.h's RunSite, L8), with what its passes cover.
struct RunFigure {
  std::uint32_t unit = 0;  // its unit's index
  bool producer = false;   // in a Producer unit (a product published in mid-run)
  std::uint32_t stages = 0, width = 0, height = 0, band_rows = 0, bands = 0;
  std::vector<std::string> kinds;            // per stage: its node's kind (a fused stage: its last link's)
  std::vector<std::uint32_t> reaches, lags;  // per stage
  std::vector<std::uint32_t> cut_rows;       // per stage: the time rule's most rows a dispatch (RunSite::cut_rows)
  bool alone = false;                        // a run of one node, cut by the time rule (RunSite::kAlone)
  /// Per stage, in emission order: each pass's band and rectangle, as the unit handed it (PassSite::band, ::region).
  struct Rect {
    std::uint32_t band = 0, x = 0, y = 0, width = 0, height = 0;
  };
  std::vector<std::vector<Rect>> rects;
  std::uint32_t passes = 0;  // its passes, every band and stage
  /// Per stage: the rectangles' summed area, each row of each stage once when the schedule computes nothing twice.
  std::vector<std::uint64_t> covered;
  /// The products it keeps in run order (RunSite::order): how many, their full-size bytes, and what a ring of each
  /// would hold: the most rows live at once over the bands as emitted, from the earliest row the reading stage still
  /// needs (its next rectangle less its reach) to the last row the writing stage has written, the last band's flush
  /// included.
  std::uint32_t elided = 0;
  std::uint64_t elided_bytes = 0, ring_bytes = 0;
};

/// A node's passes as `timed` brackets them (a Timestamp before and after; a run's stages together), with the GPU
/// interval the two timestamps give and the estimates its passes declare (exec.h, Cost): graph-check's comparison of
/// measured time with the bound's estimates.
struct TimedNode {
  std::uint32_t unit = 0;
  std::string label;            // its first pass's label
  std::uint32_t passes = 0;     // its Work passes between the timestamps
  std::uint32_t estimated = 0;  // of those, the ones that declare an estimate
  std::uint64_t estimate_ps = 0;  // their estimates, summed
  std::optional<std::uint64_t> measured_ns;  // the interval, where the device gave both timestamps
};

struct Outcome {
  std::string error;              // empty when the run planned, instantiated, recorded and completed
  /// Where the instance was refused: its type (Instantiated::refusal), and the kind of the plan node it names ("" for
  /// none).
  std::optional<Refusal> refusal;
  std::string refused_kind;
  std::vector<Capture> captures;  // per Output and Ids root, in the plan's root order
  std::vector<std::string> chains;          // the fused forms the instance took
  std::vector<std::string> implementations;  // per work: its implementation (or fused form)
  std::vector<std::string> kinds;            // per work: its node's kind ("" for a fused form)
  std::vector<std::string> passes;          // the frame unit's pass labels
  std::uint32_t units = 0, lists = 0, segments = 0, no_address = 0;  // no_address: passes flagged kPassNoAddress
  std::uint32_t own_byte_slots = 0;  // physical frame-unit private byte slots
  std::uint32_t own_textures = 0;  // physical frame-unit texture slots private to implementations
  std::uint64_t errors = 0;       // backend errors counted on the device during the run
  /// The rounds its admissions and placements waited for room, LoansEnd redos included (frame_admit.h): a timed figure
  /// that spans one (gpu_span_ns) is no measurement when this is nonzero (take.h).
  std::uint64_t room_waits = 0;
  std::vector<RunFigure> runs;    // every unit's runs, in unit order
  std::uint32_t time_cuts = 0;    // every unit's passes the time rule cuts (a PassCut whose most is below its extent)
  std::vector<TimedNode> timed;   // with tuning `timed`: every bracket of every unit, in pass order
  /// Wall time of the record_list calls, per segment from the first list's start to the last list's end, summed over
  /// segments and units (CPU record time; with `threads`, a segment's lists overlap).
  double record_ms = 0;
  /// GPU time: every submitted segment's measured interval (Completion::gpuStartNs to gpuEndNs), summed over every
  /// unit; and the elapsed span from the first segment's start to the last one's end, which between two units includes
  /// the runner's own work (the wait, the next unit's admission, preparation and recording). Both are zero unless the
  /// device was opened with DeviceOptions::submissionTiming; `segments_timed` of `segments_run` carried an interval.
  std::uint64_t gpu_ns = 0, gpu_span_ns = 0;
  std::uint32_t segments_run = 0, segments_timed = 0;
  std::uint64_t all_passes = 0;  // every unit's passes (`passes` holds the frame unit's labels alone)
  /// modelled_dependencies over every unit's graph.
  std::uint64_t dependencies = 0;
  /// The bytes of the first root of `kind` on a node of kind `node` (any node when empty), or null.
  const std::vector<std::uint8_t>* find(RootKind kind, const std::string& node = {}) const;
  std::size_t count(const std::string& pass_part) const;  // frame-unit passes whose label contains it
  /// Of those, the fills (InstanceContext::lifetime_fill) whose slot's label contains `slot_part`.
  std::size_t fills(const std::string& slot_part) const;
  bool uses(const std::string& implementation) const;
};
/// The rounds of `waits` that a take counts against its sample on `d` (take.h): all of them where the device runs without
/// validation. Where it validates, no time is judged and a wait changes no result, so a wait fails nothing; the
/// room-waits line still tells of it (graph_open.h).
inline std::uint64_t timed_waits(const gpu::Device& d, std::uint64_t waits) {
  return d.validationState().on() ? 0 : waits;
}

Outcome execute(const Exec& exec, const Run& run);

/// The passes of `g` that open with a dependency, as this harness models gpu.h's rules (not read from the backend,
/// whose derivation is internal to cpp/gpu): one merged dependency per pass, opened when a use meets an obligation on
/// its slot (a read: a write not yet ordered before it; a write: any earlier write or read not yet ordered), and
/// clearing the obligations of the slots the pass names; a shared-derived slot read here meets its producer's write at
/// its first use. One shader stage, so a write ordered before one reader is visible to every later one. Metal's
/// per-encoder first use and the stages' masks are not modelled: an estimate of the derived count, for comparing
/// lowerings of one graph.
std::uint64_t modelled_dependencies(const gpu::PassGraph& g);

/// Words that differ between two captures (their whole length when the sizes differ).
std::uint64_t differing(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b);
const float* floats(const std::vector<std::uint8_t>& b);
const std::uint32_t* words(const std::vector<std::uint8_t>& b);

}  // namespace palladion::graph::check
