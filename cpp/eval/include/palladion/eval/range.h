// The range evaluator (C3 V8 M4, AD6): what a property, a box or a footprint can be
// over a whole range of time, for the build's layout stage to prove a placement clear
// between two poses rather than at sampled frames. Owner: C3's V8; it answers for
// agreement with scene.cpp, which defines every value it encloses.
//
// It works out no frame: a render evaluates instants (scene.h). What asks it besides the build is over.h, about spans of many
// frames, and lint.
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
//   taken as a point: the evaluator's own (SceneEvaluator::clip_memo), the value frames
//   use, never sampled at a Flick before or after; and only once what it depends on,
//   in the state of its instant (captures.h), has passed the refusals a range over it
//   would make, and reaches no Spring or Morph without its bake (clip_memo refuses it).
// - It never guesses: a construct not enclosed is a refusal with a diagnostic naming
//   the node, the construct and the chain of reads that reached it (BAKE_INPUT_UNAVAILABLE
//   for a later stage's output: a Spring and a StepClip without their bakes, a Morph; LAYOUT_UNSUPPORTED for geometry or
//   content not enclosed yet), never
//   an unbounded or default answer. Every schema enum it reads is switched over in
//   full, and a value it does not know is refused.
//
// Coordinates (binding): a box or footprint of a node strictly below the 2D camera's view
// group (package.fbs Composition.view_group) is answered in the group's coordinates, the
// local transforms below the group composed as scene.cpp's relative() composes them, so that
// no answer for camera content depends on the camera's value (constant or animated);
// of any other node, in world coordinates. A read keeps what playback
// answers: a World or box read in a frame (Read.frame: the node or an ancestor) is the
// product of the locals below that frame, and an unframed one is in world coordinates
// (validation refuses an unframed read of camera content). Avoid.clearance is a length in the frame its answers share:
// the group's units under the group, frame units elsewhere.
//
// Limits of the enclosure (accepted at the edge of f64 and f32): a function curve whose
// expression loses precision near 2^53 is sampled here coarser than playback may draw it,
// so what only finer chords show is missed; a trim on a segment with coordinates from
// 2^54 on is subdivided in f64 outside the segment's hull; and the snapshot's narrowing
// to f32 is not enclosed: at any magnitude a drawn coordinate may lie up to one f32 ulp
// of it outside the f64 enclosure (near 1, a translation of 1 + 3 * 2^-25 is drawn at
// 1 + 2^-23), which grows with the coordinate and passes a frame unit near 2^25.
//
// Answers are cached by (node, range); place() forgets those of the nodes the placed
// one may change, and a trial origin keeps its own. Not thread-safe: one stage pass
// asks it.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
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
/// max x, y, z, in the answer's coordinates: the header's), each the interval of the values that component
/// takes. `empty` when the subtree has no point at any instant: a read gives zeros.
struct SweptBox {
  std::array<Interval, 6> components{};
  bool empty = false;
  bool may_jump = false;  // some contributing value may be discontinuous over the range
  /// The outer box in x and y: every point of the subtree at every instant lies in it.
  std::array<double, 2> min() const { return {components[0].lo, components[1].lo}; }
  std::array<double, 2> max() const { return {components[3].hi, components[4].hi}; }
};

/// A box of what a drawn node may cover over a range, in x and y of the answer's
/// coordinates (the header's): its whole outer box where a fill may show, otherwise one
/// per segment of its path (the hull of the segment's control points) or per run of a
/// sampled curve's chords; inflated by half the width its stroke is drawn at (its
/// StrokeWidth times the StrokeScale inherited down the tree, scene.h stroke_width; below
/// the view group, from below the group, footprint()) where a stroke may draw. `may_jump` when a value it is made
/// of, or one that decides whether it exists (an opacity, a fill or stroke test's
/// input), may be discontinuous over the range.
struct FootprintBox {
  std::uint32_t node = 0;
  std::array<double, 2> min{}, max{};
  bool may_jump = false;
};

/// Whether a node may be visible at some instant of a range, and whether it is at
/// every instant (its own Visible and every ancestor's, taken together on the pieces
/// between the steps of their tracks; opacity does not count). `may_jump` when its
/// visibility may change inside the range; `may_be_nan` when a Visible it is taken
/// from may be NaN (which is not 0, so it counts as shown).
struct Presence {
  bool may = false;
  bool always = false;
  bool may_jump = false;
  bool may_be_nan = false;
};

