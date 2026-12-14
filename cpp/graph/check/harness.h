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

namespace palladion::graph::check {

/// What every run reads: the g.* kinds registered on a builder and frozen, once per process.
std::shared_ptr<const RegistrySnapshot> world();

/// One device and its warmed pipelines (Pipelines::warm, an Owner's call before any frame).
struct Exec {
  gpu::Device* device = nullptr;
  std::shared_ptr<const Pipelines> pipelines;
  /// The trace device's: completes every pending submission (the test plays the GPU). Empty on a GPU: the runner waits.
  std::function<void()> settle;
  /// Off forces separate slots for every run, including the shutter extension (poison control).
  bool reuse_scratch = true;
  bool kernels = false;  // the device runs kernels, so the bytes mean something
  /// The snapshot `pipelines` was warmed from, which the runs are planned against; null: world(). graph-cost's warming
  /// arms set their salted copy of the world (salt.h).
  std::shared_ptr<const RegistrySnapshot> registry;
};
/// Warms the world's pipelines on `device` (null, with `error`, when one cannot be made).
std::optional<Exec> make_exec(gpu::Device& device, bool kernels, std::function<void()> settle, std::string* error);

/// What Pipelines::warm makes of the world on `device` with no base set, as declarations in its order: every pipeline
/// of each implementation that runs on the device's class and whose needs hold, then of each fused form that runs on
/// the class. graph-cost's threaded warming creates them itself, each from its declaration, on a pool of threads.
using PipelineDecl = std::variant<gpu::ComputePipelineDesc, gpu::RenderPipelineDesc>;
std::vector<PipelineDecl> warm_declarations(const RegistrySnapshot& registry, const gpu::Device& device);
/// The distinct shader modules the declarations name.
std::size_t distinct_modules(const std::vector<PipelineDecl>& decls);
/// A declaration that names a pipeline again: the same module, entries and layout (on compute, the device's one layout;
/// on render, the targets and depth state too) as one earlier in warm_declarations's order. A device makes it a second
/// time, and Vulkan's application cache finds the first, so a process whose cache directory was empty still counts a hit
/// for each. `first` and `again` are the ids of the implementations or fused forms that declare it, in that order.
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

struct Run {
  std::string name;
  std::function<BuildResult(const RegistrySnapshot&)> build;
  std::vector<std::pair<std::string, std::uint64_t>> tuning;
  std::uint32_t pick = 0;  // the chooser's pick in every identity group
  std::uint32_t width = 128, height = 128;
  bool threads = true;  // a segment's lists on threads of their own
  std::uint32_t shutter_steps = 1;
  bool reuse_scratch = true;
};

struct Capture {
  RootKind kind = RootKind::Output;
  std::string node;  // the root's node kind
  std::vector<std::uint8_t> bytes;
};

struct Outcome {
  std::string error;              // empty when the run planned, instantiated, recorded and completed
  std::vector<Capture> captures;  // per Output and Ids root, in the plan's root order
  std::vector<std::string> chains;          // the fused forms the instance took
  std::vector<std::string> implementations;  // per work: its implementation (or fused form)
  std::vector<std::string> kinds;            // per work: its node's kind ("" for a fused form)
  std::vector<std::string> passes;          // the frame unit's pass labels
  std::uint32_t units = 0, lists = 0, segments = 0, no_address = 0;  // no_address: passes flagged kPassNoAddress
  std::uint32_t own_byte_slots = 0;  // physical frame-unit private byte slots
  std::uint32_t own_textures = 0;  // physical frame-unit texture slots private to implementations
  std::uint64_t errors = 0;       // backend errors counted on the device during the run
  /// The bytes of the first root of `kind` on a node of kind `node` (any node when empty), or null.
  const std::vector<std::uint8_t>* find(RootKind kind, const std::string& node = {}) const;
  std::size_t count(const std::string& pass_part) const;  // frame-unit passes whose label contains it
  bool uses(const std::string& implementation) const;
};

Outcome execute(const Exec& exec, const Run& run);

/// Words that differ between two captures (their whole length when the sizes differ).
std::uint64_t differing(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b);
const float* floats(const std::vector<std::uint8_t>& b);
const std::uint32_t* words(const std::vector<std::uint8_t>& b);

}  // namespace palladion::graph::check
