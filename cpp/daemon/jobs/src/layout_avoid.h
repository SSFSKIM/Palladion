// The layout stage's avoidance pass (C3 V8 M4; package.fbs's Avoid). layout_stage (layout.cpp) calls
// it after the containers' boxes and travels are written. For each node that states `avoid`, in
// node order, it chooses at each key pose (frame 0, and the solved end of each re-choice pose
// declared on the node: a LayoutPose with no sets) the first candidate for which it proves the
// node's actual origin under Z6 clear of every obstacle over the time that choice determines, and
// bakes the choice as LayoutBox rows (frame 0, and each key pose whose choice differs from the one
// before) and a LayoutTravel per governing stretch of a span that moves it (layout_poses.h's rules).
//
// The time a choice determines. With the node's key poses k = 0..K-1 at frames E_k and the spans
// of its re-choice poses, choice k decides the frames whose origin depends on no later choice and on
// this one: [W_k, W_k+1), where W_k is the earliest of E_k and the start of every span that ends at
// or after E_k (W_0 = 0, W_K the scene's end). A frame governed by a span takes that span's key
// pose; any other frame, the latest key pose at or before it. Spans are known before any choice, so
// the choice is greedy in time order and needs no look-ahead; a key pose whose frames are all
// decided by later ones keeps the choice before it.
//
// The proof. Over each piece of that time (a stay at a candidate, or a travel's [start, until)),
// for each obstacle: where both may be visible (RangeEvaluator::visible), the node's box with its
// origin taken as the piece's (a point for a stay, the travel's enclosure over the range) keeps
// at least `clearance` from every box of the obstacle's footprint whose node may be visible, along
// one axis. The node's presence is read with its origin on trial too, so a Visible that reads the
// node's own place sees the candidate; over a range where that read is refused (a value a clip
// takes once may read the node's place), the node is counted as possibly visible. Where it does not
// over a range, the range is halved, down to a sixteenth of a frame, where "not separated" means
// not proven. Nothing unproven is chosen. An obstacle placed by avoidance earlier in node order is
// published to the range evaluator (place) before the next node is tried.
//
// The frame. Boxes, footprints and the clearance are in one frame: the 2D camera's view group's
// coordinates where the node lies below it (package.fbs Composition.view_group; range.h's
// coordinates), so a camera's value, constant or animated, changes no choice;
// frame units elsewhere. A node and an obstacle on the two sides of the group, or an obstacle that
// holds it, are refused (LAYOUT_UNSUPPORTED); so is an avoider whose box, or an obstacle whose
// footprint, reads the camera (SinkReach), on either side of the group.
//
// Refusals: no candidate proven clear (AVOID_NO_CLEAR_CANDIDATE, per candidate the first obstacle
// left unproven with the first and last frames at which it is, said to be in the way, at the frame
// witnessed, where a check at one Flick finds the gap below the clearance beyond rounding (meets()
// states the rule), else not separated at the build's resolution; each found by a search that stops, so the work is bounded by the
// message); what the range evaluator refuses, passed on with its code
// and chain, prefixed by the avoiding node and the obstacle that asked; an avoiding node that is a
// container or an item in a container's flow, an obstacle or a box that depends on a node avoidance
// places later (or on the node itself), and a malformed member. Nothing is baked for any avoiding
// node when one is refused. A package that states no `avoid` walks no node here, makes no
// evaluator and changes nothing.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "palladion/ir/build.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/reads.h"

