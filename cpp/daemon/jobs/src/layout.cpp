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
// - A node has one TypesetResult, so a text has one setting in a scene: where two poses of its
//   root set it on other lines (any difference in what its result would hold), it is refused,
//   naming the text, the two frames and the swept member that moved its width.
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
//   container of its own, placed by its own transform.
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
// Key poses: frame 0, then every frame at which a length of the layout (a container's gap,
// padding, column_gap, row_gap, width or height; an item's basis, width or height) takes a new
// value: they are Values that may depend on time (a runtime input cannot reach them: the
// validator refuses it at a baked sink), so the stage evaluates them at the start of every frame.
// Items' extents do not change over time: only constant base values are measured. Each root
// container is solved at frame 0 and at each key pose where a length of its own subtree (its
// containers' and their items') changes, all in one counted call to the library, so a root whose
// inputs hold still is solved once however many other roots move. A pose's boxes step at its
// frame; motion between poses is V8's declared span (C3 Z6), not this stage's. An item's box is
// written at a pose only where it differs from the item's previous one.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/time.h"
#include "layout_css.h"
#include "layout_items.h"
#include "layout_text.h"
#include "typeset_call.h"

namespace palladion::daemon::jobs {

namespace {
std::atomic<std::uint64_t> g_layout_trees{0};
}  // namespace

std::uint64_t layout_trees() { return g_layout_trees.load(std::memory_order_relaxed); }

namespace S = palladion::schema;

namespace {

using layout::at_node;
using layout::Container;
using layout::Extent;
using layout::Input;
using layout::Member;

// The typesetting interface's range for a scale (PLD_TS_NODE_SCALE), which bounds the product
// of nested containers' scales.
constexpr double kMinScale = 1.0 / 65536, kMaxScale = 65536;

// One solved pose of one root container: the request's nodes and their package nodes.
struct Tree {
  std::int64_t frame = 0;
  std::vector<std::uint32_t> nodes;  // package node of each request node, root first
  std::vector<std::uint32_t> parent; // request node's parent, PLD_TS_NONE for the root
  std::vector<double> scale;         // lengths of the request in the node's own coordinates
  std::size_t pose = 0;              // index into the key poses
  std::size_t root = 0;              // index into the roots' swept inputs
};

// A size of the layout, checked finite and not negative at every key pose.
struct Size {
  Input in;
  std::uint32_t node;
  const char* member;
};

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

