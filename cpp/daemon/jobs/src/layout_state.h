// The plan of a scene's layout from its declared poses (C3 Z6): the package's containers and their
// items, the declared poses and their ends, and the states that follow from them in the order of
// time (the state before any pose; at each end the counterfactual of each pose of that end with a
// span, then the state that end makes real), each with its roots and their scales; and, once the
// trees are solved, the travels the spans bake and what they warn of. The layout stage
// (layout.cpp) composes and solves the trees of these states; layout_poses.h holds the rules they
// follow. Diagnostics are given as the stage gives them, in its order.
//
// `Index`, `Poses` and `States` borrow the package view they were made from (its node vector, its
// poses' tables, a grid's tracks): they live no longer than that view, so no longer than the
// stage's last read of it before build.object() invalidates it.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/time.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"
#include "layout_css.h"
#include "layout_items.h"
#include "layout_poses.h"

namespace palladion::daemon::jobs::layout {

/// The typesetting interface's range for a scale (PLD_TS_NODE_SCALE), which bounds the product of
/// nested containers' scales.
inline constexpr double kMinScale = 1.0 / 65536, kMaxScale = 65536;

/// The stage's rule that a refusal or warning about one thing of one node is given once, whichever
/// state meets it.
struct Said {
  std::set<std::pair<std::uint32_t, std::string>> said;
  bool once(std::uint32_t node, std::string what) { return said.emplace(node, std::move(what)).second; }
};

/// The package's layout containers and their items (the children of containers), by node.
struct Index {
  const flatbuffers::Vector<flatbuffers::Offset<schema::Node>>* nodes = nullptr;
  std::vector<int> container_of;  // index into the containers
  std::vector<std::uint32_t> container_nodes;
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<int> item_of;  // index into the items: the children of containers
  std::vector<std::uint32_t> item_nodes;
  std::uint32_t count() const { return nodes->size(); }
  int parent_of(std::uint32_t i) const { return nodes->Get(i)->parent(); }
};

/// The package's index; none where it has no container (nothing to lay out). `avoids`, when given,
/// receives whether any node states `avoid`, from the same scan.
std::optional<Index> make_index(const schema::ScenePackage& pkg, bool* avoids = nullptr);

/// A declared pose of a container (Composition.layout_poses), with its solved interval.
struct Pose {
  std::uint32_t index = 0;  // in Composition.layout_poses
  std::uint32_t node = 0;  // layout_poses::pose_node
  std::int64_t start = 0, end = 0;
  std::uint32_t rate = layout_poses::kLinear;
  const schema::LayoutPose* table = nullptr;
  bool spanned() const { return start < end; }
};

/// The declared poses, their distinct solved ends ascending, and the poses of each end in the
/// vector's order.
struct Poses {
  const schema::ScenePackage* pkg = nullptr;
  std::vector<Pose> poses;
  // The declared poses' solved ends only, ascending and distinct: not every key frame of the
  // layout (a swept length's changes and frame 0 are key poses too, and are not here).
  std::vector<std::int64_t> ends;
  std::vector<std::vector<std::uint32_t>> by_end;
  /// A pose as a message names it.
  std::string name(std::uint32_t k) const;
  /// A diagnostic about `node`, located at pose k.
  ir::Diagnostic& at(ir::Diagnostics& d, std::uint32_t k, const ir::DiagnosticCode& code, std::uint32_t node,
                     std::string message) const;
};

/// The package's declared poses of containers at their solved intervals. A pose with no sets on a
/// node that is no flex or grid container is a re-choice of a node that states `avoid`
/// (package.fbs's LayoutPose), the avoidance pass's (layout_avoid.h), and is not read here; one on
/// a container is read as any pose, and changes nothing (with a span, LAYOUT_SPAN_MOVES_NOTHING).
Poses read_poses(const schema::ScenePackage& pkg);

/// The tie rule: at one end a member of a node is assigned by at most one pose. Each tie is refused
/// (LAYOUT_POSE_CONFLICT, naming both poses and the member); false where any is.
bool refuse_ties(const schema::ScenePackage& pkg, const Poses& poses, ir::Diagnostics& d);

/// A size of the layout, checked finite and not negative at every key pose.
struct Size {
  Input in;
  std::uint32_t node;
  const char* member;
};

/// One state of the layout: every container's members and every item's, with the declared poses
/// applied that are in force from one pose's end to the next (a real state), or with one pose of
/// an end left unapplied (its counterfactual, never on screen). Containers are indexed as
/// `container_of`, items (children of containers) as `item_of`.
struct Layout {
  bool real = true;
  std::vector<Container> containers;
  std::vector<std::vector<std::uint32_t>> flow;  // a container's items in the flow, in its order
  std::vector<bool> nested;                      // a container in its parent's flow
  std::vector<bool> departed;                    // out of its parent's flow, and in it at an earlier pose
  std::vector<double> product;                   // the scale of a container's own coordinates in its tree
  std::vector<std::uint32_t> roots;              // containers no container's flow holds, node order
  std::vector<Member> member;
  std::vector<int> width_pose;                   // the pose that set an item's width, -1 for its own
  std::vector<int> flow_pose;                    // the pose that set an item's in_flow, -1 for its own
  std::vector<Size> sizes;
};

/// The states in the order of time, and what each spanned pose changes.
struct States {
  std::vector<Layout> states;
  std::vector<std::size_t> real;     // real[j]: the state with the poses of the first j ends applied
  std::vector<int> counterfactual;   // per pose: its counterfactual state, -1 for a pose with no span
  // The containers whose layout a pose's sets change: its node and each container it sets (whose
  // place in the flow, and so whose root, may change with it).
  std::vector<std::vector<std::uint32_t>> touched;
  // The swept program's outputs, in slot order, registered as a length is first read in some state
  // (an ExprRef read in several states is one slot), each slot's node and member, and the pose
  // whose set holds it (-1 for the node's own).
  std::vector<std::uint32_t> outputs;
  std::vector<std::pair<std::uint32_t, const char*>> owner;
  std::vector<int> owner_pose;
  bool first_shown = true;  // the state before every pose is on screen: no pose ends at frame 0
  /// A real state is on screen from its end to the next; the one before every pose is not where a
  /// pose ends at frame 0.
  bool shown(const Layout& L) const { return L.real && (&L != &states[0] || first_shown); }
  /// The real state in force at frame f.
  std::size_t real_at(const Poses& poses, std::int64_t f) const;
};

/// Each state's members from the sources the declared poses give (layout_poses.h), in the order of
/// time, into `out`, which is a States made fresh for it (the swept registry and the states are
/// appended to). False where a member is refused (a length that is no Value of time, areas that are not
/// grid-template-areas, an area that names none).
bool plan_states(const schema::ScenePackage& pkg, const Index& index, const Poses& poses, Said& said,
                 ir::Diagnostics& d, States& out);

/// Each state's roots (a container that leaves its parent's flow after it was in it keeps the box
/// and the scale it had there: `departed`, its own width and height unread) and the product of the
/// scales from a root down to each nested container, given each nested container's own `scale` (by
/// node). False where a product leaves the typesetting interface's range for a scale.
bool place_roots(const schema::ScenePackage& pkg, const Index& index, const Poses& poses,
                 std::span<const double> scale, Said& said, ir::Diagnostics& d, States& out);

/// The root of the tree that holds container `node` in state L.
std::uint32_t root_in(const Index& index, const Layout& L, std::uint32_t node);

/// Where a spanned pose's nodes are without it at its end: the origins its counterfactual trees
/// give them, and the nodes with a box at its end in the real trees of the roots that hold the
/// containers it touches (borrowed from the caller).
struct Without {
  std::map<std::uint32_t, std::array<double, 2>> origin;
  std::span<const std::uint32_t> present;
};

/// A pose's Without, asked for once per pose, in pose order, each dropped before the next is asked
/// for.
using WithoutOf = std::function<Without(std::uint32_t pose)>;

/// The travels of the declared spans (Baked.layout_travel) from each node's boxes as written (by
/// node, then frame) and each pose's `without`, each rate evaluated through `graph` on `grid`; and
/// the warnings of spans that move nothing or govern nothing. False where a rate does not compile
/// or a take-over's point is not finite.
bool bake_travels(const Poses& poses, std::uint32_t count,
                  std::span<const std::unique_ptr<schema::LayoutBoxT>> boxes, const WithoutOf& without,
                  const eval::FrameGrid& grid, const std::function<const eval::Graph&()>& graph, Said& said,
                  ir::Diagnostics& d, std::vector<std::unique_ptr<schema::LayoutTravelT>>& out);

}  // namespace palladion::daemon::jobs::layout