namespace palladion::daemon::jobs::layout {

/// What one pass cost, for its tests and the performance record.
struct AvoidWork {
  bool evaluator = false;       // a range evaluator was made: the package states `avoid`
  std::uint32_t scanned = 0;    // nodes the pass walked for `avoid` (none where the stage's scan found none)
  std::uint64_t unknown_presence = 0;  // ranges where the node's presence at its trial origin was refused
  std::uint32_t nodes = 0;      // avoiding nodes chosen for
  std::uint64_t candidates = 0; // candidates tried, one per key pose and candidate
  std::uint64_t ranges = 0;     // ranges over which the node's box was tested against obstacles
  std::uint32_t places = 0;     // RangeEvaluator::place calls (one per avoiding node but the last)
  std::uint64_t scenes = 0;     // scene evaluators made (RangeWork::scenes): one at most, whatever `nodes` is
  std::int64_t close_ns = 0;    // the package closed and the range evaluator made
  std::int64_t choose_ns = 0;   // candidates tried, per node in total
  std::int64_t place_ns = 0;    // place() calls in total
};

/// Avoidance's order and trial checks with a view group (C3 V8, c2378d7f's walk, kept as it was):
/// with no view group the pass takes trunk's NodeReach instead, since trunk's two checks treat a
/// framed read differently (its order check, NodeReach::reached, follows a read's target only to
/// below the read's frame; its trial check, NodeReach::chains, to all its ancestors) and a scene with
/// no camera must not be able to tell this head landed. The camera's refusal is SinkReach's.
///
/// What a layout sink's inputs read, followed in the frame the sink is measured in (C3 AD4), for
/// avoidance's order and trial checks. A sink is an avoider's box or a named obstacle's footprint,
/// each over its node's subtree.
///
/// From a node of a sink: its own values (every read in its properties, its tracks' clips and its
/// geometry), and the placement of each ancestor strictly below its frame (the view group for a
/// node below it, else the world: every ancestor); the ancestors from that frame up bring only
/// their Visible and Opacity reads (inherited by the sink). Each node a read targets brings its own
/// values and the ancestors strictly below the read's frame (eval::read_targets, a box read's
/// subtree with each node's point frame), and what a captured outline is made from
/// (eval::outline_targets), transitively; a node reached only as its own frame
/// brings what makes its points, not its placing values (NodeReach::reached's rule). Per node, as
/// the evaluator's mask is: reaching a node reaches all of its values. A read this cannot follow (a
/// malformed expression or read) is marked (Reached::opaque).
class FrameReach {
 public:
  explicit FrameReach(const schema::ScenePackage& pkg);

  static constexpr std::uint32_t kNone = 0xFFFFFFFFu;
  struct Visit {
    std::uint32_t by = kNone;    // the node it was first reached from; kNone for a start
    std::uint32_t read = kNone;  // the read that first reached it, or kNone (a parent edge, a start)
    std::uint32_t frame = eval::kWorldFrame;  // the highest frame it was reached under
    bool by_up = false;  // `by` is an ancestor taken for its inherited values (Reached::up)
    std::uint32_t read_by = kNone;  // the first read edge into it: from, and the read
    std::uint32_t read_at = kNone;
    bool read_by_up = false;
  };
  struct Reached {
    std::unordered_map<std::uint32_t, Visit> value;  // the nodes reached, with how
    std::unordered_map<std::uint32_t, std::uint32_t> up;  // an ancestor reached for its inherited values: from
    bool opaque = false;  // some read could not be followed
    /// From a start to `x`, `x` last, as first reached; empty when it was not.
    std::vector<std::uint32_t> chain(std::uint32_t x) const;
  };
  /// What the nodes of `nodes` reach (each in its frame: frame_of), and the reads in the
  /// expressions whose outputs are `outputs` (a layout length's).
  Reached reach(std::span<const std::uint32_t> nodes, std::span<const std::uint32_t> outputs = {}) const;
  /// The view group for a node strictly below it; the world for any other.
  std::uint32_t frame_of(std::uint32_t node) const;

 private:
  struct Edge {
    eval::ReadTarget at;
    std::uint32_t read = kNone;  // kNone: a read this cannot follow
  };
  // The reads under expression outputs `roots`, each node of the graph walked once per `mark`.
  void edges_of(std::span<const std::uint32_t> roots, std::vector<std::uint32_t>& stamp, std::uint32_t mark,
                std::vector<Edge>& out) const;
  bool higher(std::uint32_t a, std::uint32_t b) const;  // frame a brings more ancestors than b