/// A layout pose the stage writes after creation (LayoutBox's frame and origin).
struct PlacedPose {
  std::int64_t frame = 0;
  std::array<double, 2> origin{};
};

/// What answers have cost so far, for tests and the performance record.
struct RangeWork {
  /// Calls of the computations of what a clip takes once (its start, captures, end),
  /// cache hits included: on warm queries, constant per clip a query reaches.
  std::uint64_t memo_calls = 0;
  /// Read-free clips' ends computed here, without the scene evaluator.
  std::uint64_t own_ends = 0;
  /// Clip boundaries a range was cut at, summed over every cut (a property's pieces,
  /// presence's): what lies inside the range asked, not the track's whole length.
  std::uint64_t boundaries = 0;
  /// Whole evaluated frames held now (a trimmed path's points are kept per node): 0 or 1.
  std::uint64_t frames_held = 0;
  /// Scene evaluators made (each prepares the whole package): one at most, however many
  /// nodes are placed, and none while no value at an instant is needed.
  std::uint64_t scenes = 0;
  /// Nodes whose reach sets are held (one per node tried at a trial origin; place()
  /// keeps none of its own).
  std::uint64_t reach_sets_held = 0;
};

/// A layout travel the stage writes after creation (LayoutTravel's fields): over
/// frames [start, until) the node's origin is from + (to - from) * rate(p), p the
/// progress from frame start to frame end; `rate` an expression node of the package
/// (Param 0 = p) or 0xFFFFFFFF for linear.
struct PlacedTravel {
  std::int64_t start = 0, end = 0, until = 0;
  std::array<double, 2> from{}, to{};
  std::uint32_t rate = 0xFFFFFFFFu;
};

class RangeEvaluator {
 public:
  /// On a built package so far (solved, resolved; its layout rows; springs need not be
  /// baked). Checks what every answer relies on: its expressions, reads and read order
  /// (PACKAGE_INVALID, EXPR_READ_CYCLE). Content an answer cannot enclose is refused
  /// when an answer reaches it, not here. `so_far` must hold the package's resources
  /// (a Sampled expression's table is bound from them, as SceneEvaluator::create
  /// binds it) and must outlive the evaluator.
  static std::optional<RangeEvaluator> create(const ir::Container& so_far, ir::Diagnostics& diagnostics);
  RangeEvaluator(RangeEvaluator&&) noexcept;
  RangeEvaluator& operator=(RangeEvaluator&&) noexcept;
  ~RangeEvaluator();

  /// Every value component `component` of `id` on `node` takes over [t0, t1), every
  /// track applied, with the operation table's marks (may_jump, may_be_nan) carried.
  std::optional<Interval> property(std::uint32_t node, schema::PropertyId id, std::uint32_t component,
                                   std::int64_t t0, std::int64_t t1, ir::Diagnostics& diagnostics) const;

  /// The matrix that places `node` in what holds it, `from`, or in the world where that is 0xFFFFFFFF, over [t0, t1): of
  /// each number the values it takes (scene.h Mat4).
  std::optional<std::array<Interval, 16>> placed(std::uint32_t node, std::uint32_t from, std::int64_t t0, std::int64_t t1,
                                                 ir::Diagnostics& diagnostics) const;

  /// The PointsBox of `node`'s subtree over [t0, t1): what a box read of it takes (a
  /// trimmed path's trimmed points), in the header's coordinates (the view group's for a
  /// node below it, what a box read framed on the group takes). With `origin`, the node's layout origin is that
  /// interval per axis in place of its own (a trial candidate, or a travel's enclosure),
  /// for every value the answer reaches: a read of the node's world or box, in its
  /// subtree or anywhere the subtree reads, sees the trial too; a value a clip takes
  /// once that may read it is refused (no scene holds a trial). Refused where a value
  /// may be NaN or a point may leave the finite range. ExprPath points are enclosed
  /// separately before taking minima and maxima; for a trim or dash the source points
  /// as well as the cut must hold over the range to use the evaluator's own cut.
  std::optional<SweptBox> box(std::uint32_t node, std::int64_t t0, std::int64_t t1, ir::Diagnostics& diagnostics,
                              const std::array<Interval, 2>* origin = nullptr) const;

