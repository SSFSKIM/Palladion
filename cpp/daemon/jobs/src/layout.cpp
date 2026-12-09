// The build's layout stage (C1 FD3, gate K9.b; extended by C3's layout child, V8): flex and
// grid containers solved by the typesetting library's layout (Y6, PLD_TS_LAYOUT) at key poses,
// written to `baked.layout`.
//
// What an item is (layout_items.cpp). An item of a container takes the box of its extent under
// its measured linear part, R * Rz(angle) * S in PropertyId's composition order, each of
// Rotation, Angle and Scale at its base value where that value's binding time is Constant
// (the validator's analysis of the expression graph, for an expression) and the identity
// otherwise: a scale or turn that is an expression of time or of a runtime input acts on top of
// the layout and takes no room. A Constant reached through a scene read cannot be evaluated
// before layout and is refused, naming the node and the property. The extent is projected onto the container's plane (x and y).
// Translation is never measured: a base translation offsets the item from its slot. `min` and
// `max` are that box and `origin` is where the item's local origin falls in it, so the
// evaluator's placement (the parent, a translation by `origin`, then the node's own transform
// about its local origin) puts the measured extent exactly on the box. (A text's ink is not its
// typeset box: glyphs reach past it, as past a CSS line box.)
// - A Text or Equation whose measured linear part is a uniform, positive scale s within the
//   typesetting interface's range (2^-16 to 2^16; the identity included; "uniform" up to a
//   relative 1e-12, so a full turn or a turn and its inverse stays upright) is set at its own
//   scale: its typeset box (width by height + depth, the origin at the left end of its first
//   baseline, in frame units: em times TextStyle.font_size) times s, with its first baseline.
//   Under any other measured linear part (a turn, a stretch, a mirror, a scale out of range) it
//   is a sized box: its typeset box as the typeset stage set it, through the linear part, and
//   it has no baseline of its own. Either way it keeps the typeset stage's setting unless a width
//   can reach it (below).
// - A Path2D with a PathData source: its control points through the linear part, strokes not
//   included, as the evaluator's bounds are. Its own points only, as in K9's stage: a path
//   item's children are drawn but not measured (a Group measures its subtree).
// - A Group: one box over its subtree. Each node beneath it is taken under its own constant
//   base transform, translation included (inside the group it is position), composed down the
//   tree, then under the group's measured linear part. A Path2D with path data contributes its
//   control points, a Text or Equation its typeset box (its Glyph children draw inside it); a
//   Group, Glyph, Tracker or audio stem contributes nothing of its own; and every node's
//   children are walked. Anything else beneath a group (a container, a curve without path
//   data, 3D content) is refused, naming the group and the node.
// - A nested flex or grid container is laid out in the same tree, centred on its own origin.
//   Under a positive uniform constant scale s its subtree's request has every length
//   multiplied by s (by the product, under scaled containers inside it), so its parent reserves
//   its scaled border box; the boxes inside it are written in its own coordinates (divided
//   back), which the evaluator scales by s. The product of the scales from the root container
//   down must lie in [2^-16, 2^16], the typesetting interface's range for a scale, else the
//   container is refused; inside it a scaled container's inner boxes carry the library's single
//   precision divided by that product (its lengths are written with as many more decimals as
//   the product is below 1 takes away). A named limit: a nested container whose constant base
//   linear part is not a positive uniform scale in all three axes (a turn, a stretch, a mirror,
//   a tilt out of the plane) is refused, naming the remedies (turn or stretch its items, give a
//   row the other direction, or place it outside the layout).
// - Anything else is LAYOUT_UNSUPPORTED, naming the node.
// - Alignment: align "baseline" aligns typeset items on their first baselines (stated to the
//   library as a sized box's first baseline, PLD_TS_NODE_BASELINE), and a box without one by
//   its bottom edge, as CSS synthesizes one. `LayoutBox.baseline` is a typeset item's first
//   baseline, `min.y` for any other leaf item, and a nested container's first baseline as the
//   library computes it for the container's final layout (CSS's rule, PldTsLayoutBox): its
//   first line's or row's item aligned on baselines, else its first item, an item without a
//   baseline giving the bottom of its own box. A nested container with no item in the flow has
//   none, and reports its bottom edge, `min.y`, which is what the library aligns it by. The
//   value is in the container's parent's coordinates, as `min` and `max` are. The library
//   aligns a nested container by its first baseline in a preliminary layout, which can differ
//   from the one of its final layout, reported here, where that baseline depends on the
//   container's final size (palladion_typeset.h, PldTsLayoutBox: an inner row that wraps under
//   a grid, a stretched container whose content is justified away from its start): a named
//   limit of the library, not worked around.
//
// Texts a width can reach (layout_text.h). A text stays the sized box the typeset stage set
// unless a member that can give it another width is stated: its own `width`, `grow`, `shrink` or
// `basis` (grow, shrink and basis only in a row, where they size the width: in a column they size
// the height and a grid does not read them; a grow or shrink of 0 is the default and no trigger),
// or, on a container above it in its tree, a `width`, a grid's column tracks, or a member that
// gives that container a width as an item of its parent (its grow, shrink or basis in a row). A
// column's height, a stretch (a grid's default, a column's `align`) and a grid's count of auto
// columns are no trigger: none of them can change the width a text is set at, and a package that
// states none of the new members bakes as it always did, `baked.typeset` included. An Equation
// never wraps and is always a box. Such a text is set again, and its result replaces the node's
// one TypesetResult (typeset_call.h; the replaced result's resources stay in the package
// unreferenced, since a build cannot remove one):
// - Upright (its own positive uniform scale s): a typeset leaf of the layout's request, the
//   typeset stage's request for it with PLD_TS_NODE_SCALE at font size times s times k (k the
//   scales of the nested containers above it), set by the library at its solved content-box width
//   inside the layout's own call. It is CSS's box: it wraps at the width it is given, a stretch
//   (a grid's default) stretches it, and with no stretch its box is its longest line
//   (fit-content). Its stated `width` and `height` are its box; it has no measured size. Its
//   `LayoutBox` is the border box the layout gave it, `origin` the left end of its first baseline
//   (the content's origin, at the box's top-left corner plus its height above that baseline) and
//   `baseline` that origin's y, in its container's coordinates. Its content comes back in the
//   tree's em, each length multiplied by the scale in single precision, and is written in its own
//   frame units (em times font size, before s) by dividing out the scale as sent: against the
//   text set alone at that width, each of width, height and depth is within 2^-24 of its own
//   magnitude, and each outline coordinate (a x + c y + e of an item's transform) within 2^-24
//   of the sum of its terms' magnitudes, not of the coordinate itself, which can cancel to zero.
//   The scale is refused, naming the text, outside 2^-16 to 2^16 in single precision.
// - Turned, stretched or mirrored: set again only where it states `width`, alone, at that width
//   along its own axis (AD11: the width over its font size, in its own em, which neither its own
//   scale nor a container's divides), exactly as the typeset stage sets a text, in one more
//   counted call made only in a build that holds such a text (one batch for all of them, one
//   request per value its width takes over the key poses, before the layout's request is
//   composed). That setting's box through its linear part is its size in the layout, as for
//   every turned text, with no baseline: its width is not its box, and its grow, shrink, basis
//   and the containers' widths move its box and never its lines. A `height` beside that width is
//   refused (the two lengths would lie in two frames), and so is a width of 0 (the library reads
//   it as one line).
// - A node has one TypesetResult, so a text has one setting in a scene: where two key poses of its
//   root set it on other lines (any difference in what its result would hold), it is refused,
//   naming the text, the two frames, the width it is given at each, every swept input of its root
//   that differs between them and every declared pose applied between them.
// - A text that declares Glyph children is refused where it would be set again (binding them to
//   another setting is V2's, not built): the glyph stage bound them, before layout, to the typeset
//   stage's setting.
// So a build makes the typeset stage's call and the layout's call, and the second only where a
// turned, stretched or mirrored text states a width (FD3's closure: every call is counted).
//
// The members (C3 V8; the CSS each becomes is in layout_css.cpp). They are CSS's, in a tree
// whose leaves are sized boxes (a box with a width and a height and no content) and the texts a
// width reaches, which are typeset leaves (above).
// - A container's `width` and `height` are its border box in its own coordinates; absent, that
//   axis sizes to the items. A grid's `padding` is its padding on all four sides. A flex row
//   wraps at its width (a column at its height), stated or given by its own container (a basis,
//   a grow, a stretch, a track); a wrapping root container that states none is warned
//   (FLEX_WRAP_NO_WIDTH): nothing can give it one, so it sizes to its items.
// - A grid's tracks, when present, are its tracks on that axis (its `columns` or `rows` count
//   unread): auto, a fixed length, a fraction (fr), min-content, max-content. An item placed, or
//   an area named, beyond them adds auto tracks (CSS's implicit tracks). `areas` is CSS
//   grid-template-areas, checked against its grammar before it is composed (names and `.`
//   separated by spaces, every row as long, every name one rectangle), and an item's `area` must
//   be one of its grid's names: anything else is refused, naming the node (LAYOUT_AREAS_INVALID).
//   No author string reaches the request unchecked, and an item's area never reaches it at all:
//   it is placed by the lines of its checked rectangle (a name such as `auto` or `span` is CSS's
//   keyword in grid-area). An item's `area`, else its `column` and `row` (1-based start lines, 0
//   automatic) with their spans, place it; with none it is placed automatically, row-major.
// - A grid's `align` and `justify_items` at Stretch, their default, state nothing, which is the
//   grid as it always was: CSS's `normal`, under which a sized item sits at the start of its
//   cell (its size is definite) and a nested container (which has no size of its own)
//   stretches across it. Start, Center, End and Baseline are CSS's: at Start a nested container
//   keeps its content's size at the cell's start.
// - An item's `width` and `height` are the border box it is given, in its container's
//   coordinates (where its box is written), whatever its measured linear part: a turned or
//   scaled item's measured extent sits in that box (a turned text's `width` is the width it is
//   set at instead, above). In a box larger or smaller than its extent
//   the extent sits at the box's start, its top-left corner on the box's (the origin keeps its
//   offset from the top-left corner), as CSS places a start-aligned block's content, so it
//   overflows to the right and down from a smaller box; a text's stated baseline stays as far
//   below the top. A sized box is definite, so a stretch does not stretch it, and a shrink can
//   take it below its extent (a box with no content has no minimum); a typeset leaf is CSS's
//   text, which a stretch stretches and a shrink narrows as CSS's flex item.
//   A nested container has no item `width` or `height` (the validator refuses them): its own
//   size is its container's members, and it stretches and shrinks as CSS's container does.
// - `grow`, `shrink` (0 by default, where CSS has 1: an item keeps its size unless told) and
//   `basis` are flex-grow, flex-shrink and flex-basis; `align_self` is align-self in both
//   containers, `justify_self` justify-self in a grid. A member of the other kind of container
//   is unread, as CSS reads it: grow, shrink and basis in a grid, justify_self and placement in a
//   flex container. A member is read only where a declaration reads it (an item in the flow;
//   width and height on a leaf), and only a read length is swept, checked or a key pose.
// - The flow: items are laid out in the order of their `order`, then of node order. An item with
//   `in_flow` false is left out of the tree: it is not measured and has no box, so it is placed
//   by its authored transform alone. A nested container out of the flow is laid out as a root
//   container of its own, placed by its own transform (one that leaves the flow at a declared
//   pose keeps its last box: below).
// - Every length is a Value: a constant, or an expression of time swept as `gap` is (below).
//   Each size (a container's width, height and the grid's padding; an item's basis, width and
//   height) is finite and not negative at every key pose, else refused naming the node and the
//   frame. Under nested containers' scales an item's members are lengths of its container's
//   coordinates and a container's own are lengths of its own.
// - What the request cannot carry is refused (LAYOUT_UNSUPPORTED, naming the node, the member and
//   the frame) before it is sent, since the library would change it without a word: a length
//   after the nested scale beyond the range of its single precision; a factor (grow, shrink, fr)
//   beyond that range or that rounds there from nonzero to zero (a factor is sent with as many
//   decimals as read back to the same single-precision value); a line or span that
//   reaches beyond the 10000 tracks taffy holds on an axis, or that many stated tracks,
//   `columns`, `rows`, or area rows or columns. A length is sent as it always was, to nine
//   decimals (more under a nested scale below 1), so one under that resolution is sent as zero.
//   And what the library's own sums overflow: a solved box that is not finite is refused, naming
//   the node and the frame, and nothing of the package's layout is written.
// - Limits of the layout library, refused rather than baked wrong (marked LAYOUT-LIBRARY-LIMIT
//   in the code, deleted when the library's fix is on trunk). A nested grid with no item in its
//   flow that states tracks on an axis whose size it does not state (column tracks without a
//   width, row tracks without a height): the library sizes a childless node as a leaf, which
//   takes its width, height and padding but no tracks. And a flex container with a gap on its
//   main axis (as sent, at a pose) and two or more items in the flow, one of which has a grow or
//   shrink strictly between 0 and 1: the library takes the gap from the free space twice when a
//   line's unfrozen factors sum below 1 (taffy 0.16.1, resolve_flexible_lengths), and which
//   factors are unfrozen is known only in the solve.
//
// Coordinates: the request's em is one frame unit. A container's border box is centred on its
// local origin; an item's box (`min`, `max`) and `origin` are in its container's local
// coordinates, y up. A root container (one whose parent is not a container, or one out of its
// container's flow) is placed by its own authored transform and has no box.
//
// Key poses: frame 0, every frame at which a length of the layout (a container's gap, padding,
// column_gap, row_gap, width or height; an item's basis, width or height) takes a new value, and
// every declared pose's solved end. The lengths are Values that may depend on time (a runtime input
// cannot reach them: the validator refuses it at a baked sink), so the stage evaluates them at the
// start of every frame. Items' extents do not change over time: only constant base values are
// measured. Each root container is solved at frame 0 and at each key pose where its request changes
// (a length of its own subtree, its containers' and their items', or a declared pose whose node its
// tree holds), all in one counted call to the library, so a root whose inputs hold still is solved
// once however many other roots move. A pose's boxes step at its frame, except where a declared
// span carries a node to them (below). An item's box is written at a pose only where it differs
// from the item's previous one.
//
// Declared poses and their spans (C3 Z6; layout_poses.h). A pose (Composition.layout_poses) assigns,
// at the solved end E of its interval, the members its sets name on its node (the container's own,
// or one of its children's LayoutItem). The layout at frame f is the package's tables with every
// pose of end E <= f applied, in the order of E and at one E in the vector's order, its Values still
// evaluated at f. At one end a member of a node is assigned by at most one pose: two poses of one
// end that both assign one are refused whatever the values, naming both and the member
// (LAYOUT_POSE_CONFLICT). An interval of positive length [S, E) is the pose's span. Its
// counterfactual is the state at E with every other pose of that end applied and this one left
// out, laid out for each root that holds a container the pose touches (its node, and a container
// it sets): one more tree of the batch where that root's request differs from its real tree in
// force at E or just before. A node with a box at E whose origin in the counterfactual differs from
// its origin at E is moved by the pose and travels (Baked.layout_travel): `to` is its slot at E,
// `from` its origin at S, which is the slot in force at S (every pose of end at or before S applied,
// so a stepping pose that lands on S shows its step and the travel leaves from it), or, where it
// takes the node over from a span still running at S, the point that one had carried it to (a span
// that ends at S hands over at its `to`). Where it has no counterfactual box its origin there is the
// one it held before E (an item that joins at E for the first time has none, sits at its first box
// through the span, and does not travel; one that leaves keeps its last slot and has no box at E).
// Overlapping spans are settled per node (layout_poses.h's `governing`): a span that begins inside
// one that wins over it (ends later; at an equal end, starts first or is declared first) is absorbed
// for that node (its pose still shapes the destination), and one
// that begins inside one that ends earlier takes over at its start from the point the other had
// reached, the other's rate evaluated there through the stage's one expression graph (a point that
// is not finite is refused, naming that pose and the frame: LAYOUT_UNSUPPORTED). A span that moves no
// node is warned of, naming its pose (LAYOUT_SPAN_MOVES_NOTHING); one that governs none of the nodes
// its pose moves, naming it and the spans that govern them over its frames (LAYOUT_SPAN_ABSORBED). A pose whose
// interval has zero length steps. A counterfactual tree is never on screen: no box of it is written,
// and no text set in it is compared or kept (a turned text whose width there is one no state on
// screen gives it is set at that width in the second call only for its extent there).
// - A nested container that leaves its parent's flow at a pose keeps its last box (none is written
//   for it), and its items are laid out from then on as in a root of that box's size, so nothing
//   inside it jumps: while its subtree's members and lengths are those of the last tree that held
//   it, its items keep the boxes that tree gave them, and nothing is solved; once they change, its
//   items are laid out in a copy of that tree under a box laid over its last one (absolutely
//   positioned, inset 0, in the copy's container made its containing block by `position:
//   relative`), in its own coordinates at the scale it had there. Its own width and height
//   are then unread: not checked, compared or sent.
// - Texts: a text a width reaches in any state on screen is set again for the whole scene (at a
//   pose where nothing reaches it, it is set on one line, and a pose that wraps it is then refused
//   by the one-setting rule, naming that pose; out of its container's flow in a state on screen it
//   is drawn as set, so on one line too, and compared alike). A turned text's own width that a pose
//   assigns is one more request of the second call (a pose that makes it absent asks for its
//   one-line setting). A typeset leaf is sent at one scale in the scene: where a container above it
//   joins or leaves a parent's flow and so changes that scale, it is refused.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/time.h"
#include "layout_css.h"
#include "layout_items.h"
#include "layout_poses.h"
#include "layout_text.h"
#include "typeset_call.h"

