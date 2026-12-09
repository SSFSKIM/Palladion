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
//   it has no baseline of its own. Either way the text is not set again: its TypesetResult is
//   the typeset stage's.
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
//   baseline and `min.y` for any other item, a nested container included. The library aligns
//   a nested container by its first baseline in a preliminary layout, which can differ from
//   the one of its final layout (palladion_typeset.h, PldTsLayoutBox: an inner row that wraps,
//   a stretched container whose content is justified away from its start). Nothing a package
//   states today can make them differ: nothing has a width to wrap at, and a row aligned on
//   baselines stretches none of its items. The limit's fixture comes with those members.
//
// What a typeset item is not yet. Every item is a sized box: the library sets no text in the
// layout (one counted call per build for the stage, FD3), since nothing can wrap a text until a
// container or an item has a width. A typeset leaf of the layout (version 5's leaf at its own
// scale) would add nothing here and would move today's boxes: its content comes back rounded
// at its scale in single precision, and CSS stretches a box with no size of its own in a
// stretched column or a grid cell. The leaf is for the text that wraps at a solved width.
//
// Coordinates: the request's em is one frame unit. A container's border box is centred on its
// local origin; an item's box (`min`, `max`) and `origin` are in its container's local
// coordinates, y up. A root container (one whose parent is not a container) is placed by its
// own authored transform and has no box.
//
// Key poses: frame 0, then every frame at which a container's sized inputs (gap, padding,
// column_gap, row_gap) take a new value: they are Values that may depend on time (a runtime
// input cannot reach them: the validator refuses it at a baked sink), so the stage evaluates
// them at the start of every frame. Items' sizes do not change over time: only constant base
// values are measured. A flex container has no main-axis size in the IR, so it sizes to its
// items and `wrap` never wraps: the stage warns FLEX_WRAP_NO_WIDTH. Each root container is
// solved at frame 0 and at each key pose where an input of its own subtree changes, all in one
// counted call to the library, so a root whose inputs hold still is solved once however many
// other roots move. A pose's boxes step at its frame; motion between poses is V8's declared
// span (C3 Z6), not this stage's. An item's box is written at a pose only where it differs from
// the item's previous one.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/time.h"
#include "layout_items.h"
#include "typeset_call.h"