  const schema::ScenePackage& pkg_;
  std::vector<std::int32_t> parent_;
  std::vector<std::uint32_t> depth_;
  std::vector<std::vector<std::uint32_t>> children_;
  std::vector<std::uint32_t> placed_;   // eval::point_frames
  std::vector<std::vector<Edge>> own_;      // per node: the reads of its non-placing values and geometry
  std::vector<std::vector<Edge>> place_;    // per node: the reads of its placing values (eval::places)
  std::vector<std::vector<Edge>> inherit_;  // per node: the reads of its Visible and Opacity
  std::vector<std::vector<eval::ReadTarget>> ends_;  // per node: what its captured outlines are made from
  std::uint32_t view_ = eval::kWorldFrame;
  std::vector<char> holds_;  // per node: the view group or one of its ancestors
  eval::Graph graph_;  // Composition.expr (its reads are what is followed; no table is evaluated)
};

/// A layout sink's closure (C3 AD4), for one check alone: the refusal of a sink that reads the
/// camera (avoidance's order and trial checks are FrameReach's, or trunk's). A sink is a measured item (its subtree,
/// or a nested container alone: its children keep their own flow states), an avoider's subtree or
/// a named obstacle's subtree; and every container's own layout lengths (its Flex or Grid Values,
/// its LayoutItem's, and what a layout pose sets on it), whether or not it is an item. Its closure
/// holds those nodes and, for every node in it:
/// - its ancestors: up to, not including, the view group (Composition.view_group) for a node
///   strictly under the group; up to the root for any other;
/// - the target of every read leaf in every expression of the node (its properties' base values and
///   clips, its geometry; its layout lengths only for the sink's own nodes, since every container's
///   are a sink of their own): the node read, a box read's whole subtree, and the group itself
///   where a World or box read composes through it (framed above it); the ends of the outlines it
///   captures (package.fbs OutlineCapture).
/// A package with no reads has nothing to follow. A read or an expression this cannot resolve
/// counts as leaving the group.
///
/// Refused (LAYOUT_UNSUPPORTED, naming the sink and what it reaches): a sink strictly under the
/// group whose closure reaches a node not strictly under it (the group, a node that holds it, or one
/// beside it); a sink outside the group whose closure holds a read whose target is the group or a
/// node that holds it. A sink under the group also inherits the Visible and Opacity of the group and
/// of every node above it: the targets of their reads are held to the same rule (inherited), as
/// the starts of a closure under the group.
///
/// Soundness, a claim to break: for a sink under the group, every value it is computed from,
/// the Visible and Opacity it inherits from the group and the nodes above it included, then belongs
/// to nodes strictly under the group or is an expression of the group's chain whose reads all reach
/// only nodes strictly under the group, none of whose expressions reads anything at or above it; so
/// no value of the camera reaches the sink, whatever the camera. Over-refused by name, as the cut
/// accepts: a box read of the root (the SDK's read of the frame rewritten to a read of the group),
/// and a World read of the root.
class SinkReach {
 public:
  explicit SinkReach(const schema::ScenePackage& pkg);

  static constexpr std::uint32_t kNone = 0xFFFFFFFFu;
  struct Visit {
    std::uint32_t by = kNone;    // the node it was first reached from; kNone for a start
    std::uint32_t read = kNone;  // the read that first reached it; kNone for an ancestor or a start
  };
  struct Closure {
    std::unordered_map<std::uint32_t, Visit> nodes;
    std::vector<std::uint32_t> order;  // as first reached
    std::uint32_t unresolved = kNone;  // a node with a read or expression this cannot resolve
    bool under = false;                // the sink lies strictly under the view group
    // The first read that reached the group or a node that holds it, kept when it is made, apart
    // from `nodes` (where an earlier visit as an ancestor keeps no read): the node, from, the read.
    std::uint32_t held = kNone, held_by = kNone, held_read = kNone;
    /// From a start to `x`, `x` last, as first reached; empty when it was not.
    std::vector<std::uint32_t> chain(std::uint32_t x) const;
  };
  /// The closure of a sink made of `nodes` (strictly under the group, or none of them).
  Closure closure(std::span<const std::uint32_t> nodes) const;
  // From `starts` (visited with `by`), the closure; `own` follows the starts' layout lengths too.
  Closure walk(std::span<const std::pair<std::uint32_t, std::uint32_t>> starts, bool own, std::uint32_t by,
               bool under) const;
  /// The closure of container `node`'s own layout lengths: the targets of their reads, from there
  /// by the same rule (the container's own transform and paint are not among them).
  Closure lengths(std::uint32_t node) const;

