// Declared layout poses and the travel between slots (C3 V8, contract Z6; package.fbs's LayoutPose,
// LayoutSet and LayoutTravel). Pure functions over the package's tables and plain values: the layout
// stage (layout.cpp) reads each state of a container from the sources these give, and writes the
// travels they resolve.
//
// Z6 in short. A declared pose is at the solved end E of its interval; an interval of positive length
// [S, E) is its span, over which each node the pose moves travels to its slot of pose E. A
// container's state at frame f is its tables with every pose of end E <= f applied, in the order of E
// and at one E in Composition.layout_poses' order; at one end a member of a node is assigned by at most
// one pose (`ties`). Overlap is settled per node, among the spans that move
// it (`governing`): at a frame inside several, the one that ends last governs (then the one that
// starts first, then the first declared). So for that node a span that begins inside one ending later
// never governs (it is absorbed), and one that begins inside a span ending earlier takes over at its
// own start, from where the node then is (`travels`).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::daemon::jobs::layout_poses {

inline constexpr std::uint32_t kLinear = 0xFFFFFFFFu;  // LayoutPose.rate's sentinel, as Tween.rate's

/// The node a pose acts on: the one place the stage reads it.
inline std::uint32_t pose_node(const schema::LayoutPose& pose) { return pose.container(); }

/// A member's field id from its generated vtable offset (a Value member is named by its value's id).
constexpr std::uint16_t field(flatbuffers::voffset_t vt) { return std::uint16_t((vt - 4) / 2); }

// ------------------------------------------------------------------ the declared state

/// Where one member of a node is read in a state: the node's own table (its FlexContainer or
/// GridContainer, or its LayoutItem; none where it states no LayoutItem, which reads the defaults)
/// or the state of a set, with the pose that set it (-1: the node's own).
struct Source {
  const flatbuffers::Table* table = nullptr;
  int pose = -1;
};

/// The field ids of FlexContainer, GridContainer and LayoutItem are below this.
inline constexpr std::size_t kFields = 17;

/// A node's members: those of its own container kind, and those of its LayoutItem.
struct NodeSources {
  std::array<Source, kFields> kind;
  std::array<Source, kFields> item;
};
using Sources = std::vector<NodeSources>;

/// Every node's own tables: the state before any pose.
Sources base_sources(const schema::ScenePackage& pkg);

/// Applies one set of pose `pose`: each member its `fields` name is read from its state from now
/// on (a Value member its state holds no value for is absent, as package.fbs's LayoutSet says). The
/// validator has checked the set: its node, its state's kind and its fields.
void apply(Sources& sources, const schema::LayoutSet& set, std::uint32_t pose);

/// A table's member as a source gives it: the source's own, else the defaults.
const schema::FlexContainer& flex(const Source& s);
const schema::GridContainer& grid(const Source& s);
const schema::LayoutItem& item(const Source& s);

/// Two poses of one solved end that assign one member of one node: at one end a member is assigned by at
/// most one pose. With different values the later would hide the earlier for good; with equal ones the
/// change is stated twice, and leaving either pose out changes nothing, so neither would move a node.
struct Tie {
  std::uint32_t first = 0, second = 0;  // indices of Composition.layout_poses, first < second
  std::uint32_t node = 0;
  std::string member;  // "FlexContainer.gap"
  bool equal = false;  // the two values are the same (as written: a Constant's values, an ExprRef's outputs)
};

/// The ties among `poses` (indices of Composition.layout_poses that share one solved end), in pose
/// order, then node, then member.
std::vector<Tie> ties(const schema::ScenePackage& pkg, std::span<const std::uint32_t> poses);

// ------------------------------------------------------------------ spans and travels

/// A declared span that moves the node in question: frames [start, end), start < end. `pose` is its
/// index in Composition.layout_poses (the tie-break and the diagnostics); `rate` an ExprGraph node
/// or kLinear.
struct Span {
  std::int64_t start = 0;
  std::int64_t end = 0;
  std::uint32_t rate = kLinear;
  std::uint32_t pose = 0;
};

/// The stretch [start, until) of frames over which span `span` (an index into the spans given)
/// places the node; until <= that span's end.
struct Governing {
  std::uint32_t span = 0;
  std::int64_t start = 0;
  std::int64_t until = 0;
};

/// Span `span` never governs: `by` governs through all of it.
struct Absorbed {
  std::uint32_t span = 0;
  std::uint32_t by = 0;
};

/// Which span governs when, sorted by start and disjoint. `absorbed` receives the spans that never
/// govern.
std::vector<Governing> governing(std::span<const Span> spans, std::vector<Absorbed>& absorbed);

/// A node's layout origin from a key pose on (a row of baked.layout): in force from `frame` until
/// the node's next one; before the first, the first applies.
struct Slot {
  std::int64_t frame = 0;
  double x = 0;
  double y = 0;
};

/// One row of baked.layout_travel, less the node; `carried` is the span (an index into the spans given)
/// whose rate placed `from`, where this one takes a node over from it, else -1.
struct Travel {
  std::int64_t start = 0;
  std::int64_t end = 0;
  std::int64_t until = 0;
  double from[2] = {0, 0};
  double to[2] = {0, 0};
  std::uint32_t rate = kLinear;
  int carried = -1;
};

/// How far span `s` has carried a node at frame `at` (start < at < end): its rate at the progress
/// p = (t(at) - t(start)) / (t(end) - t(start)).
using Reached = std::function<double(const Span& s, std::int64_t at)>;

/// The travels of one node whose slots are `slots` (ascending by frame, not empty) under the
/// governing stretches `gov` of the `spans` that move it. `to` is the slot in force at the span's
/// end. `from` is the node's origin at the stretch's start S: the slot in force at S (every pose of
/// end at or before S applied, so a pose that lands on S shows its step and the travel leaves from
/// it), or, where this span takes the node over from one still running at S (cut short there), the
/// point that one had carried it to. A span that ends at S hands over at its `to`, the slot at S. A
/// stretch over which the node would stand still, its slot in force throughout equal to `from` and
/// `to`, gives no travel.
std::vector<Travel> travels(std::span<const Slot> slots, std::span<const Span> spans,
                            std::span<const Governing> gov, const Reached& reached);

}  // namespace palladion::daemon::jobs::layout_poses
