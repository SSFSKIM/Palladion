// The frame program's private half (C12 N1): what an opened scene holds, and the analysis of
// what varies. Reaches the evaluator's prepared state through scene_impl.h (the plan's D1), on
// N1's private include path; no public header of cpp/scene/include/ includes this file.
#pragma once
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/scene/description.h"
#include "palladion/scene/frame_program.h"
#include "scene_impl.h"

namespace palladion::scene::detail {

namespace S = palladion::schema;
using EvalImpl = eval::SceneEvaluator::Impl;
using eval::EvalStep;
using eval::EvaluatedNode;
using eval::EvaluatedScene;

/// A span of Flicks (t0, t1]: a value can differ between instants t0 and t1 only if something
/// changes inside it; or all time.
struct Span {
  std::int64_t t0 = std::numeric_limits<std::int64_t>::min();
  std::int64_t t1 = std::numeric_limits<std::int64_t>::max();
  bool all() const {
    return t0 == std::numeric_limits<std::int64_t>::min() && t1 == std::numeric_limits<std::int64_t>::max();
  }
  /// The span between two instants, in either order (the question is symmetric: D5.4).
  static Span between(std::int64_t a, std::int64_t b) { return a < b ? Span{a, b} : Span{b, a}; }
};

/// The plan's D5: per evaluation step of Impl::order, whether it can vary over a span. It is
/// static_path.cpp's pass with N1's differences: a read is followed by its channel instead of
/// carrying its source's time flag into its reader; a value's own time is its expression's own
/// Time leaf (validate's has_time, a read being a leaf); a clip's class is N1's (a ProgressClip
/// constant over its run when progress_clip_varies is false on those own-time facts, every other
/// clip moving: D3); anything unrecognised varies.
class Varies {
 public:
  Varies(const EvalImpl& e, bool every_step);

  /// Scratch for one thread's queries (a worker's): sized once, cleared after each query.
  struct Scratch {
    std::vector<std::uint32_t> properties;  // per node, by PropertyId bit
    std::vector<char> transform, paint;     // per node
    std::vector<char> step;                 // per step of ever(), by its position there
    std::vector<signed char> read;          // per read: -1 not yet known, else 0 or 1
    std::vector<std::uint32_t> touched_reads;
  };
  Scratch scratch() const;

  /// The steps (positions in Impl::order, ascending) that can vary over `span`.
  void steps(Span span, Scratch& scratch, std::vector<std::uint32_t>& out) const;
  bool any(Span span, Scratch& scratch) const;

  /// Those that can vary at some time (over all time).
  const std::vector<std::uint32_t>& ever() const { return ever_; }
  /// Per node: whether some step of it can vary at some time.
  bool node_varies(std::uint32_t node) const { return node_varies_[node] != 0; }
  /// Per step: whether it can vary at some time.
  bool step_ever(std::uint32_t s) const { return ever_flag_[s] != 0; }
  bool every_step() const { return every_step_; }

 private:
  struct Track {  // per Impl::tracks, by N1's clip classes
    std::vector<std::int64_t> bounds;                            // clip starts and ends, sorted, unique
    std::vector<std::pair<std::int64_t, std::int64_t>> moving;  // [start, end) a moving clip runs, merged
  };
  struct ReadDeps {
    bool always = false;                 // a channel N1 has no rule for (D3)
    std::vector<std::uint32_t> steps;    // positions in Impl::order
    std::vector<std::uint32_t> placed;   // nodes whose layout pose or travel the value folds in
  };

  bool clips_vary(const Track& tr, Span span) const;
  bool placement_varies(std::uint32_t node, Span span) const;  // a layout key pose or a travel
  bool own_varies(const EvalStep& step, Span span) const;
  bool read_varies(std::uint32_t r, std::uint32_t at, Span span, Scratch& scratch) const;
  /// Step ever()[slot]: whether it varies over the span, its flags set in `scratch`.
  bool step_varies(std::uint32_t slot, Span span, Scratch& scratch) const;
  /// Whether step s of Impl::order was found varying in this query.
  bool reached(std::uint32_t s, const Scratch& scratch) const;
  void clear(Scratch& scratch) const;

  const EvalImpl& e_;
  bool every_step_ = false;
  std::vector<Track> tracks_;
  std::vector<char> base_time_;      // per node * kPropertyCount: the base value has a Time leaf of its own
  std::vector<char> geometry_time_;  // per node: its geometry's expressions have a Time leaf of their own
  std::vector<ReadDeps> reads_;
  std::vector<std::uint32_t> ever_;
  std::vector<char> ever_flag_;
  std::vector<char> node_varies_;
};

}  // namespace palladion::scene::detail

namespace palladion::scene {

struct OpenedScene::Impl {
  std::vector<std::uint8_t> bytes;  // the package's file, owned (ir::Container is spans over it)
  ir::Container container;
  std::optional<eval::SceneEvaluator> evaluator;
  const detail::EvalImpl* e = nullptr;
  std::unique_ptr<detail::Varies> varies;
  OpenStages stages;
  OpenCounts counts;

  /// The scene at `resident_time`, every step run; its `in_frame` empty. Never written after
  /// open returns (D6): a worker copies it.
  detail::EvaluatedScene resident;
  std::int64_t resident_time = 0;

  // Tier 1's nodes, in node order: a Surface or a card's root (a node may be both), and lights.
  std::vector<std::uint32_t> tier1_nodes;
  std::vector<std::uint32_t> lights;

  // Paint order. With `order_static` (no ZIndex or PaintRank step can vary), every node in the
  // order the snapshot's paint() visits it at any instant, ignoring visibility, each with the
  // index just past its subtree (a hidden node skips its subtree).
  bool order_static = false;
  struct Painted {
    std::uint32_t node = 0, end = 0;
  };
  std::vector<Painted> paint_list;

  /// Per node: its overlay records are made once (none of its steps can ever vary, and nothing
  /// else its records read can: a lattice's view group).
  std::vector<char> record_resident;
  /// A resident node's overlay records: [first, first + count) of `resident_block`, and whether
  /// they read a curve that is not resolved (each frame that draws it is then refused).
  struct NodeRecords {
    std::uint32_t first = 0, count = 0;
    bool unresolved = false;
  };
  std::vector<NodeRecords> node_records;
  std::shared_ptr<const std::vector<Draw2>> resident_block;
  /// Every transform and scene map of the resident block is finite (else each frame checks them).
  bool resident_finite = true;
  /// The whole overlay at every instant, when nothing of it can vary (one step whatever the
  /// shutter steps): with the nodes whose curves it reads unresolved, in paint order.
  std::shared_ptr<const OverlayStep> resident_overlay;
  std::vector<std::uint32_t> resident_overlay_unresolved;
};

}  // namespace palladion::scene
