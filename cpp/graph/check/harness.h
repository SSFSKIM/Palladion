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
