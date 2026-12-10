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
// holds it, are refused (LAYOUT_UNSUPPORTED).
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

#include "palladion/ir/build.h"
#include "palladion/ir/diagnostics.h"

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

/// The pass. `avoids`: whether any node states `avoid` (make_index's scan); where none does, the
/// pass checks the poses with no sets alone. False, with the diagnostics, where it refuses; `work`,
/// when given, receives its cost.
bool layout_avoid(ir::PackageBuild& build, ir::Diagnostics& d, bool avoids, AvoidWork* work = nullptr);

/// What the last pass on this thread cost (the stage's call included).
const AvoidWork& last_avoid_work();

}  // namespace palladion::daemon::jobs::layout