  /// What `node`'s subtree may draw over [t0, t1): an obstacle's footprint, as
  /// FootprintBoxes. A path counts by its untrimmed points (a trimmed or dashed piece
  /// lies in the hull of the segment it is cut from), including an ExprPath whose
  /// coordinates are enclosed over time and live reads; the snapshot's draw tests
  /// (scene.h opacity_shows, fill_shows, stroke_shows), applied to upper bounds, decide
  /// whether a node, its fill and its stroke may draw, the stroke test asked of the width
  /// the stroke is drawn at (scene.h stroke_width: StrokeWidth times the inherited
  /// StrokeScale). A function curve of its parameter alone counts by chords sampled here,
  /// inflated by both sampling tolerances. A box is inflated by half that drawn width (in
  /// the answer's units), the proxy for what a stroke covers. Never smaller than what is
  /// drawn, within the frame tolerance on screen for a function curve.
  ///
  /// Below the view group, in the group's units: the stroke is StrokeWidth times the
  /// StrokeScale strictly below the group, which is what is drawn where the group's own
  /// StrokeScale is its magnification by the package's structure (its own Scale's x read
  /// live, or the abs of it, with x and y one expression; its ancestors adding nothing; neither
  /// it nor an ancestor a Glyph, whose transform takes in its typeset item's); where that
  /// structure is not there and a stroke may draw, LAYOUT_UNSUPPORTED names the group, what
  /// failed and the remedy. A stroke counts as drawn wherever that width may be other than 0
  /// (the group's factor may carry it past f32's rounding to 0).
  ///
  /// A named limit of the width below the view group: StrokeWidth times the StrokeScales below
  /// the group is taken in playback's order without the camera's factor, so a partial product
  /// that underflows to 0 or overflows there (factors near 2^-537 apart, say), where playback's,
  /// which starts with the camera's factor, stays finite and other than 0, is taken as no stroke
  /// (a footprint without its reach) or refused as not finite.
  ///
  /// Named limits, which the caller's clearance margin stands in front of:
  /// - sized from the path's style (Path2D join, cap, miter_limit): a Miter join's tip
  ///   reaches up to miter_limit half widths from its corner (the authored limit, which
  ///   the snapshot copies: 4 by default, 10 in Manim's theme); a Square cap's corner up
  ///   to sqrt(2) half widths along an axis (at 45 degrees); Round and Bevel joins and
  ///   Butt and Round caps stay within the half width;
  /// - a function curve below the view group: its chords and their slack are those the
  ///   camera at the identity would draw, so they enclose the curve as authored; playback
  ///   samples it to the frame tolerance on screen (2^-16 of the frame's height, per octave
  ///   of its drawn stretch), so what is drawn under another camera may depart from the true
  ///   curve by up to that on screen (1.5 tolerances, divided by the zoom in the group's
  ///   units). There is no floor on the camera's zoom.
  std::optional<std::vector<FootprintBox>> footprint(std::uint32_t node, std::int64_t t0, std::int64_t t1,
                                                     ir::Diagnostics& diagnostics) const;

  /// Whether `node` may be, and is always, visible over [t0, t1), ancestors included.
  /// With `origin`, the node's layout origin is that interval per axis, as for box():
  /// a Visible that reads the node's world or box sees the trial, and a value a clip
  /// takes once that may read it is refused.
  std::optional<Presence> visible(std::uint32_t node, std::int64_t t0, std::int64_t t1,
                                  ir::Diagnostics& diagnostics,
                                  const std::array<Interval, 2>* origin = nullptr) const;

  /// Layout poses and travels the stage wrote after creation (an avoiding node just
  /// placed), so that later answers are those of a package with the same rows baked,
  /// the values clips take once included. All or nothing: PACKAGE_INVALID, and no row
  /// placed, for a node out of range, an origin that is not finite, a frame that
  /// already has a pose (in the package or the batch), the view group or a node that holds
  /// it, a package whose bytes do not match its hashes, a travel whose frames are out of
  /// order, that overlaps another of the node's or whose rate reads; a Glyph's
  /// placement is its item's and is refused.
  /// Answers of nodes the placed node's origin cannot change stay cached, and the scene
  /// evaluator, once made, takes the rows in place (RangeWork::scenes).
  bool place(std::uint32_t node, std::span<const PlacedPose> poses, ir::Diagnostics& diagnostics,
             std::span<const PlacedTravel> travels = {});

  RangeWork work() const;

  /// Answers are kept by node and span, for as long as this lives. Whoever asks of one span after another, as a film goes on,
  /// lets them go where more than `most` are kept: what they rest on, clips' starts and ends, stays.
  void let_go(std::size_t most);

  struct Impl;

 private:
  friend struct RangeProbe;  // range_test.cpp's seam onto held ends (range.cpp), not an interface
  explicit RangeEvaluator(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::eval
