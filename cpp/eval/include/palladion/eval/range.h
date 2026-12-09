// The range evaluator (C3 V8 M4, AD6): what a property, a box or a footprint can be
// over a whole range of time, for the build's layout stage to prove a placement clear
// between two poses rather than at sampled frames. Owner: C3's V8; it answers for
// agreement with scene.cpp, which defines every value it encloses.
//
// Build stage only: nothing under cpp/render/, and nothing on the frame path, includes
// this header. A render evaluates instants (scene.h).
//
// What an answer means (binding):
//
// - A range is [t0, t1) in Flicks, half-open, and continuous: an answer holds the value
//   scene.cpp computes at every Flick of the range in the state a frame shows there
//   (state 3, captures.h), and, since time and progress enter as intervals of their
//   real values, the value its arithmetic gives at any real instant between. A step at
//   t1 belongs to the next range.
// - It may be larger than the truth, never smaller. What is computed here on endpoints
//   (transforms, a tween's mix, a box) goes through the operation table's interval
//   rules (expr_ops.h), each an enclosure of the f64 operation it mirrors, in the order
//   scene.cpp performs it; time, progress and clip-local seconds are widened outward by
//   one ulp at each end. Expressions go through Program::evaluate(Box) and nothing else.
// - It tightens: where everything that contributes is constant over the range it is the
//   evaluator's value itself (a point), and for continuous tracks its excess shrinks
//   with the range's length.
// - What a clip computes once (the value it starts from, its captures, its held end) is
//   taken as a point, by the same functions the evaluator uses (end_value_of, read),
//   with any read it takes evaluated in the activation-aware state of its instant
//   (SceneEvaluator::evaluate_in; captures.h), never by sampling a Flick before or
//   after.
// - It never guesses: a construct not enclosed is a refusal with a diagnostic naming
//   the node, the construct and the chain of reads that reached it (BAKE_INPUT_UNAVAILABLE
//   for a later stage's output: a Spring, a Morph; RUNTIME_INPUT_IN_BAKED_SINK for a
//   runtime input; LAYOUT_UNSUPPORTED for geometry or content not enclosed yet), never
//   an unbounded or default answer. Every schema enum it reads is switched over in
//   full, and a value it does not know is refused.
//
// Answers are cached by (node, range); place() clears them. Not thread-safe: one
// stage pass asks it.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/expr_ops.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// A box read's six components over a range (reads.h subtree_box: min x, y, z, then
/// max x, y, z, in world coordinates), each the interval of the values that component
/// takes. `empty` when the subtree has no point at any instant: a read gives zeros.
struct SweptBox {
  std::array<Interval, 6> components{};
  bool empty = false;
  bool may_jump = false;  // some contributing value may be discontinuous over the range
  /// The outer box in x and y: every point of the subtree at every instant lies in it.
  std::array<double, 2> min() const { return {components[0].lo, components[1].lo}; }
  std::array<double, 2> max() const { return {components[3].hi, components[4].hi}; }
};

/// A drawn node's footprint over a range, in world x and y: the outer box of its
/// untrimmed control points, inflated by half the largest stroke width it may have.
struct FootprintBox {
  std::uint32_t node = 0;
  std::array<double, 2> min{}, max{};
};

/// Whether a node may be visible at some instant of a range, and whether it is at
/// every instant (its own Visible and every ancestor's; opacity does not count).
struct Presence {
  bool may = false;
  bool always = false;
};

/// A layout pose the stage writes after creation (LayoutBox's frame and origin).
struct PlacedPose {
  std::int64_t frame = 0;
  std::array<double, 2> origin{};
};

class RangeEvaluator {
 public:
  /// On a built package so far (solved, resolved; its layout rows; springs need not be
  /// baked). Checks what every answer relies on: its expressions, reads and read order
  /// (PACKAGE_INVALID, EXPR_READ_CYCLE). Content an answer cannot enclose is refused
  /// when an answer reaches it, not here.
  static std::optional<RangeEvaluator> create(const ir::Container& so_far, ir::Diagnostics& diagnostics);
  RangeEvaluator(RangeEvaluator&&) noexcept;
  RangeEvaluator& operator=(RangeEvaluator&&) noexcept;
  ~RangeEvaluator();

  /// Every value component `component` of `id` on `node` takes over [t0, t1), every
  /// track applied, with the operation table's marks (may_jump, may_be_nan) carried.
  std::optional<Interval> property(std::uint32_t node, schema::PropertyId id, std::uint32_t component,
                                   std::int64_t t0, std::int64_t t1, ir::Diagnostics& diagnostics) const;

  /// The PointsBox of `node`'s subtree over [t0, t1): what a box read of it takes (a
  /// trimmed path's trimmed points). With `origin`, the node's layout origin is that
  /// interval per axis in place of its own (a trial candidate, or a travel's enclosure).
  /// Refused where a value may be NaN or a point may leave the finite range.
  std::optional<SweptBox> box(std::uint32_t node, std::int64_t t0, std::int64_t t1, ir::Diagnostics& diagnostics,
                              const std::array<Interval, 2>* origin = nullptr) const;

  /// What `node`'s subtree may draw over [t0, t1), as one box per drawn node: an
  /// obstacle's footprint. A path counts by its untrimmed points (the caller's proxy for
  /// what it draws), whole: per-segment boxes for a path that cannot show a fill wait
  /// for the engine's fill test to be callable here.
  std::optional<std::vector<FootprintBox>> footprint(std::uint32_t node, std::int64_t t0, std::int64_t t1,
                                                     ir::Diagnostics& diagnostics) const;

  /// Whether `node` may be, and is always, visible over [t0, t1), ancestors included.
  std::optional<Presence> visible(std::uint32_t node, std::int64_t t0, std::int64_t t1,
                                  ir::Diagnostics& diagnostics) const;

  /// Layout poses the stage wrote after creation (an avoiding node just placed), so
  /// that later answers include them. A travel (LayoutTravel) joins as another kind of
  /// row when the schema has it. PACKAGE_INVALID for a node out of range or a frame
  /// that already has a pose; a Glyph's placement is its item's and is refused.
  bool place(std::uint32_t node, std::span<const PlacedPose> poses, ir::Diagnostics& diagnostics);

  struct Impl;

 private:
  explicit RangeEvaluator(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::eval