  std::vector<int> container_of(count, -1);  // index into `containers`
  std::vector<Container> containers;
  std::vector<std::uint32_t> outputs;  // the swept program's outputs, in slot order
  std::vector<std::pair<std::uint32_t, const char*>> owner;  // each slot's node and member
  std::vector<Size> sizes;
  std::vector<bool> areas_refused(count, false);  // a grid whose areas are refused
  bool ok = true;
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
        in.slot = int(outputs.size());
        outputs.push_back(o->Get(0));
        owner.emplace_back(node, member);
      }
    } else if (type != S::Value::NONE) {
      at_node(d, pkg, node, std::string(member) + " is a length: a constant or an expression of time");
      ok = false;
    }
    return in;
  };
  auto size = [&](S::Value type, const void* value, std::uint32_t node, const char* member) -> Input {
    const Input in = input(type, value, node, member);
    if (in.present) sizes.push_back({in, node, member});
    return in;
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node* n = nodes->Get(i);
    Container c;
    c.node = i;
    if (const S::FlexContainer* f = n->kind_as_FlexContainer()) {
      c.direction = f->direction();
      c.wrap = f->wrap();
      c.align = f->align();
      c.justify = f->justify();
      c.a = input(f->gap_type(), f->gap(), i, "FlexContainer.gap");
      c.b = input(f->padding_type(), f->padding(), i, "FlexContainer.padding");
      c.width = size(f->width_type(), f->width(), i, "FlexContainer.width");
      c.height = size(f->height_type(), f->height(), i, "FlexContainer.height");
    } else if (const S::GridContainer* g = n->kind_as_GridContainer()) {
      c.grid = true;
      c.columns = std::max<std::uint32_t>(1, g->columns());
      c.rows = g->rows();
      c.a = input(g->column_gap_type(), g->column_gap(), i, "GridContainer.column_gap");
      c.b = input(g->row_gap_type(), g->row_gap(), i, "GridContainer.row_gap");
      c.width = size(g->width_type(), g->width(), i, "GridContainer.width");
      c.height = size(g->height_type(), g->height(), i, "GridContainer.height");
      c.padding = size(g->padding_type(), g->padding(), i, "GridContainer.padding");
      c.column_tracks = g->column_tracks();
      c.row_tracks = g->row_tracks();
      c.align = g->align();
      c.justify_items = g->justify_items();
      if (g->areas() && g->areas()->size()) {
        std::vector<std::string> rows;
        for (const auto* row : *g->areas()) rows.push_back(row->str());
        if (const std::optional<std::string> wrong = layout::check_areas(rows, c.areas)) {
          areas_invalid(d, pkg, i, "its areas are not CSS grid-template-areas: " + *wrong);
          ok = false;
          areas_refused[i] = true;
        }
      }
    } else {
      continue;
    }
    container_of[i] = int(containers.size());
    containers.push_back(std::move(c));
  }
  if (containers.empty()) return ok;

  // Each item's members, read only under a container.
  std::vector<std::vector<std::uint32_t>> children(count);
  std::vector<Member> member(count);
  std::vector<const S::LayoutItem*> stated(count, nullptr);
  for (std::uint32_t i = 1; i < count; ++i) {
    const int p = nodes->Get(i)->parent();
    if (p < 0) continue;
    children[std::uint32_t(p)].push_back(i);
    if (container_of[std::uint32_t(p)] < 0) continue;
    const S::LayoutItem* item = nodes->Get(i)->layout_item();
    if (!item) continue;
    stated[i] = item;
    Member& m = member[i];
    m.in_flow = item->in_flow();
    m.order = item->order();
    m.grow = item->grow();
    m.shrink = item->shrink();
    m.align_self = item->align_self();
    m.justify_self = item->justify_self();
    m.column = item->column();
    m.row = item->row();
    m.column_span = item->column_span();
    m.row_span = item->row_span();
  }
  // A container's items in the flow, in the flow's order: by `order`, then node order.
  auto nested = [&](std::uint32_t i) {
    const int p = nodes->Get(i)->parent();
    return container_of[i] >= 0 && p >= 0 && container_of[std::uint32_t(p)] >= 0 && member[i].in_flow;
  };
  std::vector<std::vector<std::uint32_t>> flow(count);
  for (const Container& c : containers) {
    for (const std::uint32_t i : children[c.node])
      if (member[i].in_flow) flow[c.node].push_back(i);
    std::stable_sort(flow[c.node].begin(), flow[c.node].end(),
                     [&](std::uint32_t x, std::uint32_t y) { return member[x].order < member[y].order; });
  }
  // An item's lengths and its area, only where a declaration reads them (an item in the flow:
  // basis in a flex container, width and height on a leaf, the area in a grid), so an unread
  // member is not swept, checked or counted in a key pose.
  for (const Container& c : containers)
    for (const std::uint32_t i : flow[c.node]) {
      const S::LayoutItem* item = stated[i];
      if (!item) continue;
      Member& m = member[i];
      if (!c.grid) m.basis = size(item->basis_type(), item->basis(), i, "LayoutItem.basis");
      if (container_of[i] < 0) {
        m.width = size(item->width_type(), item->width(), i, "LayoutItem.width");
        m.height = size(item->height_type(), item->height(), i, "LayoutItem.height");
      }
      if (c.grid && item->area() && !areas_refused[c.node]) {
        if (const auto named = c.areas.named.find(item->area()->string_view()); named != c.areas.named.end())
          m.area = named->second;
        if (!m.area) {
          areas_invalid(d, pkg, i,
                        "its LayoutItem.area \"" + item->area()->str() + "\" is not a name of its grid's areas (node " +
                            std::to_string(c.node) + "): name one of them, or place it by column and row");
          ok = false;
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
  std::vector<bool> fractional(count, false);
  for (const Container& c : containers) {
    if (c.grid || flow[c.node].size() < 2) continue;
    const auto below_one = [](double v) { return v > 0 && v < 1; };
    for (const std::uint32_t i : flow[c.node])
      if (below_one(member[i].grow) || below_one(member[i].shrink)) fractional[c.node] = true;
  }
  // The wrap warning is for a container nothing can give a main size: one that is not an item in
  // another container's flow and states none of its own.
  for (const Container& c : containers) {
    const bool row = c.direction == S::FlexDirection::Row;
    if (!c.grid && c.wrap && !nested(c.node) && !(row ? c.width.present : c.height.present))
      at_node(d, pkg, c.node,
              std::string("wrap=True wraps at a stated size on the main axis, and this ") + (row ? "row" : "column") +
                  " states no " + (row ? "width" : "height") +
                  " and is no container's item: it sizes to its items and does not wrap")
          .code = &ir::code("FLEX_WRAP_NO_WIDTH");
  }

  // The package's expression graph, built here once for whatever the stage evaluates.
  std::optional<eval::Graph> graph_store;
  auto graph = [&]() -> const eval::Graph& {
    if (!graph_store) graph_store = eval::from_schema(pkg.composition()->expr());
    return *graph_store;
  };

  // Items' extents.
  layout::Items items(build, graph);
  std::vector<Extent> extent(count);
  std::vector<double> scale(count, 1);  // a nested container's own uniform scale
  for (const Container& c : containers)
    for (const std::uint32_t i : flow[c.node]) {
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
  if (!ok) return false;
  // The product of the scales from a root container down to each nested container (`product`, 1 at
  // a root: what every length of the request is multiplied by in its coordinates) stays in the
  // typesetting interface's range for a scale: beyond it a request's lengths round to nothing
  // (or overflow) and the boxes divided back lose their offsets in the library's single
  // precision.
  std::vector<double> product(count, 1);
  for (const Container& root : containers) {
    if (nested(root.node)) continue;
    auto walk = [&](std::uint32_t node, double k, auto& self) -> void {
      for (const std::uint32_t i : flow[node]) {
        if (container_of[i] < 0) continue;
        const double ki = k * scale[i];
        if (!(ki >= kMinScale && ki <= kMaxScale)) {
          char product[32];
          std::snprintf(product, sizeof product, "%g", ki);
          at_node(d, pkg, i,
                  std::string("the scales of this container and of the nested containers above it multiply to ") +
                      product +
                      ", outside the range the layout takes for a container's scale, 2^-16 to 2^16 (the "
                      "typesetting interface's range for a scale): scale its items instead, or place it outside "
                      "the layout");
          ok = false;
          continue;
        }
        product[i] = ki;
        self(i, ki, self);
      }
    };
    walk(root.node, 1.0, walk);
  }
  if (!ok) return false;

  // Which texts a width can reach (layout_text.h), from each root container down its flow, and how
  // each is set again. What a re-set cannot honour is refused here, naming the text: Glyph
  // children, a height beside a turned text's width, a leaf's scale the request cannot carry.
  std::vector<layout::Setting> setting(count, layout::Setting::Box);
  std::vector<std::uint32_t> reset;      // the texts set again, in node order
  std::deque<detail::TypesetAsk> asks;   // never moved from: a leaf's request points into its ask
  std::vector<int> ask_of(count, -1);
  std::vector<float> leaf_scale(count, 0);  // a leaf's PLD_TS_NODE_SCALE, its em in the tree's
  std::vector<std::optional<layout::Giver>> reached(count);
  for (const Container& root : containers) {
    if (nested(root.node)) continue;
    reached[root.node] = layout::reach(root, nullptr, nullptr, std::nullopt);
    auto walk = [&](std::uint32_t node, auto& self) -> void {
      const Container& c = containers[std::size_t(container_of[node])];
      for (const std::uint32_t i : flow[node]) {
        if (container_of[i] >= 0) {
          reached[i] = layout::reach(containers[std::size_t(container_of[i])], &member[i], &c, reached[node]);
          self(i, self);
          continue;
        }
        const layout::TextSetting set = layout::text_setting(i, extent[i], member[i], c, reached[node]);
        if (set.setting == layout::Setting::Box) continue;
        if (std::any_of(children[i].begin(), children[i].end(),
                        [&](std::uint32_t k) { return nodes->Get(k)->kind_type() == S::NodeKind::Glyph; })) {
          at_node(d, pkg, i,
                  "it declares Glyph children, and the build sets it again at the width " + layout::named(i, *set.by) +
                      " gives it, which can put its glyphs on other lines than the ones they were declared from; "
                      "binding Glyph children to a text set again is not built yet (C3 V2): remove its Glyph "
                      "children, or the member that gives it a width");
          ok = false;
          continue;
        }
        if (set.setting == layout::Setting::StatedWidth && member[i].height.present) {
          at_node(d, pkg, i,
                  "its LayoutItem.height is stated beside its LayoutItem.width, and it is turned, stretched or "
                  "mirrored (its measured linear part is no positive uniform scale): such a text is wrapped at its "
                  "width along its own axis, before its transform, and placed by the box of its transformed extent, "
                  "so a height would lie in another frame than the width: state LayoutItem.width only");
          ok = false;
          continue;
        }
        std::optional<detail::TypesetAsk> ask = detail::typeset_ask(pkg, i);
        if (!ask) {  // the typeset stage set every Text it reached; this one it did not
          at_node(d, pkg, i, "the typeset stage did not set it, so the layout cannot set it again at a width");
          ok = false;
          continue;
        }
        if (set.setting == layout::Setting::Leaf) {
          const double em = ask->size * extent[i].scale * product[node];
          const float sent = float(em);
          if (!(double(sent) >= kMinScale && double(sent) <= kMaxScale)) {
            char text[32];
            std::snprintf(text, sizeof text, "%g", em);
            at_node(d, pkg, i,
                    std::string("its font size, its own scale and the scales of the containers above it multiply to ") +
                        text +
                        ", its em in the layout's request, outside the range the layout takes for a text's scale, "
                        "2^-16 to 2^16 (the typesetting interface's range for a scale): set it at another font size "
                        "or scale, or state none of the members that give it a width");
            ok = false;
            continue;
          }
          leaf_scale[i] = sent;
        }
        setting[i] = set.setting;
        ask_of[i] = int(asks.size());
        asks.push_back(*ask);
        reset.push_back(i);
      }
    };
    walk(root.node, walk);
  }
  if (!ok) return false;
  std::sort(reset.begin(), reset.end());

  // Key poses: frame 0 and every frame at which a swept input changes.
  std::vector<std::int64_t> poses{0};
  std::vector<std::vector<double>> values(1);
  if (!outputs.empty()) {
    std::string error;
    std::optional<eval::Program> program = eval::Program::compile(graph(), outputs, 0, 0, error);
    if (!program) {
      at_node(d, pkg, containers.front().node, "a length of the layout does not compile: " + error);
      return false;
    }
    const eval::FrameGrid grid(pkg.frame_rate()->num(), pkg.frame_rate()->den());
    std::int64_t frames = 1;
    if (const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
        solved && pkg.composition()->timing() && pkg.composition()->timing()->root() < solved->size())
      frames = std::max<std::int64_t>(1, solved->Get(pkg.composition()->timing()->root())->end());
    std::vector<double> v(outputs.size());
    for (std::int64_t f = 0; f < frames; ++f) {
      program->evaluate(eval::Point{eval::FrameGrid::seconds(grid.frame_start(f)), {}, {}, {}}, v);
      if (f == 0) {
        values[0] = v;
      } else if (v != values.back()) {
        poses.push_back(f);
        values.push_back(v);
      }
    }
  }
  auto value = [&](const Input& in, std::size_t pose) {
    return in.slot >= 0 ? values[pose][std::size_t(in.slot)] : in.constant;
  };
  // A size is finite and not negative at every pose (between poses it holds).
  for (const Size& s : sizes)
    for (std::size_t pose = 0; pose < (s.in.slot >= 0 ? poses.size() : 1); ++pose)
      if (const double v = value(s.in, pose); !(std::isfinite(v) && v >= 0)) {
        char text[64];
        std::snprintf(text, sizeof text, "%g", v);
        at_node(d, pkg, s.node,
                std::string("its ") + s.member + " is " + text + " at frame " + std::to_string(poses[pose]) +
                    ", and a size of the layout is finite and not negative");
        ok = false;
        break;
      }
  if (!ok) return false;

  // A turned, stretched or mirrored text that states a width is set alone at it, along its own
  // axis, before the layout's request is composed (that setting's extent is its size there): one
  // more counted call, made only in a build that holds such a text, one batch for all of them, one
  // request per value its width takes over the key poses. Every value must set it alike.
  detail::Arena alone;  // read until the rewrites at the end
  std::vector<const PldTsContent*> content(count, nullptr);  // the setting each re-set text keeps
  {
    struct Asked {
      std::uint32_t node;
      std::size_t pose;
      double width;
    };
    std::vector<Asked> asked;
    std::vector<PldTsRequest> batch;
    for (const std::uint32_t i : reset) {
      if (setting[i] != layout::Setting::StatedWidth) continue;
      const detail::TypesetAsk& a = asks[std::size_t(ask_of[i])];
      const Input& w = member[i].width;
      std::set<double> seen;
      for (std::size_t pose = 0; pose < (w.slot >= 0 ? poses.size() : 1); ++pose) {
        const double v = value(w, pose);
        if (!seen.insert(v).second) continue;
        const float wrap = float(v / a.size);  // in its own em
        if (v == 0 || !(wrap > 0) || !std::isfinite(wrap)) {
          char text[32];
          std::snprintf(text, sizeof text, "%g", v);
          const std::string at = std::string("its LayoutItem.width is ") + text + " at frame " +
                                 std::to_string(poses[pose]) + ", and it is turned, stretched or mirrored, so it is "
                                                               "set alone at that width along its own axis, ";
          at_node(d, pkg, i,
                  at + (v == 0 ? "where the typesetting library reads a width of 0 as one line: state a positive "
                                 "width, or none"
                               : "and that width over its font size is a wrap width the typesetting request cannot "
                                 "carry in single precision: state another width, or none"));
          ok = false;
          break;
        }
        PldTsRequest q = a.request;
        q.wrap_width = wrap;
        batch.push_back(q);
        asked.push_back({i, pose, v});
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
          char a[32], b[32];
          std::snprintf(a, sizeof a, "%g", f.width);
          std::snprintf(b, sizeof b, "%g", x.width);
          at_node(d, pkg, x.node,
                  std::string("its own LayoutItem.width is ") + a + " at frame " + std::to_string(poses[f.pose]) +
                      " and " + b + " at frame " + std::to_string(poses[x.pose]) +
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

  // The requests: per root container, one tree at each of its own key poses (frame 0 and each
  // pose at which a length of its own subtree changes); a root whose inputs hold still is solved
  // once, however many other roots move.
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
  std::deque<std::string> styles;
  std::deque<std::vector<PldTsLayoutNode>> trees_nodes;
  std::vector<PldTsRequest> requests;
  std::vector<Tree> trees;
  std::vector<std::vector<int>> root_slots;  // per root, the swept inputs of its subtree
  for (const Container& root : containers) {
    if (nested(root.node)) continue;
    std::vector<int> slots;  // the swept inputs of this root's containers and their items
    auto gather = [&](std::uint32_t node, auto& self) -> void {
      const Container& c = containers[std::size_t(container_of[node])];
      for (const Input* in : {&c.a, &c.b, &c.padding, &c.width, &c.height})
        if (in->slot >= 0) slots.push_back(in->slot);
      for (const std::uint32_t k : flow[node]) {
        // A text set alone at its stated width does not send that width: its setting is the same
        // at every pose.
        const bool sent = setting[k] != layout::Setting::StatedWidth;
        for (const Input* in : {&member[k].basis, &member[k].width, &member[k].height})
          if (in->slot >= 0 && (sent || in != &member[k].width)) slots.push_back(in->slot);
        if (container_of[k] >= 0) self(k, self);
      }
    };
    gather(root.node, gather);
    root_slots.push_back(slots);
    std::size_t kept = 0;
    for (std::size_t pose = 0; pose < poses.size(); ++pose) {
      if (pose > 0 && std::none_of(slots.begin(), slots.end(), [&](int s) {
            return values[pose][std::size_t(s)] != values[kept][std::size_t(s)];
          }))
        continue;
      kept = pose;
      const layout::Values at = [&](const Input& in) { return value(in, pose); };
      Tree t;
      t.frame = poses[pose];
      t.pose = pose;
      t.root = root_slots.size() - 1;
      std::vector<PldTsLayoutNode>& ln = trees_nodes.emplace_back();
      // `k`: the product of the scales of the nested containers from the root down to this
      // node's own coordinates (a container's own scale included), by which every length of
      // the request is multiplied there.
      auto add = [&](std::uint32_t node, std::uint32_t parent, std::string css, double k, auto& self) -> void {
        const std::string& s = styles.emplace_back(std::move(css));
        const std::uint32_t me = std::uint32_t(t.nodes.size());
        t.nodes.push_back(node);
        t.parent.push_back(parent);
        t.scale.push_back(k);
        PldTsLayoutNode& l = ln.emplace_back(PldTsLayoutNode{parent, PldTsStr{s.data(), s.size()}, nullptr, 0, 0, 0});
        if (leaf_scale[node] > 0) {  // a typeset leaf, set by the library at its solved width
          l.leaf = &asks[std::size_t(ask_of[node])].request;
          l.flags = PLD_TS_NODE_SCALE;
          l.scale = leaf_scale[node];
        } else if (container_of[node] < 0 && extent[node].baseline) {
          l.flags = PLD_TS_NODE_BASELINE;
          l.baseline = float(extent[node].oy * k);
        }
        if (const int c = container_of[node]; c >= 0) {
          const bool grid = containers[std::size_t(c)].grid;
          const Container& self_c = containers[std::size_t(c)];
          // LAYOUT-LIBRARY-LIMIT (deleted when the library's fix is on trunk): the library's
          // dispatch (rust/palladion_typeset/src/boxtree.rs, child_layout) lays a childless node
          // out as a leaf, which takes its stated width, height and padding but no tracks, so a
          // nested grid with no item in its flow reserves no room for the tracks of an axis whose
          // size it does not state. Per axis: column tracks without a width, row tracks without a
          // height. A count of columns or rows, or areas alone, are auto tracks, which an empty
          // grid sizes to zero either way; a root grid has no box of its own.
          if (self_c.grid && parent != PLD_TS_NONE && flow[node].empty()) {
            const bool columns = self_c.column_tracks && self_c.column_tracks->size() && !self_c.width.present;
            const bool rows = self_c.row_tracks && self_c.row_tracks->size() && !self_c.height.present;
            if ((columns || rows) && faulted.emplace(node, "empty grid tracks").second) {
              const std::string size = columns && rows ? "width and height" : columns ? "width" : "height";
              at_node(d, pkg, node,
                      std::string("it states ") + (columns && rows ? "column and row" : columns ? "column" : "row") +
                          " tracks without its " + size + " and has no item in its flow at frame " +
                          std::to_string(t.frame) +
                          ", and the layout library lays a nested grid with no item out as if it had no tracks (a "
                          "limit of the library): state the grid's " + size + ", or keep an item in its flow");
              ok = false;
            }
          }
          if (fractional[node] && std::strtod(layout::em(at(self_c.a) * k, k).c_str(), nullptr) != 0 &&
              faulted.emplace(node, "fractional factors").second) {
            at_node(d, pkg, node,
                    "one of its items has a grow or shrink factor above 0 and below 1, beside a gap at frame " +
                        std::to_string(t.frame) +
                        ", which the layout library can lay out wrongly (a limit of the library: it takes the gap "
                        "from the free space twice when a line's unfrozen factors sum below 1): with a gap, write "
                        "whole factors (0, or 1 and above), or set the gap to 0 and space the items by padding or a "
                        "nested container");
            ok = false;
          }
          for (const std::uint32_t i : flow[node]) {
            if (container_of[i] >= 0) {
              const Container& ic = containers[std::size_t(container_of[i])];
              const double ki = k * scale[i];
              std::string css = layout::container_css(ic, at, ki, faults) + "; " +
                                layout::item_css(member[i], grid, std::nullopt, at, k, faults);
              report(i, t.frame);
              self(i, me, std::move(css), ki, self);
            } else if (setting[i] == layout::Setting::Leaf) {  // no measured size: the library's
              std::string css = layout::item_css(member[i], grid, std::nullopt, at, k, faults);
              report(i, t.frame);
              self(i, me, std::move(css), k, self);
            } else {
              const std::array<double, 2> box{extent[i].w * k, extent[i].h * k};
              layout::Member unsized;  // a text set alone: its stated width is its wrap width, not its box
              if (setting[i] == layout::Setting::StatedWidth) {
                unsized = member[i];
                unsized.width = {};
              }
              std::string css = layout::item_css(setting[i] == layout::Setting::StatedWidth ? unsized : member[i],
                                                 grid, box, at, k, faults);
              report(i, t.frame);
              self(i, me, std::move(css), k, self);
            }
          }
        }
      };
      std::string css = layout::container_css(root, at, 1.0, faults);
      report(root.node, t.frame);
      add(root.node, PLD_TS_NONE, std::move(css), 1.0, add);
      PldTsRequest r{};
      r.kind = PLD_TS_LAYOUT;
      r.nodes = ln.data();
      r.node_count = ln.size();
      requests.push_back(r);
      trees.push_back(std::move(t));
    }
  }

  if (!ok) return false;
  g_layout_trees.fetch_add(requests.size(), std::memory_order_relaxed);
  detail::Arena arena;
  const std::int32_t status = detail::typeset(requests.data(), requests.size(), &arena.r);
  if (status != PLD_TS_OK || arena.r == nullptr || arena.r->result_count != requests.size()) {
    d.add(detail::code_of(status), std::string("the layout batch failed: ") + detail::status_name(status));
    return false;
  }
  std::vector<std::unique_ptr<S::LayoutBoxT>> boxes;
  std::vector<const S::LayoutBoxT*> last(count, nullptr);
  std::vector<std::size_t> first_tree(count, 0);  // where a leaf's kept setting was solved
  std::vector<double> first_width(count, 0);       // and the width it was given there
  std::vector<bool> unsettled(count, false);
  for (std::size_t q = 0; q < requests.size(); ++q) {
    const PldTsResult& r = arena.r->results[q];
    const Tree& t = trees[q];
    if (r.status != PLD_TS_OK || r.box_count != t.nodes.size()) {
      at_node(d, pkg, t.nodes[0], std::string("the library refused the layout (") + detail::status_name(r.status) +
                                      "): " + std::string(r.message.ptr ? r.message.ptr : "", r.message.len))
          .code = &detail::code_of(r.status);
      ok = false;
      continue;
    }
    // Every solved box, the root's included, finite before any is used: the per-number checks
    // bound what is sent, but the library's sums of them can still overflow its single precision.
    bool finite = true;
    for (std::size_t k = 0; k < t.nodes.size() && finite; ++k) {
      const PldTsLayoutBox& b = r.boxes[k];
      if (std::isfinite(b.left) && std::isfinite(b.top) && std::isfinite(b.width) && std::isfinite(b.height) &&
          !std::isinf(b.baseline))
        continue;
      at_node(d, pkg, t.nodes[k],
              "its layout at frame " + std::to_string(t.frame) +
                  " overflowed the range of the layout library's single precision (a box that is not finite): "
                  "make its lengths smaller");
      finite = false;
      ok = false;
    }
    if (!finite) continue;
    for (std::size_t k = 1; k < t.nodes.size(); ++k) {
      const PldTsLayoutBox& b = r.boxes[k];
      const PldTsLayoutBox& pb = r.boxes[t.parent[k]];
      // In the parent's local coordinates: the request's lengths there are scaled by `ks`, which
      // the evaluator applies as the parent's own scale (and its scaled ancestors').
      const double ks = t.scale[t.parent[k]];
      const double cx = double(pb.left) + double(pb.width) / 2, cy = double(pb.top) + double(pb.height) / 2;
      const double x0 = (double(b.left) - cx) / ks, top = (cy - double(b.top)) / ks;  // y up from the parent's centre
      const double x1 = x0 + double(b.width) / ks, y0 = top - double(b.height) / ks;
      const std::uint32_t node = t.nodes[k];
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = node;
      box->frame = t.frame;
      box->min = std::make_unique<S::Vec2>(x0, y0);
      box->max = std::make_unique<S::Vec2>(x1, top);
      if (container_of[node] >= 0) {
        box->origin = std::make_unique<S::Vec2>((x0 + x1) / 2, (y0 + top) / 2);
        box->baseline = std::isnan(b.baseline) ? y0 : top - double(b.baseline) / ks;
      } else if (leaf_scale[node] > 0) {
        // A typeset leaf: its content's origin, the left end of its first baseline, is at
        // (content_left, top + baseline) (PldTsLayoutBox).
        const double oy = (cy - (double(b.top) + double(b.baseline))) / ks;
        box->origin = std::make_unique<S::Vec2>((double(b.content_left) - cx) / ks, oy);
        box->baseline = oy;
        if (b.content == nullptr) {
          at_node(d, pkg, node, "the library returned no content for it as a leaf of the layout").code =
              &ir::code("TYPESET_INTERNAL");
          ok = false;
        } else if (content[node] == nullptr) {
          content[node] = b.content;
          first_tree[node] = q;
          first_width[node] = x1 - x0;
        } else if (!unsettled[node] && !layout::same_setting(*content[node], *b.content)) {
          // One setting per text: name the width it was given at each pose, and every swept input of
          // its root that differs between the two (which of them moved its width is the solve's).
          const Tree& f = trees[first_tree[node]];
          std::vector<std::string> moved;
          for (const int slot : root_slots[t.root])
            if (values[f.pose][std::size_t(slot)] != values[t.pose][std::size_t(slot)]) {
              const auto& [by, member_name] = owner[std::size_t(slot)];
              moved.push_back(std::string("the ") + member_name + " of node " + std::to_string(by));
            }
          std::string changed;
          for (std::size_t m = 0; m < moved.size(); ++m)
            changed += (m == 0 ? "" : m + 1 == moved.size() ? " and " : ", ") + moved[m];
          char w0[32], w1[32];
          std::snprintf(w0, sizeof w0, "%g", first_width[node]);
          std::snprintf(w1, sizeof w1, "%g", x1 - x0);
          at_node(d, pkg, node,
                  "the layout sets it on other lines at frame " + std::to_string(f.frame) +
                      ", where it is given a width of " + w0 + ", than at frame " + std::to_string(t.frame) +
                      ", where it is given " + w1 + " (between the two frames " +
                      (moved.empty() ? std::string("a length of the layout changes")
                                     : changed + (moved.size() > 1 ? " change" : " changes")) +
                      "), and a text has one setting in a scene (one TypesetResult): its wrapping cannot change "
                      "inside one scene yet (C3 V8): keep that width where its lines stay the same, or show the two "
                      "widths in two scenes");
          unsettled[node] = true;
          ok = false;
        }
      } else {
        const Extent& e = extent[node];
        box->origin = std::make_unique<S::Vec2>(x0 + e.ox, top - e.oy);
        box->baseline = e.baseline ? top - e.oy : y0;
      }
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
  if (!ok) return false;
  std::stable_sort(boxes.begin(), boxes.end(), [](const auto& a, const auto& b) {
    return a->node != b->node ? a->node < b->node : a->frame < b->frame;
  });
  S::ScenePackageT& object = build.object();
  if (!object.baked) object.baked = std::make_unique<S::BakedT>();
  object.baked->layout = std::move(boxes);
  // The re-set texts' results replace the typeset stage's (typeset_call.h), after the stage's last
  // read of the package's view, which object() invalidated. A leaf's content is in the tree's em
  // at its scale, so its frame units per unit are its font size over the scale as sent (its own
  // rounding to single precision cancels); a text set alone is in em, at its font size.
  for (const std::uint32_t i : reset) {
    const double size = asks[std::size_t(ask_of[i])].size;
    const bool leaf = setting[i] == layout::Setting::Leaf;
    if (!detail::rewrite_typeset_result(build, i, leaf ? *arena.r : *alone.r, *content[i],
                                        leaf ? size / double(leaf_scale[i]) : size, d))
      ok = false;
  }
  return ok;
}

}  // namespace palladion::daemon::jobs