  /// The nodes the stage measures for item `node`: itself for a container, its subtree otherwise.
  std::vector<std::uint32_t> measured(std::uint32_t node, bool container) const;
  /// `node` and its descendants.
  std::vector<std::uint32_t> subtree(std::uint32_t node) const;
  /// Whether `node` lies strictly under the view group.
  bool under(std::uint32_t node) const { return node < under_.size() && under_[node]; }
  /// Whether `node` is the view group or one of its ancestors.
  bool holds_camera(std::uint32_t node) const { return node < holds_.size() && holds_[node]; }
  /// Whether a view group exists (only then is there a camera to read).
  bool has_camera() const { return view_ != kNone; }
  /// "Path[probe] (node 2, scene.py:12)".
  std::string named(std::uint32_t node) const;

  /// Why `c` refuses its sink: the clause naming what it reaches ("the stroke_scale of Group[view]
  /// (node 1), the camera's view group, through A -> B"), and whether that is the group's
  /// StrokeScale; nothing when the sink is free of the camera.
  struct CameraRead {
    std::string clause;
    bool stroke_scale = false;
  };
  std::optional<CameraRead> camera_read(const Closure& c) const;
  /// For a sink under the group, the first read of the Visible or Opacity it inherits from the group
  /// and the nodes above it that leaves the group, as camera_read's clause ("the visible or opacity it
  /// inherits from Group[view] (node 1), which reads ..."); nothing otherwise.
  std::optional<CameraRead> inherited_read() const;

 private:
  void targets(std::uint32_t read, std::vector<std::uint32_t>& out, bool& unresolved) const;
  // The reads under expression outputs `roots` (unresolved: an output out of the graph).
  void reads_of(std::span<const std::uint32_t> roots, std::vector<std::uint32_t>& stamp, std::uint32_t mark,
                std::vector<std::uint32_t>& out, bool& unresolved) const;

  const schema::ScenePackage& pkg_;
  std::vector<std::int32_t> parent_;
  std::vector<std::vector<std::uint32_t>> children_;
  std::vector<std::vector<std::uint32_t>> reads_;     // per node: the reads of its expressions
  std::vector<std::vector<std::uint32_t>> layout_;    // per node: those of its layout lengths
  std::vector<std::vector<std::uint32_t>> inherit_;   // per node: those of its Visible and Opacity
  std::vector<std::vector<eval::ReadTarget>> ends_;   // per node: what its captured outlines are made from
  std::vector<char> unresolved_, layout_unresolved_;
  std::vector<char> under_, holds_;
  std::vector<std::uint32_t> placed_;  // eval::point_frames
  std::uint32_t view_ = kNone;
  eval::Graph graph_;
};

/// The pass. `avoids`: whether any node states `avoid` (make_index's scan); where none does, the
/// pass checks the poses with no sets alone. False, with the diagnostics, where it refuses; `work`,
/// when given, receives its cost.
bool layout_avoid(ir::PackageBuild& build, ir::Diagnostics& d, bool avoids, AvoidWork* work = nullptr);

/// What the last pass on this thread cost (the stage's call included).
const AvoidWork& last_avoid_work();

}  // namespace palladion::daemon::jobs::layout