namespace palladion::daemon::jobs {

namespace {
std::atomic<std::uint64_t> g_layout_trees{0};
}  // namespace

std::uint64_t layout_trees() { return g_layout_trees.load(std::memory_order_relaxed); }

namespace S = palladion::schema;
namespace lp = layout_poses;

namespace {

using layout::at_node;
using layout::Container;
using layout::Extent;
using layout::Input;
using layout::Member;

// The typesetting interface's range for a scale (PLD_TS_NODE_SCALE), which bounds the product
// of nested containers' scales.
constexpr double kMinScale = 1.0 / 65536, kMaxScale = 65536;

// A number as few significant digits print that read back to it (two widths that differ print
// apart).
std::string exact(double v) {
  char text[32];
  for (int digits = 1; digits <= 17; ++digits) {
    std::snprintf(text, sizeof text, "%.*g", digits, v);
    if (std::strtod(text, nullptr) == v) break;
  }
  return text;
}

// "A", "A and B", "A, B and C".
std::string listed(const std::vector<std::string>& xs) {
  std::string out;
  for (std::size_t m = 0; m < xs.size(); ++m) out += (m == 0 ? "" : m + 1 == xs.size() ? " and " : ", ") + xs[m];
  return out;
}

// A size of the layout, checked finite and not negative at every key pose.
struct Size {
  Input in;
  std::uint32_t node;
  const char* member;
};

// One state of the layout: every container's members and every item's, with the declared poses
// applied that are in force from one pose's end to the next (a real state), or with one pose of
// an end left unapplied (its counterfactual, never on screen). Containers are indexed as
// `container_of`, items (children of containers) as `item_of`.
struct Layout {
  bool real = true;
  std::vector<Container> containers;
  std::vector<std::vector<std::uint32_t>> flow;  // a container's items in the flow, in its order
  std::vector<bool> nested;                      // a container in its parent's flow
  std::vector<bool> departed;                    // out of its parent's flow, and in it at an earlier pose
  std::vector<bool> fractional;                  // LAYOUT-LIBRARY-LIMIT: a factor in (0, 1) in the flow
  std::vector<double> product;                   // the scale of a container's own coordinates in its tree
  std::vector<std::uint32_t> roots;              // containers no container's flow holds, node order
  std::vector<Member> member;
  std::vector<int> width_pose;                   // the pose that set an item's width, -1 for its own
  std::vector<int> flow_pose;                    // the pose that set an item's in_flow, -1 for its own
  std::vector<float> leaf_em;                    // a typeset leaf's PLD_TS_NODE_SCALE
  std::vector<Size> sizes;
  // A counterfactual's own extent of a turned text whose width there is one no state on screen
  // gives it (set at that width only to lay this state out).
  std::map<std::uint32_t, Extent> extent;
};

// A declared pose (Composition.layout_poses), with its solved interval.
struct Pose {
  std::uint32_t node = 0;  // lp::pose_node
  std::int64_t start = 0, end = 0;
  std::uint32_t rate = lp::kLinear;
  const S::LayoutPose* table = nullptr;
  bool spanned() const { return start < end; }
};

// One node of a layout request being composed.
struct Entry {
  std::uint32_t node = 0;
  std::uint32_t parent = PLD_TS_NONE;  // an index into the draft
  std::string css;
  std::string core;        // a nested container's own declarations but its width and height
  double k = 1;            // the scale of the node's own coordinates in the request
  bool written = false;    // its box is the node's (not a root's, nor that of a copy of an earlier tree)
  int ask = -1;            // a typeset leaf's ask
  float scale = 0;         // and its PLD_TS_NODE_SCALE
  bool baseline = false;   // a sized box that states its first baseline (PLD_TS_NODE_BASELINE),
  float below = 0;         // that many tree em below its top
};

// A request's nodes, root first, depth first: a node's subtree is the entries from it to the next
// one that is not beneath it.
using Draft = std::vector<Entry>;

std::size_t subtree_end(const Draft& d, std::size_t at) {
  std::size_t end = at + 1;
  while (end < d.size() && d[end].parent != PLD_TS_NONE && d[end].parent >= at && d[end].parent < end) ++end;
  return end;
}

// What decides the solve of entries [begin, end) of a draft and which boxes it writes: the shape,
// every declaration, the leaves and the stated baselines. With `own`, the first entry (a nested
// container, or one that left its parent's flow) counts only its `core`: not its declarations as
// its parent's item, nor its own width and height, which its last box replaces once it departs.
std::string signature(const Draft& d, std::size_t begin, std::size_t end, bool own) {
  std::string s;
  auto put = [&](const auto& v) { s.append(reinterpret_cast<const char*>(&v), sizeof v); };
  for (std::size_t i = begin; i < end; ++i) {
    const Entry& e = d[i];
    const bool first = i == begin;
    put(first ? PLD_TS_NONE : e.parent - std::uint32_t(begin));
    put(e.node);
    const std::string_view css = first && own ? std::string_view(e.core) : std::string_view(e.css);
    put(css.size());
    s += css;
    put(first && own ? true : e.written);
    put(e.k);
    put(e.ask);
    put(e.scale);
    put(e.baseline);
    put(e.below);
  }
  return s;
}

ir::Diagnostic& areas_invalid(ir::Diagnostics& d, const S::ScenePackage& pkg, std::uint32_t node,
                              const std::string& message) {
  ir::Diagnostic& x = at_node(d, pkg, node, message);
  x.code = &ir::code("LAYOUT_AREAS_INVALID");
  return x;
}

}  // namespace

bool layout_stage(ir::PackageBuild& build, ir::Diagnostics& d) {
  const S::ScenePackage& pkg = build.view();
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  if (!nodes) return true;
  const std::uint32_t count = nodes->size();

  std::vector<int> container_of(count, -1);  // index into the containers
  std::vector<std::uint32_t> container_nodes;
  for (std::uint32_t i = 0; i < count; ++i)
    if (nodes->Get(i)->kind_as_FlexContainer() || nodes->Get(i)->kind_as_GridContainer()) {
      container_of[i] = int(container_nodes.size());
      container_nodes.push_back(i);
    }
  if (container_nodes.empty()) return true;
  const auto parent_of = [&](std::uint32_t i) { return nodes->Get(i)->parent(); };
  std::vector<std::vector<std::uint32_t>> children(count);
  std::vector<int> item_of(count, -1);  // index into the items: the children of containers
  std::vector<std::uint32_t> item_nodes;
  for (std::uint32_t i = 1; i < count; ++i) {
    const int p = parent_of(i);
    if (p < 0) continue;
    children[std::uint32_t(p)].push_back(i);
    if (container_of[std::uint32_t(p)] >= 0) {
      item_of[i] = int(item_nodes.size());
      item_nodes.push_back(i);
    }
  }

  bool ok = true;
  // A refusal or warning about one thing of one node is given once, whichever state meets it.
  std::set<std::pair<std::uint32_t, std::string>> said;
  const auto once = [&](std::uint32_t node, std::string what) { return said.emplace(node, std::move(what)).second; };

  // ---------------------------------------------------------------- declared poses
  std::vector<Pose> poses;
  std::vector<std::int64_t> ends;               // the poses' distinct solved ends, ascending
  std::vector<std::vector<std::uint32_t>> by_end;  // the poses of each end, in the vector's order
  if (const auto* declared = pkg.composition()->layout_poses(); declared && declared->size()) {
    const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
    for (std::uint32_t k = 0; k < declared->size(); ++k) {
      const S::LayoutPose& t = *declared->Get(k);
      Pose x;
      x.node = lp::pose_node(t);
      x.rate = t.rate();
      x.table = &t;
      if (solved && t.interval() < solved->size()) {  // the validator and the solve stage give one per interval
        x.start = solved->Get(t.interval())->start();
        x.end = solved->Get(t.interval())->end();
      }
      poses.push_back(x);
      ends.push_back(x.end);
    }
    std::sort(ends.begin(), ends.end());
    ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
    by_end.resize(ends.size());
    for (std::uint32_t k = 0; k < poses.size(); ++k)
      by_end[std::size_t(std::lower_bound(ends.begin(), ends.end(), poses[k].end) - ends.begin())].push_back(k);
  }
  // A pose as a message names it, and a diagnostic located at it.
  const auto pose_name = [&](std::uint32_t k) {
    std::string s = "the layout pose Composition.layout_poses[" + std::to_string(k) + "]";
    if (const S::Provenance* p = poses[k].table->provenance(); p && p->file())
      s += " (" + p->file()->str() + ":" + std::to_string(p->line()) + ")";
    return s;
  };
  const auto at_pose = [&](std::uint32_t k, const ir::DiagnosticCode& code, std::uint32_t node,
                           std::string message) -> ir::Diagnostic& {
    ir::Diagnostic& x = d.add(code, std::move(message));
    x.node_id = nodes->Get(node)->id();
    if (const S::Provenance* p = poses[k].table->provenance()) {
      if (p->file()) x.file = p->file()->str();
      x.line = p->line();
    }
    return x;
  };
  // The tie rule: at one end a member of a node is assigned by at most one pose.
  for (std::size_t j = 0; j < ends.size(); ++j)
    for (const lp::Tie& t : lp::ties(pkg, by_end[j])) {
      const std::string both = pose_name(t.first) + " and " + pose_name(t.second) + " both end at frame " +
                               std::to_string(ends[j]) + " and assign the " + t.member + " of node " +
                               std::to_string(t.node);
      at_pose(t.second, ir::code("LAYOUT_POSE_CONFLICT"), t.node,
              t.equal ? both + " the same value: the change is stated twice, and with either pose left out the other "
                               "still makes it, so neither one's span could move anything: state it once, in one of "
                               "the two poses"
                      : both + " different values, so the first of the two could never be seen: keep the "
                               "assignment in one of the two poses, or end them at different times");
      ok = false;
    }
  if (!ok) return false;

  // ---------------------------------------------------------------- the states
  // The swept program's outputs, in slot order, registered as a length is first read in some state
  // (an ExprRef read in several states is one slot), and each slot's node and member.
  std::vector<std::uint32_t> outputs;
  std::vector<std::pair<std::uint32_t, const char*>> owner;
  std::map<const void*, int> slot_of;
  auto input = [&](S::Value type, const void* value, std::uint32_t node, const char* member) -> Input {
    Input in;
    if (type == S::Value::Constant) {
      in.present = true;
      const auto* v = static_cast<const S::Constant*>(value)->values();
      if (v && v->size()) in.constant = v->Get(0);
    } else if (type == S::Value::ExprRef) {
      in.present = true;
      const auto* o = static_cast<const S::ExprRef*>(value)->outputs();
      if (o && o->size()) {
        const auto [at, fresh] = slot_of.try_emplace(value, int(outputs.size()));
        if (fresh) {
          outputs.push_back(o->Get(0));
          owner.emplace_back(node, member);
        }
        in.slot = at->second;
      }
    } else if (type != S::Value::NONE) {
      if (once(node, member))
        at_node(d, pkg, node, std::string(member) + " is a length: a constant or an expression of time");
      ok = false;
    }
    return in;
  };
  std::map<const void*, std::optional<layout::Areas>> areas_of;  // a grid's areas, checked once

  // A state's members from the sources of its members (layout_poses.h).
  auto derive = [&](const lp::Sources& src, bool real) -> Layout {
    Layout L;
    L.real = real;
    const std::size_t nc = container_nodes.size(), ni = item_nodes.size();
    L.containers.resize(nc);
    L.flow.resize(nc);
    L.nested.assign(nc, false);
    L.departed.assign(nc, false);
    L.fractional.assign(nc, false);
    L.product.assign(nc, 1);
    L.member.resize(ni);
    L.width_pose.assign(ni, -1);
    L.flow_pose.assign(ni, -1);
    L.leaf_em.assign(ni, 0);
    auto size = [&](S::Value type, const void* value, std::uint32_t node, const char* member) -> Input {
      const Input in = input(type, value, node, member);
      if (in.present) L.sizes.push_back({in, node, member});
      return in;
    };
    std::vector<bool> areas_refused(nc, false);
    for (std::size_t ci = 0; ci < nc; ++ci) {
      const std::uint32_t i = container_nodes[ci];
      const auto& k = src[i].kind;
      Container& c = L.containers[ci];
      c.node = i;
      if (nodes->Get(i)->kind_as_FlexContainer()) {
        const auto F = [&](flatbuffers::voffset_t vt) -> const S::FlexContainer& { return lp::flex(k[lp::field(vt)]); };
        c.direction = F(S::FlexContainer::VT_DIRECTION).direction();
        c.wrap = F(S::FlexContainer::VT_WRAP).wrap();
        c.align = F(S::FlexContainer::VT_ALIGN).align();
        c.justify = F(S::FlexContainer::VT_JUSTIFY).justify();
        const S::FlexContainer &gap = F(S::FlexContainer::VT_GAP), &padding = F(S::FlexContainer::VT_PADDING),
                               &width = F(S::FlexContainer::VT_WIDTH), &height = F(S::FlexContainer::VT_HEIGHT);
        c.a = input(gap.gap_type(), gap.gap(), i, "FlexContainer.gap");
        c.b = input(padding.padding_type(), padding.padding(), i, "FlexContainer.padding");
        c.width = size(width.width_type(), width.width(), i, "FlexContainer.width");
        c.height = size(height.height_type(), height.height(), i, "FlexContainer.height");
      } else {
        const auto G = [&](flatbuffers::voffset_t vt) -> const S::GridContainer& { return lp::grid(k[lp::field(vt)]); };
        c.grid = true;
        c.columns = std::max<std::uint32_t>(1, G(S::GridContainer::VT_COLUMNS).columns());
        c.rows = G(S::GridContainer::VT_ROWS).rows();
        const S::GridContainer &cg = G(S::GridContainer::VT_COLUMN_GAP), &rg = G(S::GridContainer::VT_ROW_GAP),
                               &width = G(S::GridContainer::VT_WIDTH), &height = G(S::GridContainer::VT_HEIGHT),
                               &padding = G(S::GridContainer::VT_PADDING);
        c.a = input(cg.column_gap_type(), cg.column_gap(), i, "GridContainer.column_gap");
        c.b = input(rg.row_gap_type(), rg.row_gap(), i, "GridContainer.row_gap");
        c.width = size(width.width_type(), width.width(), i, "GridContainer.width");
        c.height = size(height.height_type(), height.height(), i, "GridContainer.height");
        c.padding = size(padding.padding_type(), padding.padding(), i, "GridContainer.padding");
        c.column_tracks = G(S::GridContainer::VT_COLUMN_TRACKS).column_tracks();
        c.row_tracks = G(S::GridContainer::VT_ROW_TRACKS).row_tracks();
        c.align = G(S::GridContainer::VT_ALIGN).align();
        c.justify_items = G(S::GridContainer::VT_JUSTIFY_ITEMS).justify_items();
        const lp::Source& as = k[lp::field(S::GridContainer::VT_AREAS)];
        if (const auto* areas = lp::grid(as).areas(); areas && areas->size()) {
          auto [at, fresh] = areas_of.try_emplace(areas);
          if (fresh) {
            std::vector<std::string> rows;
            for (const auto* row : *areas) rows.push_back(row->str());
            layout::Areas checked;
            if (const std::optional<std::string> wrong = layout::check_areas(rows, checked)) {
              const std::string by = as.pose >= 0 ? " (as " + pose_name(std::uint32_t(as.pose)) + " sets them)" : "";
              areas_invalid(d, pkg, i, "its areas" + by + " are not CSS grid-template-areas: " + *wrong);
              ok = false;
            } else {
              at->second = std::move(checked);
            }
          }
          if (at->second)
            c.areas = *at->second;
          else
            areas_refused[ci] = true;
        }
      }
    }
    // Each item's members, read only under a container.
    for (std::size_t ii = 0; ii < ni; ++ii) {
      const std::uint32_t i = item_nodes[ii];
      const auto I = [&](flatbuffers::voffset_t vt) -> const S::LayoutItem& {
        return lp::item(src[i].item[lp::field(vt)]);
      };
      Member& m = L.member[ii];
      m.in_flow = I(S::LayoutItem::VT_IN_FLOW).in_flow();
      m.order = I(S::LayoutItem::VT_ORDER).order();
      m.grow = I(S::LayoutItem::VT_GROW).grow();
      m.shrink = I(S::LayoutItem::VT_SHRINK).shrink();
      m.align_self = I(S::LayoutItem::VT_ALIGN_SELF).align_self();
      m.justify_self = I(S::LayoutItem::VT_JUSTIFY_SELF).justify_self();
      m.column = I(S::LayoutItem::VT_COLUMN).column();
      m.row = I(S::LayoutItem::VT_ROW).row();
      m.column_span = I(S::LayoutItem::VT_COLUMN_SPAN).column_span();
      m.row_span = I(S::LayoutItem::VT_ROW_SPAN).row_span();
      L.width_pose[ii] = src[i].item[lp::field(S::LayoutItem::VT_WIDTH)].pose;
      L.flow_pose[ii] = src[i].item[lp::field(S::LayoutItem::VT_IN_FLOW)].pose;
    }
    // A container's items in the flow, in the flow's order: by `order`, then node order.
    for (std::size_t ci = 0; ci < nc; ++ci) {
      const std::uint32_t c = container_nodes[ci];
      for (const std::uint32_t i : children[c])
        if (L.member[std::size_t(item_of[i])].in_flow) L.flow[ci].push_back(i);
      std::stable_sort(L.flow[ci].begin(), L.flow[ci].end(), [&](std::uint32_t x, std::uint32_t y) {
        return L.member[std::size_t(item_of[x])].order < L.member[std::size_t(item_of[y])].order;
      });
      for (const std::uint32_t i : L.flow[ci])
        if (container_of[i] >= 0) L.nested[std::size_t(container_of[i])] = true;
    }
    // An item's lengths and its area, only where a declaration reads them (an item in the flow:
    // basis in a flex container, width and height on a leaf, the area in a grid), so an unread
    // member is not swept, checked or counted in a key pose.
    for (std::size_t ci = 0; ci < nc; ++ci) {
      const Container& c = L.containers[ci];
      for (const std::uint32_t i : L.flow[ci]) {
        const auto I = [&](flatbuffers::voffset_t vt) -> const S::LayoutItem& {
          return lp::item(src[i].item[lp::field(vt)]);
        };
        Member& m = L.member[std::size_t(item_of[i])];
        if (!c.grid) {
          const S::LayoutItem& b = I(S::LayoutItem::VT_BASIS);
          m.basis = size(b.basis_type(), b.basis(), i, "LayoutItem.basis");
        }
        if (container_of[i] < 0) {
          const S::LayoutItem &w = I(S::LayoutItem::VT_WIDTH), &h = I(S::LayoutItem::VT_HEIGHT);
          m.width = size(w.width_type(), w.width(), i, "LayoutItem.width");
          m.height = size(h.height_type(), h.height(), i, "LayoutItem.height");
        }
        const auto* area = I(S::LayoutItem::VT_AREA).area();
        if (c.grid && area && !areas_refused[ci]) {
          if (const auto named = c.areas.named.find(area->string_view()); named != c.areas.named.end())
            m.area = named->second;
          if (!m.area) {
            if (once(i, "area " + area->str() + " " + std::to_string(c.node)))
              areas_invalid(d, pkg, i,
                            "its LayoutItem.area \"" + area->str() + "\" is not a name of its grid's areas (node " +
                                std::to_string(c.node) + "): name one of them, or place it by column and row");
            ok = false;
          }
        }
      }
    }
    // LAYOUT-LIBRARY-LIMIT (deleted when the library's fix is on trunk). A limit of the pinned
    // layout library (taffy 0.16.1, compute/flexbox.rs, resolve_flexible_lengths): where the flex
    // factors of a line's unfrozen items sum to a positive value below 1, it takes the line's gaps
    // from the free space a second time. Items freeze during the solve, so which factors are left
    // unfrozen is not known before it; but that sum needs a factor strictly between 0 and 1. So a
    // flex container with two or more items in the flow, one of which has a grow or a shrink
    // strictly between 0 and 1, is refused at a pose where its gap as sent is not zero (below). This
    // is wider than the fault (two halves that never freeze are laid out rightly), for a guard that
    // lives until the library's fix.
    for (std::size_t ci = 0; ci < nc; ++ci) {
      if (L.containers[ci].grid || L.flow[ci].size() < 2) continue;
      const auto below_one = [](double v) { return v > 0 && v < 1; };
      for (const std::uint32_t i : L.flow[ci]) {
        const Member& m = L.member[std::size_t(item_of[i])];
        if (below_one(m.grow) || below_one(m.shrink)) L.fractional[ci] = true;
      }
    }
    return L;
  };

  // The states, in the order of time: the state before any pose, then at each end the
  // counterfactual of each pose of that end with a span, then the state that end makes real.
  std::vector<Layout> states;
  std::vector<std::size_t> real;                  // real[j]: the state with the poses of the first j ends applied
  std::vector<int> counterfactual(poses.size(), -1);
  {
    lp::Sources sources = lp::base_sources(pkg);
    states.push_back(derive(sources, true));
    real.push_back(0);
    for (std::size_t j = 0; j < ends.size(); ++j) {
      for (const std::uint32_t k : by_end[j]) {
        if (!poses[k].spanned()) continue;
        std::vector<std::pair<std::uint32_t, lp::NodeSources>> kept;  // what the others change, restored after
        for (const std::uint32_t other : by_end[j])
          if (other != k && poses[other].table->sets())
            for (const S::LayoutSet* set : *poses[other].table->sets()) {
              if (set->node() < count) kept.emplace_back(set->node(), sources[set->node()]);
              lp::apply(sources, *set, other);
            }
        counterfactual[k] = int(states.size());
        states.push_back(derive(sources, false));
        for (auto it = kept.rbegin(); it != kept.rend(); ++it) sources[it->first] = it->second;
      }
      for (const std::uint32_t k : by_end[j])
        if (poses[k].table->sets())
          for (const S::LayoutSet* set : *poses[k].table->sets()) lp::apply(sources, *set, k);
      real.push_back(states.size());
      states.push_back(derive(sources, true));
    }
  }
  if (!ok) return false;
  // A real state is on screen from its end to the next; the one before every pose is not where a
  // pose ends at frame 0.
  const auto shown = [&](const Layout& L) { return L.real && (&L != &states[0] || ends.empty() || ends[0] > 0); };

  // The package's expression graph, built here once for whatever the stage evaluates.
  std::optional<eval::Graph> graph_store;
  auto graph = [&]() -> const eval::Graph& {
    if (!graph_store) graph_store = eval::from_schema(pkg.composition()->expr());
    return *graph_store;
  };

  // Items' extents: every item in a flow in some state, measured once.
  layout::Items items(build, graph);
  std::vector<Extent> extent(count);
  std::vector<double> scale(count, 1);  // a nested container's own uniform scale
  {
    std::vector<bool> measured(count, false);
    for (const Layout& L : states)
      for (std::size_t ci = 0; ci < container_nodes.size(); ++ci)
        for (const std::uint32_t i : L.flow[ci]) {
          if (measured[i]) continue;
          measured[i] = true;
          if (container_of[i] >= 0) {
            if (std::optional<double> s = items.container_scale(i, d))
              scale[i] = *s;
            else
              ok = false;
          } else if (std::optional<Extent> e = items.measure(i, d)) {
            extent[i] = *e;
          } else {
            ok = false;
          }
        }
  }
  if (!ok) return false;

  // Each state's trees: its roots (a container that leaves its parent's flow after it was in it
  // keeps the scale it had there), and the product of the scales from a root down to each nested
  // container (what every length of the request is multiplied by in its coordinates), which stays
  // in the typesetting interface's range for a scale: beyond it a request's lengths round to
  // nothing (or overflow) and the boxes divided back lose their offsets in the library's single
  // precision. In the order of time, so a container knows whether it was in a flow before.
  {
    const std::size_t nc = container_nodes.size();
    std::vector<bool> was_nested(nc, false);
    std::vector<double> last_product(nc, 1);
    std::vector<std::size_t> chrono{0};
    for (std::size_t j = 0; j < ends.size(); ++j) {
      for (const std::uint32_t k : by_end[j])
        if (counterfactual[k] >= 0) chrono.push_back(std::size_t(counterfactual[k]));
      chrono.push_back(real[j + 1]);
    }
    for (const std::size_t st : chrono) {
      Layout& L = states[st];
      for (std::size_t ci = 0; ci < nc; ++ci) {
        if (L.nested[ci]) continue;
        const std::uint32_t c = container_nodes[ci];
        const int p = parent_of(c);
        L.departed[ci] = p >= 0 && container_of[std::uint32_t(p)] >= 0 && was_nested[ci];
        L.roots.push_back(c);
        L.product[ci] = L.departed[ci] ? last_product[ci] : 1.0;
        if (L.departed[ci]) {
          // Sized by its last box: its own width and height are not read in this state, so neither
          // checked, compared nor sent.
          Container& dc = L.containers[ci];
          dc.width = {};
          dc.height = {};
          std::erase_if(L.sizes, [&](const Size& s) {
            return s.node == c && (std::string_view(s.member).ends_with(".width") ||
                                   std::string_view(s.member).ends_with(".height"));
          });
        }
      }
      for (const std::uint32_t root : L.roots) {
        auto walk = [&](std::uint32_t node, double k, auto& self) -> void {
          for (const std::uint32_t i : L.flow[std::size_t(container_of[node])]) {
            if (container_of[i] < 0) continue;
            const double ki = k * scale[i];
            if (!(ki >= kMinScale && ki <= kMaxScale)) {
              if (once(i, "scale product")) {
                char product[32];
                std::snprintf(product, sizeof product, "%g", ki);
                at_node(d, pkg, i,
                        std::string("the scales of this container and of the nested containers above it multiply to ") +
                            product +
                            ", outside the range the layout takes for a container's scale, 2^-16 to 2^16 (the "
                            "typesetting interface's range for a scale): scale its items instead, or place it outside "
                            "the layout");
              }
              ok = false;
              continue;
            }
            L.product[std::size_t(container_of[i])] = ki;
            self(i, ki, self);
          }
        };
        walk(root, L.product[std::size_t(container_of[root])], walk);
      }
      if (shown(L))
        for (std::size_t ci = 0; ci < nc; ++ci)
          if (L.nested[ci]) {
            was_nested[ci] = true;
            last_product[ci] = L.product[ci];
          }
    }
  }
  if (!ok) return false;
  // The wrap warning is for a container nothing can give a main size: one that is not an item in
  // another container's flow, that keeps no box of its own, and states none on its main axis.
  for (const Layout& L : states) {
    if (!shown(L)) continue;
    for (std::size_t ci = 0; ci < container_nodes.size(); ++ci) {
      const Container& c = L.containers[ci];
      const bool row = c.direction == S::FlexDirection::Row;
      if (!c.grid && c.wrap && !L.nested[ci] && !L.departed[ci] && !(row ? c.width.present : c.height.present) &&
          once(c.node, "wrap"))
        at_node(d, pkg, c.node,
                std::string("wrap=True wraps at a stated size on the main axis, and this ") + (row ? "row" : "column") +
                    " states no " + (row ? "width" : "height") +
                    " and is no container's item: it sizes to its items and does not wrap")
            .code = &ir::code("FLEX_WRAP_NO_WIDTH");
    }
  }

  // Which texts a width can reach (layout_text.h), from each root container down its flow, in every
  // state on screen, and how each is set again. What a re-set cannot honour is refused here, naming
  // the text: Glyph children, a height beside a turned text's width, a leaf's scale the request
  // cannot carry.
  std::vector<layout::Setting> setting(count, layout::Setting::Box);
  std::vector<std::uint32_t> reset;      // the texts set again, in node order
  std::deque<detail::TypesetAsk> asks;   // never moved from: a leaf's request points into its ask
  std::vector<int> ask_of(count, -1);
  for (const Layout& L : states) {
    if (!shown(L)) continue;
    std::vector<std::optional<layout::Giver>> reached(container_nodes.size());
    for (const std::uint32_t root : L.roots) {
      reached[std::size_t(container_of[root])] =
          layout::reach(L.containers[std::size_t(container_of[root])], nullptr, nullptr, std::nullopt);
      auto walk = [&](std::uint32_t node, auto& self) -> void {
        const std::size_t ci = std::size_t(container_of[node]);
        const Container& c = L.containers[ci];
        for (const std::uint32_t i : L.flow[ci]) {
          const Member& m = L.member[std::size_t(item_of[i])];
          if (container_of[i] >= 0) {
            reached[std::size_t(container_of[i])] =
                layout::reach(L.containers[std::size_t(container_of[i])], &m, &c, reached[ci]);
            self(i, self);
            continue;
          }
          const layout::TextSetting set = layout::text_setting(i, extent[i], m, c, reached[ci]);
          if (set.setting == layout::Setting::Box) continue;
          if (std::any_of(children[i].begin(), children[i].end(),
                          [&](std::uint32_t k) { return nodes->Get(k)->kind_type() == S::NodeKind::Glyph; })) {
            if (once(i, "glyphs"))
              at_node(d, pkg, i,
                      "it declares Glyph children, and the build sets it again at the width " +
                          layout::named(i, *set.by) +
                          " gives it, which can put its glyphs on other lines than the ones they were declared "
                          "from; binding Glyph children to a text set again is not built yet (C3 V2): remove its "
                          "Glyph children, or the member that gives it a width");
            ok = false;
            continue;
          }
          if (set.setting == layout::Setting::StatedWidth && m.height.present) {
            if (once(i, "height beside width"))
              at_node(d, pkg, i,
                      "its LayoutItem.height is stated beside its LayoutItem.width, and it is turned, stretched or "
                      "mirrored (its measured linear part is no positive uniform scale): such a text is wrapped at "
                      "its width along its own axis, before its transform, and placed by the box of its transformed "
                      "extent, so a height would lie in another frame than the width: state LayoutItem.width only");
            ok = false;
            continue;
          }
          if (ask_of[i] < 0) {
            std::optional<detail::TypesetAsk> ask = detail::typeset_ask(pkg, i);
            if (!ask) {  // the typeset stage set every Text it reached; this one it did not
              if (once(i, "unset"))
                at_node(d, pkg, i, "the typeset stage did not set it, so the layout cannot set it again at a width");
              ok = false;
              continue;
            }
            ask_of[i] = int(asks.size());
            asks.push_back(*ask);
            reset.push_back(i);
          }
          setting[i] = set.setting;
        }
      };
      walk(root, walk);
    }
  }
  if (!ok) return false;
  std::sort(reset.begin(), reset.end());
  // A typeset leaf's em in each state's request: its font size, its own scale and the scales of the
  // containers above it, in single precision, in the interface's range, and one value in the scene.
  {
    std::vector<float> sent(count, 0);
    for (Layout& L : states)
      for (std::size_t ci = 0; ci < container_nodes.size(); ++ci)
        for (const std::uint32_t i : L.flow[ci]) {
          if (setting[i] != layout::Setting::Leaf) continue;
          const double em = asks[std::size_t(ask_of[i])].size * extent[i].scale * L.product[ci];
          const float f = float(em);
          if (!(double(f) >= kMinScale && double(f) <= kMaxScale)) {
            if (once(i, "leaf scale")) {
              char text[32];
              std::snprintf(text, sizeof text, "%g", em);
              at_node(d, pkg, i,
                      std::string("its font size, its own scale and the scales of the containers above it multiply "
                                  "to ") +
                          text +
                          ", its em in the layout's request, outside the range the layout takes for a text's scale, "
                          "2^-16 to 2^16 (the typesetting interface's range for a scale): set it at another font size "
                          "or scale, or state none of the members that give it a width");
            }
            ok = false;
            continue;
          }
          L.leaf_em[std::size_t(item_of[i])] = f;
          if (!shown(L)) continue;
          if (sent[i] == 0) {
            sent[i] = f;
          } else if (sent[i] != f && once(i, "leaf scale changes")) {
            at_node(d, pkg, i,
                    "the scales of the containers above it change between its declared poses (a container above it "
                    "joins or leaves its parent's flow), so the layout would set it at another scale, and a text has "
                    "one setting in a scene (one TypesetResult): keep the containers above it in their flows, or "
                    "state none of the members that give it a width");
            ok = false;
          }
        }
  }
  if (!ok) return false;

  // ---------------------------------------------------------------- key poses
  // Frame 0, every frame at which a swept input changes, and every pose's end (the lengths are
  // swept up to the last end, which may be the scene's).
  std::vector<std::int64_t> frames_at{0};  // the key poses' frames
  std::vector<std::vector<double>> values(1);
  const eval::FrameGrid grid(pkg.frame_rate()->num(), pkg.frame_rate()->den());
  const auto is_end = [&](std::int64_t f) { return std::binary_search(ends.begin(), ends.end(), f); };
  if (!outputs.empty()) {
    std::string error;
    std::optional<eval::Program> program = eval::Program::compile(graph(), outputs, 0, 0, error);
    if (!program) {
      at_node(d, pkg, container_nodes.front(), "a length of the layout does not compile: " + error);
      return false;
    }
    std::int64_t frames = 1;
    if (const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
        solved && pkg.composition()->timing() && pkg.composition()->timing()->root() < solved->size())
      frames = std::max<std::int64_t>(1, solved->Get(pkg.composition()->timing()->root())->end());
    if (!ends.empty()) frames = std::max(frames, ends.back() + 1);
    std::vector<double> v(outputs.size());
    for (std::int64_t f = 0; f < frames; ++f) {
      program->evaluate(eval::Point{eval::FrameGrid::seconds(grid.frame_start(f)), {}, {}, {}}, v);
      if (f == 0) {
        values[0] = v;
      } else if (v != values.back() || is_end(f)) {
        frames_at.push_back(f);
        values.push_back(v);
      }
    }
  } else {
    for (const std::int64_t e : ends)
      if (e > 0) {
        frames_at.push_back(e);
        values.emplace_back();
      }
  }
  auto value = [&](const Input& in, std::size_t p) {
    return in.slot >= 0 ? values[p][std::size_t(in.slot)] : in.constant;
  };
  // The real state at key pose p, and the key pose of each end.
  const auto state_at = [&](std::size_t p) {
    return real[std::size_t(std::upper_bound(ends.begin(), ends.end(), frames_at[p]) - ends.begin())];
  };
  const auto pose_at = [&](std::int64_t frame) {
    return std::size_t(std::lower_bound(frames_at.begin(), frames_at.end(), frame) - frames_at.begin());
  };
  // A size is finite and not negative at every key pose where its state is (between poses it holds;
  // a counterfactual's at its end).
  const auto check_sizes = [&](const Layout& L, std::size_t p) {
    for (const Size& s : L.sizes)
      if (const double v = value(s.in, p); !(std::isfinite(v) && v >= 0)) {
        if (once(s.node, std::string("size ") + s.member)) {
          char text[64];
          std::snprintf(text, sizeof text, "%g", v);
          at_node(d, pkg, s.node,
                  std::string("its ") + s.member + " is " + text + " at frame " + std::to_string(frames_at[p]) +
                      ", and a size of the layout is finite and not negative");
        }
        ok = false;
      }
  };
  for (std::size_t p = 0; p < frames_at.size(); ++p) check_sizes(states[state_at(p)], p);
  for (std::uint32_t k = 0; k < poses.size(); ++k)
    if (counterfactual[k] >= 0) check_sizes(states[std::size_t(counterfactual[k])], pose_at(poses[k].end));
  if (!ok) return false;

  // The one-setting refusal of a re-set text drawn out of its container's flow at frame `out` (on one
  // line) and set on other lines in it at frame `in`, where `given` says its width; naming the poses
  // that take it out (`out_pose`), set that width (`width_pose`) and put it in (`in_pose`).
  const auto out_of_flow = [&](std::uint32_t node, std::int64_t out, int out_pose, std::int64_t in,
                               const std::string& given, int width_pose, int in_pose) {
    std::string by;
    if (width_pose >= 0)
      by = pose_name(std::uint32_t(width_pose)) + (width_pose == in_pose ? " sets it and puts it in the flow" : " sets it");
    if (in_pose >= 0 && in_pose != width_pose)
      by += (by.empty() ? "" : " and ") + pose_name(std::uint32_t(in_pose)) + " puts it in the flow";
    at_node(d, pkg, node,
            "it is out of its container's flow at frame " + std::to_string(out) +
                (out_pose >= 0 ? " (" + pose_name(std::uint32_t(out_pose)) + " takes it out)" : std::string()) +
                ", where it is drawn on one line, and the layout sets it on other lines at frame " +
                std::to_string(in) + ", where " + given + (by.empty() ? std::string() : " (" + by + ")") +
                ", and a text has one setting in a scene (one TypesetResult): its wrapping cannot change inside one "
                "scene yet (C3 V8): keep it in the flow, or keep its width where its lines stay the same");
  };

  // A turned, stretched or mirrored text that states a width is set alone at it, along its own
  // axis, before the layout's request is composed (that setting's extent is its size there): one
  // more counted call, made only in a build that holds such a text, one batch for all of them, one
  // request per value its width takes over the key poses (a pose that makes it absent asks for its
  // one-line setting). Every value must set it alike.
  detail::Arena alone;  // read until the rewrites at the end
  std::vector<const PldTsContent*> content(count, nullptr);  // the setting each re-set text keeps
  {
    struct Asked {
      std::uint32_t node;
      std::size_t p;
      bool stated;  // a width, else its one-line setting
      double width;
      int pose;     // the pose that set the width, -1 for its own
      bool out = false;  // out of its container's flow there: drawn as set, on one line
      int flow = -1;     // the pose that put it in the flow there, or took it out
      int state = -1;    // a counterfactual's width: its extent is that state's, never compared or kept
    };
    std::vector<Asked> asked;
    std::vector<PldTsRequest> batch;
    for (const std::uint32_t i : reset) {
      if (setting[i] != layout::Setting::StatedWidth) continue;
      const detail::TypesetAsk& a = asks[std::size_t(ask_of[i])];
      const std::size_t ii = std::size_t(item_of[i]), ci = std::size_t(container_of[std::uint32_t(parent_of(i))]);
      const auto in_flow = [&](const Layout& L) {
        return std::find(L.flow[ci].begin(), L.flow[ci].end(), i) != L.flow[ci].end();
      };
      std::set<std::optional<double>> seen;
      for (std::size_t p = 0; p < frames_at.size(); ++p) {
        const Layout& L = states[state_at(p)];
        const bool out = !in_flow(L);  // drawn, at its own transform, as it is set
        const Input& w = L.member[ii].width;
        const std::optional<double> v = !out && w.present ? std::optional<double>(value(w, p)) : std::nullopt;
        if (!seen.insert(v).second) continue;
        PldTsRequest q = a.request;
        if (v) {
          const float wrap = float(*v / a.size);  // in its own em
          if (*v == 0 || !(wrap > 0) || !std::isfinite(wrap)) {
            char text[32];
            std::snprintf(text, sizeof text, "%g", *v);
            const std::string at = std::string("its LayoutItem.width is ") + text + " at frame " +
                                   std::to_string(frames_at[p]) +
                                   ", and it is turned, stretched or mirrored, so it is set alone at that width along "
                                   "its own axis, ";
            at_node(d, pkg, i,
                    at + (*v == 0 ? "where the typesetting library reads a width of 0 as one line: state a positive "
                                    "width, or none"
                                  : "and that width over its font size is a wrap width the typesetting request cannot "
                                    "carry in single precision: state another width, or none"));
            ok = false;
            break;
          }
          q.wrap_width = wrap;
        }
        batch.push_back(q);
        asked.push_back({i, p, bool(v), v.value_or(0), out ? -1 : L.width_pose[ii], out, L.flow_pose[ii]});
      }
      if (!ok) continue;
      // A counterfactual that gives it a width no state on screen does is laid out with its extent at
      // that width (one the request cannot carry leaves it the kept one: it is never on screen).
      for (std::uint32_t k = 0; k < poses.size(); ++k) {
        if (counterfactual[k] < 0) continue;
        const Layout& C = states[std::size_t(counterfactual[k])];
        if (!in_flow(C)) continue;
        const std::size_t p = pose_at(poses[k].end);
        const Input& w = C.member[ii].width;
        const std::optional<double> v = w.present ? std::optional<double>(value(w, p)) : std::nullopt;
        if (seen.count(v)) continue;
        PldTsRequest q = a.request;
        if (v) {
          const float wrap = float(*v / a.size);
          if (*v == 0 || !(wrap > 0) || !std::isfinite(wrap)) continue;
          q.wrap_width = wrap;
        }
        batch.push_back(q);
        asked.push_back({i, p, bool(v), v.value_or(0), -1, false, -1, counterfactual[k]});
      }
    }
    if (!ok) return false;
    if (!batch.empty()) {
      const std::int32_t status = detail::typeset(batch.data(), batch.size(), &alone.r);
      if (status != PLD_TS_OK || alone.r == nullptr || alone.r->result_count != batch.size()) {
        d.add(detail::code_of(status),
              std::string("the batch of texts set at their stated widths failed: ") + detail::status_name(status));
        return false;
      }
      std::vector<std::size_t> first(count, 0);
      std::vector<bool> unsettled(count, false);
      for (std::size_t q = 0; q < batch.size(); ++q) {
        const PldTsResult& r = alone.r->results[q];
        const Asked& x = asked[q];
        if (x.state >= 0) {  // a counterfactual's: its extent there, if the library set it
          if (r.status != PLD_TS_OK) continue;
          const double size = asks[std::size_t(ask_of[x.node])].size;
          if (std::optional<Extent> e = items.measure_set(x.node, size * double(r.content.width),
                                                          size * double(r.content.height),
                                                          size * double(r.content.depth), d))
            states[std::size_t(x.state)].extent[x.node] = *e;
          else
            ok = false;
          continue;
        }
        if (r.status != PLD_TS_OK) {
          at_node(d, pkg, x.node,
                  std::string("the typesetting library did not set it at its LayoutItem.width (") +
                      detail::status_name(r.status) +
                      "): " + std::string(r.message.ptr ? r.message.ptr : "", r.message.len))
              .code = &detail::code_of(r.status);
          ok = false;
        } else if (content[x.node] == nullptr) {
          content[x.node] = &r.content;
          first[x.node] = q;
        } else if (!unsettled[x.node] && !layout::same_setting(*content[x.node], r.content)) {
          const Asked& f = asked[first[x.node]];
          const auto width = [](const Asked& a) {
            return a.stated ? exact(a.width) : std::string("absent (one line)");
          };
          if (f.out || x.out) {
            const Asked &o = f.out ? f : x, &w = f.out ? x : f;
            out_of_flow(x.node, frames_at[o.p], o.flow, frames_at[w.p], "its own LayoutItem.width is " + width(w),
                        w.pose, w.flow);
            unsettled[x.node] = true;
            ok = false;
            continue;
          }
          std::vector<std::string> setters;
          for (const Asked* a : {&f, &x})
            if (a->pose >= 0 && (a == &f || a->pose != f.pose)) setters.push_back(pose_name(std::uint32_t(a->pose)));
          at_node(d, pkg, x.node,
                  "its own LayoutItem.width is " + width(f) + " at frame " + std::to_string(frames_at[f.p]) + " and " +
                      width(x) + " at frame " + std::to_string(frames_at[x.p]) +
                      (setters.empty() ? std::string()
                                       : " (" + listed(setters) + (setters.size() > 1 ? " set it" : " sets it") + ")") +
                      ", which set it on other lines, and a text has one setting in a scene (one TypesetResult): its "
                      "wrapping cannot change inside one scene yet (C3 V8): keep its width where its lines stay the "
                      "same, or show the two widths in two scenes");
          unsettled[x.node] = true;
          ok = false;
        }
      }
      if (!ok) return false;
      for (const std::uint32_t i : reset) {
        if (setting[i] != layout::Setting::StatedWidth) continue;
        const double size = asks[std::size_t(ask_of[i])].size;
        const PldTsContent& c = *content[i];
        if (std::optional<Extent> e =
                items.measure_set(i, size * double(c.width), size * double(c.height), size * double(c.depth), d))
          extent[i] = *e;
        else
          ok = false;
      }
      if (!ok) return false;
    }
  }

  // ---------------------------------------------------------------- the requests
  // An item's extent in a state: its own there, else the one measured.
  const auto extent_in = [&](const Layout& L, std::uint32_t node) -> const Extent& {
    const auto it = L.extent.find(node);
    return it != L.extent.end() ? it->second : extent[node];
  };
  // A number the request cannot carry is refused, naming the node, the member and the frame,
  // once per node and member, and nothing is sent.
  layout::Faults faults;
  std::set<std::pair<std::uint32_t, std::string>> faulted;
  auto report = [&](std::uint32_t node, std::int64_t frame) {
    for (const layout::Fault& f : faults)
      if (faulted.emplace(node, f.member).second)
        at_node(d, pkg, node,
                "its " + f.member + " is " + f.why + " at frame " + std::to_string(frame) +
                    ", so the layout cannot take it as it is");
    if (!faults.empty()) ok = false;
    faults.clear();
  };
  // An entry of a draft, with its leaf or its stated baseline.
  auto entry = [&](Draft& dr, const Layout& L, std::uint32_t node, std::uint32_t parent, std::string css,
                   double k, bool written) -> std::uint32_t {
    Entry e;
    e.node = node;
    e.parent = parent;
    e.css = std::move(css);
    e.k = k;
    e.written = written;
    if (setting[node] == layout::Setting::Leaf) {  // a typeset leaf, set by the library at its solved width
      e.ask = ask_of[node];
      e.scale = L.leaf_em[std::size_t(item_of[node])];
    } else if (const Extent& x = extent_in(L, node); container_of[node] < 0 && x.baseline) {
      e.baseline = true;
      e.below = float(x.oy * k);
    }
    dr.push_back(std::move(e));
    return std::uint32_t(dr.size() - 1);
  };
  // The items of container `node` under entry `me`, its own (sized by its items, where a library
  // limit applies) or the box laid over a departed container's last one. `k`: the product of the
  // scales of the nested containers from the root down to this node's own coordinates, by which
  // every length of the request is multiplied there.
  auto items_under = [&](Draft& dr, const Layout& L, std::size_t p, std::uint32_t node, std::uint32_t me, double k,
                         bool own_box, auto& self) -> void {
    const std::size_t ci = std::size_t(container_of[node]);
    const Container& self_c = L.containers[ci];
    const std::int64_t frame = frames_at[p];
    const layout::Values at = [&](const Input& in) { return value(in, p); };
    const bool grid = self_c.grid;
    // LAYOUT-LIBRARY-LIMIT (deleted when the library's fix is on trunk): the library's
    // dispatch (rust/palladion_typeset/src/boxtree.rs, child_layout) lays a childless node
    // out as a leaf, which takes its stated width, height and padding but no tracks, so a
    // nested grid with no item in its flow reserves no room for the tracks of an axis whose
    // size it does not state. Per axis: column tracks without a width, row tracks without a
    // height. A count of columns or rows, or areas alone, are auto tracks, which an empty
    // grid sizes to zero either way; a root grid has no box of its own.
    if (own_box && grid && dr[me].parent != PLD_TS_NONE && L.flow[ci].empty()) {
      const bool columns = self_c.column_tracks && self_c.column_tracks->size() && !self_c.width.present;
      const bool rows = self_c.row_tracks && self_c.row_tracks->size() && !self_c.height.present;
      if ((columns || rows) && faulted.emplace(node, "empty grid tracks").second) {
        const std::string size = columns && rows ? "width and height" : columns ? "width" : "height";
        at_node(d, pkg, node,
                std::string("it states ") + (columns && rows ? "column and row" : columns ? "column" : "row") +
                    " tracks without its " + size + " and has no item in its flow at frame " + std::to_string(frame) +
                    ", and the layout library lays a nested grid with no item out as if it had no tracks (a "
                    "limit of the library): state the grid's " + size + ", or keep an item in its flow");
        ok = false;
      }
    }
    if (L.fractional[ci] && std::strtod(layout::em(at(self_c.a) * k, k).c_str(), nullptr) != 0 &&
        faulted.emplace(node, "fractional factors").second) {
      at_node(d, pkg, node,
              "one of its items has a grow or shrink factor above 0 and below 1, beside a gap at frame " +
                  std::to_string(frame) +
                  ", which the layout library can lay out wrongly (a limit of the library: it takes the gap "
                  "from the free space twice when a line's unfrozen factors sum below 1): with a gap, write "
                  "whole factors (0, or 1 and above), or set the gap to 0 and space the items by padding or a "
                  "nested container");
      ok = false;
    }
    for (const std::uint32_t i : L.flow[ci]) {
      const Member& m = L.member[std::size_t(item_of[i])];
      if (container_of[i] >= 0) {
        const Container& ic = L.containers[std::size_t(container_of[i])];
        const double ki = k * scale[i];
        std::string css = layout::container_css(ic, at, ki, faults);
        Container bare = ic;
        bare.width = {};
        bare.height = {};
        std::string core = layout::container_css(bare, at, ki, faults);
        css += "; " + layout::item_css(m, grid, std::nullopt, at, k, faults);
        report(i, frame);
        const std::uint32_t child = entry(dr, L, i, me, std::move(css), ki, true);
        dr[child].core = std::move(core);
        self(dr, L, p, i, child, ki, true, self);
      } else if (setting[i] == layout::Setting::Leaf) {  // no measured size: the library's
        std::string css = layout::item_css(m, grid, std::nullopt, at, k, faults);
        report(i, frame);
        entry(dr, L, i, me, std::move(css), k, true);
      } else {
        const Extent& x = extent_in(L, i);
        const std::array<double, 2> box{x.w * k, x.h * k};
        layout::Member unsized;  // a text set alone: its stated width is its wrap width, not its box
        if (setting[i] == layout::Setting::StatedWidth) {
          unsized = m;
          unsized.width = {};
        }
        std::string css =
            layout::item_css(setting[i] == layout::Setting::StatedWidth ? unsized : m, grid, box, at, k, faults);
        report(i, frame);
        entry(dr, L, i, me, std::move(css), k, true);
      }
    }
  };

  // The trees, in the order of their key poses (at one pose the counterfactuals last); the
  // requests are composed from them once all are known.
  struct Tree {
    std::size_t p = 0;      // its key pose
    bool real = true;       // else a pose's counterfactual, or a probe
    bool probe = false;     // a typeset leaf alone on one line, to compare with its kept setting
    std::size_t state = 0;  // the state it lays out
    std::uint32_t root = 0;
    Draft draft;
    std::string sig;
    std::vector<int> slots;  // the swept inputs its root's subtree reads
  };
  std::vector<Tree> trees;
  std::vector<int> last_tree_with(count, -1);  // the last real tree that wrote a node's box
  // The written entry of `node` in the last tree that wrote its box, and that entry's subtree.
  const auto held = [&](std::uint32_t node) -> std::pair<std::size_t, std::size_t> {
    const Draft& dr = trees[std::size_t(last_tree_with[node])].draft;
    std::size_t at = 0;
    while (dr[at].node != node || !dr[at].written) ++at;
    return {at, subtree_end(dr, at)};
  };
  // A root's request at key pose p in state L. A container that left its parent's flow is laid out
  // in a copy of the last tree that held it, under a box laid over its own there.
  auto compose = [&](const Layout& L, std::size_t p, std::uint32_t root, Draft& dr) {
    const Container& c = L.containers[std::size_t(container_of[root])];
    const layout::Values at = [&](const Input& in) { return value(in, p); };
    if (!L.departed[std::size_t(container_of[root])] || last_tree_with[root] < 0) {
      std::string css = layout::container_css(c, at, 1.0, faults);
      report(root, frames_at[p]);
      const std::uint32_t me = entry(dr, L, root, PLD_TS_NONE, std::move(css), 1.0, false);
      items_under(dr, L, p, root, me, 1.0, true, items_under);
      return;
    }
    [[maybe_unused]] const auto [at0, end0] = held(root);
    dr = trees[std::size_t(last_tree_with[root])].draft;
    for (Entry& e : dr) e.written = false;
    // Positioned, so it is the containing block of the box laid over it (an absolutely positioned
    // box's is its nearest positioned ancestor, as in CSS; a box is static unless it says otherwise).
    dr[at0].css += "; position: relative";
    const double k = dr[at0].k;
    // Sized by its last box (its own width and height were cleared when it departed).
    std::string css = "position: absolute; left: 0em; top: 0em; right: 0em; bottom: 0em; " +
                      layout::container_css(c, at, k, faults);
    report(root, frames_at[p]);
    const std::uint32_t me = entry(dr, L, root, std::uint32_t(at0), std::move(css), k, false);
    items_under(dr, L, p, root, me, k, false, items_under);
  };
  // Whether a departed container's subtree is the one the last tree that held it laid out.
  auto as_left = [&](const Layout& L, std::size_t p, std::uint32_t root) {
    if (last_tree_with[root] < 0) return false;
    const auto [at0, end0] = held(root);
    const Draft& dr0 = trees[std::size_t(last_tree_with[root])].draft;
    Draft sub;
    const layout::Values at = [&](const Input& in) { return value(in, p); };
    std::string css = layout::container_css(L.containers[std::size_t(container_of[root])], at, dr0[at0].k, faults);
    report(root, frames_at[p]);
    entry(sub, L, root, PLD_TS_NONE, css, dr0[at0].k, false);
    sub[0].core = std::move(css);  // its width and height were cleared when it departed
    items_under(sub, L, p, root, 0, dr0[at0].k, false, items_under);
    return signature(sub, 0, sub.size(), true) == signature(dr0, at0, end0, true);
  };
  // The swept inputs a root's subtree reads (a text set alone at its stated width does not send it).
  auto gather = [&](const Layout& L, std::uint32_t node, std::vector<int>& slots, auto& self) -> void {
    const Container& c = L.containers[std::size_t(container_of[node])];
    for (const Input* in : {&c.a, &c.b, &c.padding, &c.width, &c.height})
      if (in->slot >= 0) slots.push_back(in->slot);
    for (const std::uint32_t k : L.flow[std::size_t(container_of[node])]) {
      const Member& m = L.member[std::size_t(item_of[k])];
      const bool sent = setting[k] != layout::Setting::StatedWidth;
      for (const Input* in : {&m.basis, &m.width, &m.height})
        if (in->slot >= 0 && (sent || in != &m.width)) slots.push_back(in->slot);
      if (container_of[k] >= 0) self(L, k, slots, self);
    }
  };
  // The root of the tree that holds container `node` in state L.
  const auto root_in = [&](const Layout& L, std::uint32_t node) {
    while (container_of[node] >= 0 && L.nested[std::size_t(container_of[node])]) node = std::uint32_t(parent_of(node));
    return node;
  };

  // Per root: the tree in force (kAsLeft: a departed container whose items keep the boxes of the
  // tree that last held it), and the key pose and state it was decided at.
  constexpr int kAsLeft = -2;
  std::vector<int> in_force(count, -1);
  std::vector<std::size_t> decided_p(count, 0), decided_state(count, std::numeric_limits<std::size_t>::max());
  // Per spanned pose: where the nodes it can move are without it at its end, as the entries
  // [begin, end) of trees (one per root its counterfactual lays out those nodes in: a counterfactual
  // tree, or a real one where the request is that tree's), and the nodes with a box at its end in
  // the real trees of the roots that hold them there.
  struct Source {
    int tree = -1;
    std::size_t begin = 0, end = 0;
  };
  struct Counterfactual {
    std::vector<Source> sources;
    std::vector<std::uint32_t> present;
  };
  std::vector<Counterfactual> cf(poses.size());
  // The containers whose layout a pose's sets change: its node and each container it sets (whose
  // place in the flow, and so whose root, may change with it).
  std::vector<std::vector<std::uint32_t>> touched(poses.size());
  for (std::uint32_t k = 0; k < poses.size(); ++k) {
    touched[k].push_back(poses[k].node);
    if (const auto* sets = poses[k].table->sets())
      for (const S::LayoutSet* set : *sets)
        if (set->node() < count && container_of[set->node()] >= 0) touched[k].push_back(set->node());
  }
  const auto roots_of = [&](const Layout& L, std::uint32_t k) {
    std::set<std::uint32_t> out;
    for (const std::uint32_t n : touched[k]) out.insert(root_in(L, n));
    return out;
  };
  for (std::size_t p = 0; p < frames_at.size(); ++p) {
    const std::size_t st = state_at(p);
    const Layout& L = states[st];
    // The counterfactuals of the spanned poses that end here, composed before this pose's trees (a
    // departed container in one is laid out from the last tree that held it before this pose): one
    // request per root that holds a container the pose touches.
    struct Part {
      std::uint32_t root = 0;
      int before = -1;  // the root's tree in force before this pose
      bool as_left = false;
      Source held;      // where as_left: the entries of the tree that last held it
      Draft draft;
    };
    struct Pending {
      std::uint32_t pose = 0;
      std::vector<Part> parts;
    };
    std::vector<Pending> pending;
    if (is_end(frames_at[p]))
      for (const std::uint32_t k :
           by_end[std::size_t(std::lower_bound(ends.begin(), ends.end(), frames_at[p]) - ends.begin())]) {
        if (counterfactual[k] < 0) continue;
        const Layout& C = states[std::size_t(counterfactual[k])];
        Pending x{k, {}};
        for (const std::uint32_t root : roots_of(C, k)) {
          Part part;
          part.root = root;
          part.before = in_force[root];
          if (C.departed[std::size_t(container_of[root])] && (part.before == -1 || part.before == kAsLeft) &&
              as_left(C, p, root)) {
            const auto [at0, end0] = held(root);
            part.as_left = true;
            part.held = {last_tree_with[root], at0 + 1, end0};
          } else {
            compose(C, p, root, part.draft);
          }
          x.parts.push_back(std::move(part));
        }
        pending.push_back(std::move(x));
      }
    for (std::size_t ci = 0; ci < container_nodes.size(); ++ci)
      if (L.nested[ci]) in_force[container_nodes[ci]] = -1;
    for (const std::uint32_t root : L.roots) {
      std::vector<int> slots;
      gather(L, root, slots, gather);
      const bool fresh = in_force[root] == -1;
      if (!fresh && decided_state[root] == st && std::none_of(slots.begin(), slots.end(), [&](int s) {
            return values[p][std::size_t(s)] != values[decided_p[root]][std::size_t(s)];
          }))
        continue;
      decided_state[root] = st;
      decided_p[root] = p;
      if (L.departed[std::size_t(container_of[root])] && (fresh || in_force[root] == kAsLeft) &&
          as_left(L, p, root)) {
        in_force[root] = kAsLeft;
        continue;
      }
      Tree t;
      t.p = p;
      t.state = st;
      t.root = root;
      t.slots = std::move(slots);
      compose(L, p, root, t.draft);
      t.sig = signature(t.draft, 0, t.draft.size(), false);
      if (in_force[root] >= 0 && trees[std::size_t(in_force[root])].sig == t.sig) continue;
      in_force[root] = int(trees.size());
      for (const Entry& e : t.draft)
        if (e.written) last_tree_with[e.node] = int(trees.size());
      trees.push_back(std::move(t));
    }
    // A counterfactual request is sent only where it differs from the real tree of its root, in
    // force at this pose or just before it.
    for (Pending& x : pending) {
      Counterfactual& c = cf[x.pose];
      for (const std::uint32_t r : roots_of(L, x.pose)) {
        if (in_force[r] >= 0) {
          for (const Entry& e : trees[std::size_t(in_force[r])].draft)
            if (e.written) c.present.push_back(e.node);
        } else if (in_force[r] == kAsLeft) {
          [[maybe_unused]] const auto [at0, end0] = held(r);
          const Draft& dr0 = trees[std::size_t(last_tree_with[r])].draft;
          for (std::size_t e = at0 + 1; e < end0; ++e) c.present.push_back(dr0[e].node);
        }
      }
      for (Part& part : x.parts) {
        if (part.as_left) {
          c.sources.push_back(part.held);
          continue;
        }
        Tree t;
        t.p = p;
        t.real = false;
        t.state = std::size_t(counterfactual[x.pose]);
        t.root = part.root;
        t.draft = std::move(part.draft);
        t.sig = signature(t.draft, 0, t.draft.size(), false);
        int same = -1;
        for (const int r : {in_force[part.root], part.before})
          if (same < 0 && r >= 0 && trees[std::size_t(r)].sig == t.sig) same = r;
        if (same >= 0) {
          c.sources.push_back({same, 0, trees[std::size_t(same)].draft.size()});
          continue;
        }
        c.sources.push_back({int(trees.size()), 0, t.draft.size()});
        trees.push_back(std::move(t));
      }
    }
  }
  if (!ok) return false;
  // A typeset leaf out of its container's flow in a state on screen is drawn, at its own transform,
  // as it is set, which is on one line there: so its kept setting must be that one. One probe per
  // such text, at the first key pose where it is out: the leaf alone in a row with no width, at the
  // em it has in the scene, compared after the call and never written.
  for (const std::uint32_t i : reset) {
    if (setting[i] != layout::Setting::Leaf) continue;
    const std::size_t ci = std::size_t(container_of[std::uint32_t(parent_of(i))]), ii = std::size_t(item_of[i]);
    float em = 0;
    for (const Layout& L : states)
      if (shown(L) && L.leaf_em[ii] > 0) em = L.leaf_em[ii];
    for (std::size_t p = 0; p < frames_at.size(); ++p) {
      const Layout& L = states[state_at(p)];
      if (std::find(L.flow[ci].begin(), L.flow[ci].end(), i) != L.flow[ci].end()) continue;
      const layout::Values constant = [](const Input& in) { return in.constant; };
      Tree t;
      t.p = p;
      t.real = false;
      t.probe = true;
      t.state = state_at(p);
      t.root = i;
      Entry row;
      row.node = i;
      row.css = layout::container_css(Container{}, constant, 1.0, faults);
      t.draft.push_back(std::move(row));
      Entry leaf;
      leaf.node = i;
      leaf.parent = 0;
      leaf.css = layout::item_css(Member{}, false, std::nullopt, constant, 1.0, faults);
      leaf.ask = ask_of[i];
      leaf.scale = em;
      t.draft.push_back(std::move(leaf));
      faults.clear();  // the defaults: nothing the request cannot carry
      trees.push_back(std::move(t));
      break;
    }
  }

  std::deque<std::vector<PldTsLayoutNode>> trees_nodes;
  std::vector<PldTsRequest> requests;
  for (const Tree& t : trees) {
    std::vector<PldTsLayoutNode>& ln = trees_nodes.emplace_back();
    for (const Entry& e : t.draft) {
      PldTsLayoutNode& l =
          ln.emplace_back(PldTsLayoutNode{e.parent, PldTsStr{e.css.data(), e.css.size()}, nullptr, 0, 0, 0});
      if (e.ask >= 0) {
        l.leaf = &asks[std::size_t(e.ask)].request;
        l.flags = PLD_TS_NODE_SCALE;
        l.scale = e.scale;
      } else if (e.baseline) {
        l.flags = PLD_TS_NODE_BASELINE;
        l.baseline = e.below;
      }
    }
    PldTsRequest r{};
    r.kind = PLD_TS_LAYOUT;
    r.nodes = ln.data();
    r.node_count = ln.size();
    requests.push_back(r);
  }

  g_layout_trees.fetch_add(requests.size(), std::memory_order_relaxed);
  detail::Arena arena;
  const std::int32_t status = detail::typeset(requests.data(), requests.size(), &arena.r);
  if (status != PLD_TS_OK || arena.r == nullptr || arena.r->result_count != requests.size()) {
    d.add(detail::code_of(status), std::string("the layout batch failed: ") + detail::status_name(status));
    return false;
  }
  std::vector<std::unique_ptr<S::LayoutBoxT>> boxes;
  std::vector<const S::LayoutBoxT*> last(count, nullptr);
  std::vector<std::vector<std::array<double, 2>>> origin_of(trees.size());  // per tree, per written entry
  std::vector<std::size_t> first_tree(count, 0);  // where a leaf's kept setting was solved
  std::vector<double> first_width(count, 0);       // and the width it was given there
  std::vector<bool> unsettled(count, false);
  for (std::size_t q = 0; q < requests.size(); ++q) {
    const PldTsResult& r = arena.r->results[q];
    const Tree& t = trees[q];
    const Draft& dr = t.draft;
    if (r.status != PLD_TS_OK || r.box_count != dr.size()) {
      at_node(d, pkg, t.root, std::string("the library refused the layout (") + detail::status_name(r.status) +
                                  "): " + std::string(r.message.ptr ? r.message.ptr : "", r.message.len))
          .code = &detail::code_of(r.status);
      ok = false;
      continue;
    }
    // Every solved box, the root's included, finite before any is used: the per-number checks
    // bound what is sent, but the library's sums of them can still overflow its single precision.
    bool finite = true;
    for (std::size_t k = 0; k < dr.size() && finite; ++k) {
      const PldTsLayoutBox& b = r.boxes[k];
      if (std::isfinite(b.left) && std::isfinite(b.top) && std::isfinite(b.width) && std::isfinite(b.height) &&
          !std::isinf(b.baseline))
        continue;
      at_node(d, pkg, dr[k].node,
              "its layout at frame " + std::to_string(frames_at[t.p]) +
                  " overflowed the range of the layout library's single precision (a box that is not finite): "
                  "make its lengths smaller");
      finite = false;
      ok = false;
    }
    if (!finite) continue;
    origin_of[q].resize(dr.size());
    for (std::size_t k = 1; k < dr.size(); ++k) {
      if (!dr[k].written) continue;
      const PldTsLayoutBox& b = r.boxes[k];
      const PldTsLayoutBox& pb = r.boxes[dr[k].parent];
      // In the parent's local coordinates: the request's lengths there are scaled by `ks`, which
      // the evaluator applies as the parent's own scale (and its scaled ancestors').
      const double ks = dr[dr[k].parent].k;
      const double cx = double(pb.left) + double(pb.width) / 2, cy = double(pb.top) + double(pb.height) / 2;
      const double x0 = (double(b.left) - cx) / ks, top = (cy - double(b.top)) / ks;  // y up from the parent's centre
      const double x1 = x0 + double(b.width) / ks, y0 = top - double(b.height) / ks;
      const std::uint32_t node = dr[k].node;
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = node;
      box->frame = frames_at[t.p];
      box->min = std::make_unique<S::Vec2>(x0, y0);
      box->max = std::make_unique<S::Vec2>(x1, top);
      if (container_of[node] >= 0) {
        box->origin = std::make_unique<S::Vec2>((x0 + x1) / 2, (y0 + top) / 2);
        box->baseline = std::isnan(b.baseline) ? y0 : top - double(b.baseline) / ks;
      } else if (dr[k].ask >= 0) {
        // A typeset leaf: its content's origin, the left end of its first baseline, is at
        // (content_left, top + baseline) (PldTsLayoutBox).
        const double oy = (cy - (double(b.top) + double(b.baseline))) / ks;
        box->origin = std::make_unique<S::Vec2>((double(b.content_left) - cx) / ks, oy);
        box->baseline = oy;
        if (!t.real) {
          // a counterfactual's setting is never compared or kept
        } else if (b.content == nullptr) {
          at_node(d, pkg, node, "the library returned no content for it as a leaf of the layout").code =
              &ir::code("TYPESET_INTERNAL");
          ok = false;
        } else if (content[node] == nullptr) {
          content[node] = b.content;
          first_tree[node] = q;
          first_width[node] = double(b.width) / ks;
        } else if (!unsettled[node] && !layout::same_setting(*content[node], *b.content)) {
          // One setting per text: name the width it was given at each pose, every swept input of its
          // root that differs between the two and every declared pose of its tree between them
          // (which of them moved its width is the solve's).
          const Tree& f = trees[first_tree[node]];
          std::vector<int> slots = t.slots;
          for (const int s : f.slots)
            if (std::find(slots.begin(), slots.end(), s) == slots.end()) slots.push_back(s);
          std::vector<std::string> moved;
          for (const int slot : slots)
            if (values[f.p][std::size_t(slot)] != values[t.p][std::size_t(slot)]) {
              const auto& [by, member_name] = owner[std::size_t(slot)];
              moved.push_back(std::string("the ") + member_name + " of node " + std::to_string(by));
            }
          std::vector<std::string> applied;
          for (std::uint32_t k2 = 0; k2 < poses.size(); ++k2) {
            if (!(frames_at[f.p] < poses[k2].end && poses[k2].end <= frames_at[t.p])) continue;
            const auto holds = [&](const Draft& x) {
              return std::any_of(x.begin(), x.end(), [&](const Entry& e) { return e.node == poses[k2].node; });
            };
            if (holds(f.draft) || holds(dr)) applied.push_back(pose_name(k2));
          }
          std::string between;
          if (applied.empty())
            between = moved.empty() ? std::string("a length of the layout changes")
                                    : listed(moved) + (moved.size() > 1 ? " change" : " changes");
          else if (moved.empty())
            between = listed(applied) + (applied.size() > 1 ? " change" : " changes") + " the width it is given";
          else
            between = listed(moved) + (moved.size() > 1 ? " change" : " changes") + ", and " + listed(applied) +
                      (applied.size() > 1 ? " apply" : " applies");
          at_node(d, pkg, node,
                  "the layout sets it on other lines at frame " + std::to_string(frames_at[f.p]) +
                      ", where it is given a width of " + exact(first_width[node]) + ", than at frame " +
                      std::to_string(frames_at[t.p]) + ", where it is given " + exact(double(b.width) / ks) +
                      " (between the two frames " + between +
                      "), and a text has one setting in a scene (one TypesetResult): its wrapping cannot change "
                      "inside one scene yet (C3 V8): keep that width where its lines stay the same, or show the two "
                      "widths in two scenes");
          unsettled[node] = true;
          ok = false;
        }
      } else {
        const Extent& e = extent_in(states[t.state], node);
        box->origin = std::make_unique<S::Vec2>(x0 + e.ox, top - e.oy);
        box->baseline = e.baseline ? top - e.oy : y0;
      }
      origin_of[q][k] = {box->origin->x(), box->origin->y()};
      if (!t.real) continue;
      if (const S::LayoutBoxT* prev = last[node];
          prev && prev->min->x() == box->min->x() && prev->min->y() == box->min->y() &&
          prev->max->x() == box->max->x() && prev->max->y() == box->max->y() &&
          prev->origin->x() == box->origin->x() && prev->origin->y() == box->origin->y() &&
          prev->baseline == box->baseline)
        continue;
      last[node] = box.get();
      boxes.push_back(std::move(box));
    }
  }
  // Each probe's one-line setting against the setting kept.
  for (std::size_t q = 0; q < trees.size(); ++q) {
    const Tree& t = trees[q];
    if (!t.probe || origin_of[q].empty()) continue;  // a refused one is reported above
    const std::uint32_t i = t.root;
    const PldTsLayoutBox& b = arena.r->results[q].boxes[1];
    if (b.content == nullptr) {
      at_node(d, pkg, i, "the library returned no content for it as a leaf of the layout").code =
          &ir::code("TYPESET_INTERNAL");
      ok = false;
    } else if (content[i] != nullptr && !unsettled[i] && !layout::same_setting(*content[i], *b.content)) {
      const Tree& in = trees[first_tree[i]];
      const std::size_t ii = std::size_t(item_of[i]);
      out_of_flow(i, frames_at[t.p], states[t.state].flow_pose[ii], frames_at[in.p],
                  "it is given a width of " + exact(first_width[i]), -1, states[in.state].flow_pose[ii]);
      unsettled[i] = true;
      ok = false;
    }
  }
  if (!ok) return false;
  std::stable_sort(boxes.begin(), boxes.end(), [](const auto& a, const auto& b) {
    return a->node != b->node ? a->node < b->node : a->frame < b->frame;
  });

  // ---------------------------------------------------------------- travels
  std::vector<std::unique_ptr<S::LayoutTravelT>> travel;
  if (std::any_of(poses.begin(), poses.end(), [](const Pose& x) { return x.spanned(); })) {
    // Each node's slots, from its boxes.
    std::vector<std::vector<lp::Slot>> slots(count);
    for (const auto& b : boxes) slots[b->node].push_back({b->frame, b->origin->x(), b->origin->y()});
    // The origin in force at a frame (the first before the first), or none; with `before`, only a
    // slot it held before that frame.
    const auto origin_at = [&](std::uint32_t node, std::int64_t frame,
                               bool before) -> std::optional<std::array<double, 2>> {
      const auto& s = slots[node];
      auto next = std::upper_bound(s.begin(), s.end(), before ? frame - 1 : frame,
                                   [](std::int64_t f, const lp::Slot& x) { return f < x.frame; });
      if (next == s.begin()) {
        if (before || s.empty()) return std::nullopt;
        return std::array<double, 2>{next->x, next->y};
      }
      return std::array<double, 2>{std::prev(next)->x, std::prev(next)->y};
    };
    // The nodes each spanned pose moves: a box at its end whose origin there differs from the one
    // its counterfactual gives (its box there, else the slot it held before the end).
    std::vector<std::vector<lp::Span>> spans(count);
    std::vector<std::size_t> moves(poses.size(), 0);
    for (std::uint32_t k = 0; k < poses.size(); ++k) {
      const Counterfactual& c = cf[k];
      std::map<std::uint32_t, std::array<double, 2>> there;
      for (const Source& src : c.sources) {
        const Draft& dr = trees[std::size_t(src.tree)].draft;
        for (std::size_t e = src.begin; e < src.end; ++e)
          if (dr[e].written) there[dr[e].node] = origin_of[std::size_t(src.tree)][e];
      }
      std::set<std::uint32_t> seen;
      for (const std::uint32_t n : c.present) {
        if (!seen.insert(n).second) continue;
        const std::optional<std::array<double, 2>> at_end = origin_at(n, poses[k].end, false);
        const auto it = there.find(n);
        const std::optional<std::array<double, 2>> without =
            it != there.end() ? std::optional<std::array<double, 2>>(it->second) : origin_at(n, poses[k].end, true);
        if (!at_end || !without || *at_end == *without) continue;
        spans[n].push_back({poses[k].start, poses[k].end, poses[k].rate, k});
        ++moves[k];
      }
    }
    // How far a span has carried a node at a frame: its rate, through the stage's one expression
    // graph, at the progress p of the frame's start over the span's.
    std::map<std::uint32_t, std::optional<eval::Program>> rates;
    const lp::Reached reached = [&](const lp::Span& s, std::int64_t at) -> double {
      const std::int64_t t0 = grid.frame_start(s.start), t1 = grid.frame_start(s.end), t = grid.frame_start(at);
      const double progress = at >= s.end ? 1.0 : double(t - t0) / double(t1 - t0);
      if (s.rate == lp::kLinear) return progress;
      auto [it, fresh] = rates.try_emplace(s.rate);
      if (fresh) {
        std::string error;
        const std::uint32_t out[1] = {s.rate};
        it->second = eval::Program::compile(graph(), out, 1, 0, error);
        if (!it->second) {
          at_pose(s.pose, ir::code("LAYOUT_UNSUPPORTED"), poses[s.pose].node,
                  pose_name(s.pose) + ": its rate does not compile: " + error);
          ok = false;
        }
      }
      if (!it->second) return progress;
      double r = 0;
      const double param[1] = {progress};
      it->second->evaluate(eval::Point{eval::FrameGrid::seconds(t), {}, param, {}}, std::span<double>(&r, 1));
      return r;
    };
    std::vector<std::size_t> absorbed_count(poses.size(), 0);
    std::vector<std::set<std::uint32_t>> absorbed_by(poses.size());  // the poses whose spans govern its frames
    for (std::uint32_t n = 0; n < count; ++n) {
      if (spans[n].empty()) continue;
      std::vector<lp::Absorbed> absorbed;
      const std::vector<lp::Governing> gov = lp::governing(spans[n], absorbed);
      // An absorbed span's frames are governed by the stretches that meet them (one span that takes
      // over from another inside them governs there too).
      for (const lp::Absorbed& a : absorbed) {
        const lp::Span& x = spans[n][a.span];
        ++absorbed_count[x.pose];
        for (const lp::Governing& g : gov)
          if (g.start < x.end && g.until > x.start) absorbed_by[x.pose].insert(spans[n][g.span].pose);
      }
      for (const lp::Travel& x : lp::travels(slots[n], spans[n], gov, reached)) {
        // A take-over's point is where the span cut short had carried the node, from its rate.
        if (x.carried >= 0 && !(std::isfinite(x.from[0]) && std::isfinite(x.from[1]))) {
          const std::uint32_t k = spans[n][std::size_t(x.carried)].pose;
          if (once(poses[k].node, "take-over " + std::to_string(k) + " " + std::to_string(x.start)))
            at_pose(k, ir::code("LAYOUT_UNSUPPORTED"), n,
                    pose_name(k) + ": its rate is not a finite number at frame " + std::to_string(x.start) +
                        ", where another span takes over the nodes it moves, so the point it has carried them to "
                        "there is not a point: give it a rate that is finite over its span");
          ok = false;
          continue;
        }
        auto row = std::make_unique<S::LayoutTravelT>();
        row->node = n;
        row->start = x.start;
        row->end = x.end;
        row->until = x.until;
        row->from = std::make_unique<S::Vec2>(x.from[0], x.from[1]);
        row->to = std::make_unique<S::Vec2>(x.to[0], x.to[1]);
        row->rate = x.rate;
        travel.push_back(std::move(row));
      }
    }
    if (!ok) return false;
    // A span that moves no node, or that governs none of the nodes its pose moves, shows nothing of
    // its own.
    const auto span_of = [&](std::uint32_t k) {
      return "frames " + std::to_string(poses[k].start) + " to " + std::to_string(poses[k].end);
    };
    for (std::uint32_t k = 0; k < poses.size(); ++k) {
      if (!poses[k].spanned()) continue;
      if (moves[k] == 0) {
        at_pose(k, ir::code("LAYOUT_SPAN_MOVES_NOTHING"), poses[k].node,
                pose_name(k) + ": it declares a span, " + span_of(k) +
                    ", and moves no node: with it left out of frame " + std::to_string(poses[k].end) +
                    " (every other pose that ends there applied) every node sits where it sits with it, so "
                    "nothing travels over the span and what changes there steps at its end. Give it no span, or "
                    "check which pose of that end makes the change");
      } else if (absorbed_count[k] == moves[k]) {
        // "of A, frames a to b", "of A, ..., and of B, ...", "of A, ..., of B, ..., and of C, ...".
        const std::vector<std::uint32_t> governs(absorbed_by[k].begin(), absorbed_by[k].end());
        const bool one = governs.size() == 1;
        std::string by;
        for (std::size_t m = 0; m < governs.size(); ++m)
          by += std::string(m == 0 ? "of " : m + 1 == governs.size() ? ", and of " : ", of ") + pose_name(governs[m]) +
                ", " + span_of(governs[m]);
        at_pose(k, ir::code("LAYOUT_SPAN_ABSORBED"), poses[k].node,
                pose_name(k) + ": its span, " + span_of(k) + ", governs none of the nodes this pose moves: over its "
                    "frames they are governed by the span" + (one ? " " : "s ") + by +
                    " (at a frame inside several spans the one that ends last governs, then the one that starts "
                    "first, then the first declared), and travel over " + (one ? "it" : "them") +
                    " to slots that include this pose, so this span shows nothing of its own. End it after " +
                    (one ? "the other one" : "the others") + ", or give it no span");
      }
    }
  }

  // A re-set text's frame units per unit of its content: a leaf's content is in the tree's em at its
  // scale, so its font size over the scale as sent (its own rounding to single precision cancels);
  // a text set alone is in em, at its font size.
  std::vector<double> units(count, 0);
  for (const std::uint32_t i : reset) {
    const double size = asks[std::size_t(ask_of[i])].size;
    if (content[i] == nullptr) {  // every re-set text is in a tree on screen
      at_node(d, pkg, i, "the layout set it in no tree on screen").code = &ir::code("TYPESET_INTERNAL");
      ok = false;
      continue;
    }
    units[i] = size;
    if (setting[i] == layout::Setting::Leaf)
      for (const Layout& L : states)
        if (const float em = L.leaf_em[std::size_t(item_of[i])]; shown(L) && em > 0) units[i] = size / double(em);
  }
  if (!ok) return false;

  S::ScenePackageT& object = build.object();
  if (!object.baked) object.baked = std::make_unique<S::BakedT>();
  object.baked->layout = std::move(boxes);
  if (!poses.empty()) object.baked->layout_travel = std::move(travel);
  // The re-set texts' results replace the typeset stage's (typeset_call.h), after the stage's last
  // read of the package's view, which object() invalidated.
  for (const std::uint32_t i : reset)
    if (!detail::rewrite_typeset_result(build, i, setting[i] == layout::Setting::Leaf ? *arena.r : *alone.r,
                                        *content[i], units[i], d))
      ok = false;
  return ok;
}

}  // namespace palladion::daemon::jobs
