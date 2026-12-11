// The frame program (C12 N1, the plan's M2): a built package opened once, and workers that
// describe any of its frames (description.h) at a cost that follows what changed since the
// worker's previous frame.
//
// N1 runs the present evaluator's steps (the plan's D1): an opened scene holds the package's
// SceneEvaluator, the analysis of which evaluation steps can vary over any span of time (D5),
// the scene evaluated once at the first instant (the resident scene), and the records of every
// node none of whose steps can ever vary, made once (the resident records). A worker holds one
// EvaluatedScene per shutter step it has needed, copied from the resident scene at first need
// and kept between frames (D6); a frame runs again only the steps that can vary between that
// scene's previous instant and the new one, and writes the records of the nodes that can vary.
//
// Properties other children read (the plan's "Interfaces other children read"): an opened scene
// is immutable once open returns and is safe to share between any number of workers; a worker is
// used by one thread; describe(frame, steps) is a pure function of the opened scene and its two
// arguments, the same bytes whatever any worker did before; a description is immutable and pins
// the opened scene; the opened scene answers whether nothing can vary between two frames;
// EvaluatedScene(t) stays a query on the opened scene's evaluator.
//
// Under ir::self_check() (release ctest, the gate; cpp/ir/include/palladion/ir/self_check.h)
// every description a worker returns is turned back into snapshot bytes and compared with the
// opened scene's own SceneEvaluator::snapshot, its refusal too, and every scene a worker ran
// steps in is compared with the evaluator's full evaluation at its instant (the plan's D4); a
// difference aborts, naming the frame and the node.
#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/scene/description.h"

namespace palladion::scene {

struct OpenOptions {
  /// A value per runtime-input slot; empty takes each slot's default (SceneEvaluator::create).
  std::vector<double> inputs;
  /// Every evaluation step is treated as varying over every span: nothing is resident and every
  /// frame runs every step again. The descriptions are the same bytes (the plan's D5 soundness
  /// property; `--all-modes`' variant).
  bool every_step_varies = false;
};

/// Opening, stage by stage (untimed figures from a steady clock; the plan's D8 table).
struct OpenStages {
  double read_ms = 0;      // the file read (open_file only)
  double verify_ms = 0;    // parse_container(Verify::Full): every resource and the package hash
  double create_ms = 0;    // SceneEvaluator::create
  double analysis_ms = 0;  // what varies (D5)
  double resident_ms = 0;  // the resident evaluation (Impl::evaluate at the first instant)
  double records_ms = 0;   // the paint order, the resident records and the resident overlay
};

/// What an opened scene holds, counted.
struct OpenCounts {
  std::uint32_t nodes = 0;
  std::uint32_t steps = 0;           // evaluation steps (Impl::order)
  std::uint32_t varying_steps = 0;   // those that can vary at some time
  std::uint32_t varying_nodes = 0;   // nodes with such a step
  std::uint32_t resident_draws = 0;  // records made at open
  bool paint_order_static = false;   // no ZIndex or PaintRank can vary
  bool overlay_resident = false;     // the whole overlay is made at open
  std::size_t resident_scene_bytes = 0;
  std::size_t resident_record_bytes = 0;
};

class OpenedScene {
 public:
  /// Opens a built package (or a wire container: it is then verified for structure only) from
  /// its bytes, which the opened scene keeps. Nothing, with the diagnostics, when parsing or
  /// SceneEvaluator::create refuses it (D15).
  static std::shared_ptr<const OpenedScene> open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                                 const OpenOptions& options = {});
  static std::shared_ptr<const OpenedScene> open_file(const std::filesystem::path& path, ir::Diagnostics& diagnostics,
                                                      const OpenOptions& options = {});
  ~OpenedScene();
  OpenedScene(const OpenedScene&) = delete;
  OpenedScene& operator=(const OpenedScene&) = delete;

  const eval::SceneEvaluator& evaluator() const;
  /// The scene's length in frames (SceneEvaluator::duration).
  std::int64_t duration() const;
  const ir::Hash& package_hash() const;
  const OpenStages& stages() const;
  const OpenCounts& counts() const;

  /// Whether frames `a` and `b` under `shutter_steps` have the same description because nothing
  /// the frame program evaluates can vary from the first shutter step of the earlier to the last
  /// of the later (a run of identical frames found without describing them). False when a frame
  /// is out of range or shutter_steps is 0.
  bool holds_between(std::int64_t a, std::int64_t b, std::uint32_t shutter_steps) const;

  struct Impl;
  const Impl& impl() const { return *impl_; }

 private:
  OpenedScene();
  std::unique_ptr<Impl> impl_;
};

/// What a worker did, counted since it was made.
struct WorkerCounts {
  std::uint64_t frames = 0;
  std::uint64_t scene_copies = 0;  // copies of the resident scene (one per shutter-step scene first needed)
  std::uint64_t steps_run = 0;     // evaluation steps run
  std::uint64_t records_made = 0;  // Draw2 records written for nodes that can vary
};

class Worker {
 public:
  explicit Worker(std::shared_ptr<const OpenedScene> scene);
  ~Worker();
  Worker(Worker&&) noexcept;
  Worker& operator=(Worker&&) noexcept;

  /// The description of `frame` under the preset's `shutter_steps`, or nothing with the
  /// diagnostics SceneEvaluator::snapshot gives for the frame (D15): SNAPSHOT_INVALID for a frame
  /// out of range or zero steps, PLOT_UNRESOLVED, SNAPSHOT_INVALID for a transform that is not
  /// finite.
  std::shared_ptr<const FrameDescription> describe(std::int64_t frame, std::uint32_t shutter_steps,
                                                   ir::Diagnostics& diagnostics);

  const WorkerCounts& counts() const;
  /// The bytes of the worker's state: its scenes (nodes, reads, framed products, and the paths it
  /// holds that the resident scene does not), and its scratch.
  std::size_t state_bytes() const;

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace palladion::scene