namespace palladion::daemon::jobs {

namespace {
std::atomic<std::uint64_t> g_layout_trees{0};
}  // namespace

std::uint64_t layout_trees() { return g_layout_trees.load(std::memory_order_relaxed); }

namespace S = palladion::schema;

namespace {

using layout::at_node;
using layout::Extent;

// The typesetting interface's range for a scale (PLD_TS_NODE_SCALE), which bounds the product
// of nested containers' scales.
constexpr double kMinScale = 1.0 / 65536, kMaxScale = 65536;

// A sized input of a container: a constant, or output `slot` of the swept program.
struct Input {
  double constant = 0;
  int slot = -1;
};

struct Container {
  std::uint32_t node = 0;
  bool grid = false;
  // Flex
  S::FlexDirection direction = S::FlexDirection::Row;
  bool wrap = false;
  S::FlexAlign align = S::FlexAlign::Start;
  S::FlexJustify justify = S::FlexJustify::Start;
  // Grid
  std::uint32_t columns = 1, rows = 0;
  // gap, padding (flex) or column_gap, row_gap (grid)
  Input a, b;
};

// A length of the request at `k`, the product of nested scales where it lies: nine decimals,
// and as many more as k is below 1 takes away, so a length in a container scaled down keeps
// its significant digits (at k = 1 the text is exactly what it always was).
std::string em(double v, double k) {
  const int places = k < 1 ? 9 + int(std::ceil(-std::log10(k))) : 9;
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*fem", places, v);
  return buf;
}

const char* align_css(S::FlexAlign a) {
  switch (a) {
    case S::FlexAlign::Center: return "center";
    case S::FlexAlign::End: return "flex-end";
    case S::FlexAlign::Stretch: return "stretch";
    case S::FlexAlign::Baseline: return "baseline";
    default: return "flex-start";
  }
}

const char* justify_css(S::FlexJustify j) {
  switch (j) {
    case S::FlexJustify::Center: return "center";
    case S::FlexJustify::End: return "flex-end";
    case S::FlexJustify::SpaceBetween: return "space-between";
    case S::FlexJustify::SpaceAround: return "space-around";
    case S::FlexJustify::SpaceEvenly: return "space-evenly";
    default: return "flex-start";
  }
}

std::string container_css(const Container& c, double a, double b, double k) {
  if (c.grid) {
    std::string cols, rows;
    for (std::uint32_t i = 0; i < c.columns; ++i) cols += i ? " auto" : "auto";
    std::string s = "display: grid; grid-template-columns: " + cols + "; column-gap: " + em(a, k) +
                    "; row-gap: " + em(b, k);
    if (c.rows) {
      for (std::uint32_t i = 0; i < c.rows; ++i) rows += i ? " auto" : "auto";
      s += "; grid-template-rows: " + rows;
    }
    return s;
  }
  return std::string("display: flex; flex-direction: ") + (c.direction == S::FlexDirection::Column ? "column" : "row") +
         "; flex-wrap: " + (c.wrap ? "wrap" : "nowrap") + "; align-items: " + align_css(c.align) +
         "; justify-content: " + justify_css(c.justify) + "; gap: " + em(a, k) + "; padding: " + em(b, k);
}

std::string item_css(const Extent& e, double k) {
  return "width: " + em(e.w, k) + "; height: " + em(e.h, k) + "; flex-shrink: 0";
}

// One solved pose of one root container: the request's nodes and their package nodes.
struct Tree {
  std::int64_t frame = 0;
  std::vector<std::uint32_t> nodes;  // package node of each request node, root first
  std::vector<std::uint32_t> parent; // request node's parent, PLD_TS_NONE for the root
  std::vector<double> scale;         // lengths of the request in the node's own coordinates
};

}  // namespace

bool layout_stage(ir::PackageBuild& build, ir::Diagnostics& d) {
  const S::ScenePackage& pkg = build.view();
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  if (!nodes) return true;
  const std::uint32_t count = nodes->size();

  std::vector<int> container_of(count, -1);  // index into `containers`
  std::vector<Container> containers;
  std::vector<const S::Value*> swept;  // the ExprRef inputs, in slot order
  std::vector<std::uint32_t> outputs;
  bool ok = true;
  auto input = [&](S::Value type, const void* value, std::uint32_t node) -> Input {
    Input in;
    if (type == S::Value::Constant) {
      const auto* v = static_cast<const S::Constant*>(value)->values();
      if (v && v->size()) in.constant = v->Get(0);
    } else if (type == S::Value::ExprRef) {
      const auto* o = static_cast<const S::ExprRef*>(value)->outputs();
      if (o && o->size()) {
        in.slot = int(outputs.size());
        outputs.push_back(o->Get(0));
      }
    } else if (type != S::Value::NONE) {
      at_node(d, pkg, node, "a container's gap or padding is a constant or an expression of time");
      ok = false;
    }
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
      if (c.wrap)
        at_node(d, pkg, i, "wrap=True has no effect: the container has no width to wrap at, so it sizes to its items")
            .code = &ir::code("FLEX_WRAP_NO_WIDTH");
      c.a = input(f->gap_type(), f->gap(), i);
      c.b = input(f->padding_type(), f->padding(), i);
    } else if (const S::GridContainer* g = n->kind_as_GridContainer()) {
      c.grid = true;
      c.columns = std::max<std::uint32_t>(1, g->columns());
      c.rows = g->rows();
      c.a = input(g->column_gap_type(), g->column_gap(), i);
      c.b = input(g->row_gap_type(), g->row_gap(), i);
    } else {
      continue;
    }
    container_of[i] = int(containers.size());
    containers.push_back(c);
  }
  if (containers.empty()) return ok;

  std::vector<std::vector<std::uint32_t>> children(count);
  for (std::uint32_t i = 1; i < count; ++i)
    if (const int p = nodes->Get(i)->parent(); p >= 0) children[std::uint32_t(p)].push_back(i);

  // The package's expression graph, built here once for whatever the stage evaluates.
  std::optional<eval::Graph> graph_store;
  auto graph = [&]() -> const eval::Graph& {
    if (!graph_store)
      graph_store = eval::package_graph(
          pkg, {[&](std::uint32_t r) { return build.resource(r); }, std::uint32_t(build.resource_count())});
    return *graph_store;
  };

