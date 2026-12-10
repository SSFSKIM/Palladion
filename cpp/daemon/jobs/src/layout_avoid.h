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
// coordinates), so a camera's value, constant, animated or driven by a slider, changes no choice;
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
  std::int64_t close_ns = 0;    // the package closed and the range evaluator made
  std::int64_t choose_ns = 0;   // candidates tried, per node in total
  std::int64_t place_ns = 0;    // place() calls in total
};

/// What a layout sink's inputs read, followed in the frame the sink is measured in (C3 AD4), for
/// the stage's dependency checks: the refusal of a sink that reads the camera, and avoidance's
/// order and trial checks. A sink is a measured item, an avoider's box or a named obstacle's
/// footprint, each over its node's subtree.
///
/// From a node of a sink: its own values (every read in its properties, its tracks' clips and its
/// geometry), and the placement of each ancestor strictly below its frame (the view group for a
/// node below it, else the world: every ancestor); the ancestors from that frame up bring only
/// their Visible and Opacity reads (inherited by the sink). Each node a read targets brings its own
/// values and the ancestors strictly below the read's frame (eval::read_targets, a box read's
/// subtree with each node's point frame), transitively; a node reached only as its own frame
/// brings what makes its points, not its placing values (NodeReach::reached's rule). Per node, as
/// the evaluator's mask is: reaching a node reaches all of its values. A read this cannot follow (a
/// malformed expression or read) is taken as reaching the camera.
///
/// The camera is the view group (Composition.view_group) and every node that holds it. The group
/// counts as reached by any edge; a node that holds it only through a read (never by being an
/// ancestor of a sink's node, whose own placement it is).
class SinkReach {
 public:
  explicit SinkReach(const schema::ScenePackage& pkg);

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
  /// `node` and its descendants.
  std::vector<std::uint32_t> subtree(std::uint32_t node) const;
  /// The expression outputs of item `node`'s layout lengths (basis, width, height), its own and
  /// what a layout pose sets on it.
  std::vector<std::uint32_t> item_lengths(std::uint32_t node) const;
  /// "Path[probe] (node 2, scene.py:12)".
  std::string named(std::uint32_t node) const;
  /// Whether `node` is the view group or one of its ancestors.
  bool holds_camera(std::uint32_t node) const { return node < holds_.size() && holds_[node]; }
  /// Whether a view group exists (only then is there a camera to read).
  bool has_camera() const { return view_ != eval::kWorldFrame; }

  /// The first read of the camera in `r`: its clause ("the scale of Group[view] (node 1), a property
  /// of the camera's view group, through A -> B"), the node read, and whether the property is its
  /// StrokeScale; nothing when `r` reads none.
  struct CameraRead {
    std::string clause;
    std::uint32_t node = kNone;
    bool stroke_scale = false;
  };
  std::optional<CameraRead> camera_read(const Reached& r) const;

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
  std::uint32_t view_ = eval::kWorldFrame;
  std::vector<char> holds_;  // per node: the view group or one of its ancestors
  eval::Graph graph_;  // Composition.expr (its reads are what is followed; no table is evaluated)
};

/// The pass. `avoids`: whether any node states `avoid` (make_index's scan); where none does, the
/// pass checks the poses with no sets alone. False, with the diagnostics, where it refuses; `work`,
/// when given, receives its cost.
bool layout_avoid(ir::PackageBuild& build, ir::Diagnostics& d, bool avoids, AvoidWork* work = nullptr);

/// What the last pass on this thread cost (the stage's call included).
const AvoidWork& last_avoid_work();

}  // namespace palladion::daemon::jobs::layout