  // Items' extents.
  layout::Items items(build, graph);
  std::vector<Extent> extent(count);
  std::vector<double> scale(count, 1);  // a nested container's own uniform scale
  for (const Container& c : containers)
    for (const std::uint32_t i : children[c.node]) {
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
  // The product of the scales from a root container down to each nested container stays in the
  // typesetting interface's range for a scale: beyond it a request's lengths round to nothing
  // (or overflow) and the boxes divided back lose their offsets in the library's single
  // precision.
  for (const Container& root : containers) {
    if (const int p = nodes->Get(root.node)->parent(); p >= 0 && container_of[std::uint32_t(p)] >= 0) continue;
    auto walk = [&](std::uint32_t node, double k, auto& self) -> void {
      for (const std::uint32_t i : children[node]) {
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
        self(i, ki, self);
      }
    };
    walk(root.node, 1.0, walk);
  }
  if (!ok) return false;

  // Key poses: frame 0 and every frame at which a swept input changes.
  std::vector<std::int64_t> poses{0};
  std::vector<std::vector<double>> values(1);
  if (!outputs.empty()) {
    std::string error;
    std::optional<eval::Program> program = eval::Program::compile(graph(), outputs, 0, 0, error);
    if (!program) {
      at_node(d, pkg, containers.front().node, "a container's gap or padding does not compile: " + error);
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

  // The requests: per root container, one tree at each of its own key poses (frame 0 and each
  // pose at which an input of its own subtree changes); a root whose inputs hold still is solved
  // once, however many other roots move.
  std::deque<std::string> styles;
  std::deque<std::vector<PldTsLayoutNode>> trees_nodes;
  std::vector<PldTsRequest> requests;
  std::vector<Tree> trees;
  auto value = [&](const Input& in, std::size_t pose) { return in.slot >= 0 ? values[pose][std::size_t(in.slot)] : in.constant; };
  for (const Container& root : containers) {
    const int rp = nodes->Get(root.node)->parent();
    if (rp >= 0 && container_of[std::uint32_t(rp)] >= 0) continue;
    std::vector<int> slots;  // the swept inputs of this root's containers
    auto gather = [&](std::uint32_t node, auto& self) -> void {
      const Container& c = containers[std::size_t(container_of[node])];
      for (const Input* in : {&c.a, &c.b})
        if (in->slot >= 0) slots.push_back(in->slot);
      for (const std::uint32_t k : children[node])
        if (container_of[k] >= 0) self(k, self);
    };
    gather(root.node, gather);
    std::size_t kept = 0;
    for (std::size_t pose = 0; pose < poses.size(); ++pose) {
      if (pose > 0 && std::none_of(slots.begin(), slots.end(), [&](int s) {
            return values[pose][std::size_t(s)] != values[kept][std::size_t(s)];
          }))
        continue;
      kept = pose;
      Tree t;
      t.frame = poses[pose];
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
        if (container_of[node] < 0 && extent[node].baseline) {
          l.flags = PLD_TS_NODE_BASELINE;
          l.baseline = float(extent[node].oy * k);
        }
        if (const int c = container_of[node]; c >= 0) {
          for (const std::uint32_t i : children[node]) {
            if (container_of[i] >= 0) {
              const Container& ic = containers[std::size_t(container_of[i])];
              const double ki = k * scale[i];
              self(i, me, container_css(ic, value(ic.a, pose) * ki, value(ic.b, pose) * ki, ki) + "; flex-shrink: 0", ki,
                   self);
            } else {
              Extent e = extent[i];
              e.w *= k;
              e.h *= k;
              self(i, me, item_css(e, k), k, self);
            }
          }
        }
      };
      add(root.node, PLD_TS_NONE, container_css(root, value(root.a, pose), value(root.b, pose), 1.0), 1.0, add);
      PldTsRequest r{};
      r.kind = PLD_TS_LAYOUT;
      r.nodes = ln.data();
      r.node_count = ln.size();
      requests.push_back(r);
      trees.push_back(std::move(t));
    }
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
        box->baseline = y0;
      } else {
        const Extent& e = extent[node];
        box->origin = std::make_unique<S::Vec2>(x0 + e.ox, top - e.oy);
        box->baseline = e.baseline ? top - e.oy : y0;
      }
      if (const S::LayoutBoxT* prev = last[node];
          prev && prev->min->x() == box->min->x() && prev->min->y() == box->min->y() &&
          prev->max->x() == box->max->x() && prev->max->y() == box->max->y() &&
          prev->origin->x() == box->origin->x() && prev->origin->y() == box->origin->y())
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
  return true;
}

}  // namespace palladion::daemon::jobs
