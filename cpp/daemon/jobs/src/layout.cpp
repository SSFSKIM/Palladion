// The build's layout stage (C1 FD3, gate K9.b): flex and grid containers solved by the
// typesetting library's layout (Y6, PLD_TS_LAYOUT) at key poses, written to `baked.layout`.
//
// What K9.b lays out, and what it leaves to C3's layout child (V8):
// - An item is a box: its rest extent, before its own authored transform (package.fbs's
//   LayoutBox), so the item's scale and rotation do not count. A Text or Equation's box is
//   its typeset box (width by height + depth, the origin at its baseline's left end); a
//   Path2D with a PathData source has the bounds of its control points, strokes not
//   included, as the evaluator's bounds are; a nested flex or grid container is laid out in
//   the same tree. Text is not re-set at a solved width (one tree has one em, and items
//   carry their own font sizes), so a box carries no baseline: align "baseline", and any
//   other kind of item, is LAYOUT_UNSUPPORTED.
// - Coordinates: the request's em is one frame unit. A container's border box is centred
//   on its local origin; an item's box (`min`, `max`) and `origin` (where its local origin
//   falls) are in its container's local coordinates, y up. A root container (one whose
//   parent is not a container) is placed by its own authored transform and has no box.
// - Key poses: frame 0, then every frame at which a container's sized inputs (gap,
//   padding, column_gap, row_gap) take a new value: they are Values that may depend on
//   time (a runtime input cannot reach them: the validator refuses it at a baked sink), so
//   the stage evaluates them at the start of every frame. Items' sizes do not change in
//   K9.b. A flex container has no main-axis size in the IR, so it sizes to its items and
//   `wrap` never wraps: the stage warns FLEX_WRAP_NO_WIDTH. Each root container is solved at
//   frame 0 and at each key pose where an input of its own subtree changes, all in one counted
//   call to the library. A pose's boxes step at
//   its frame; motion between poses is V8's declared span (C3 Z6), not this stage's. An
//   item's box is written at a pose only where it differs from the item's previous one.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/time.h"
#include "typeset_call.h"

namespace palladion::daemon::jobs {

namespace {
std::atomic<std::uint64_t> g_layout_trees{0};
}  // namespace

std::uint64_t layout_trees() { return g_layout_trees.load(std::memory_order_relaxed); }


namespace S = palladion::schema;

namespace {

// An item's box in em (= frame units), and where its local origin sits from the box's
// top-left corner (x right, y down).
struct Extent {
  double w = 0, h = 0, ox = 0, oy = 0;
  bool text = false;
};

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

std::string em(double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.9fem", v);
  return buf;
}

const char* align_css(S::FlexAlign a) {
  switch (a) {
    case S::FlexAlign::Center: return "center";
    case S::FlexAlign::End: return "flex-end";
    case S::FlexAlign::Stretch: return "stretch";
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

std::string container_css(const Container& c, double a, double b) {
  if (c.grid) {
    std::string cols, rows;
    for (std::uint32_t i = 0; i < c.columns; ++i) cols += i ? " auto" : "auto";
    std::string s = "display: grid; grid-template-columns: " + cols + "; column-gap: " + em(a) +
                    "; row-gap: " + em(b);
    if (c.rows) {
      for (std::uint32_t i = 0; i < c.rows; ++i) rows += i ? " auto" : "auto";
      s += "; grid-template-rows: " + rows;
    }
    return s;
  }
  return std::string("display: flex; flex-direction: ") + (c.direction == S::FlexDirection::Column ? "column" : "row") +
         "; flex-wrap: " + (c.wrap ? "wrap" : "nowrap") + "; align-items: " + align_css(c.align) +
         "; justify-content: " + justify_css(c.justify) + "; gap: " + em(a) + "; padding: " + em(b);
}

std::string item_css(const Extent& e) {
  return "width: " + em(e.w) + "; height: " + em(e.h) + "; flex-shrink: 0";
}

ir::Diagnostic& at_node(ir::Diagnostics& d, const S::ScenePackage& pkg, std::uint32_t i, std::string message) {
  const S::Node* n = pkg.composition()->nodes()->Get(i);
  const std::string name = n->type_name() ? n->type_name()->str() : "node";
  ir::Diagnostic& x = d.add(ir::code("LAYOUT_UNSUPPORTED"), name + " (node " + std::to_string(i) + "): " + message);
  x.node_id = n->id();
  if (const S::Provenance* p = n->provenance()) {
    if (p->file()) x.file = p->file()->str();
    x.line = p->line();
  }
  return x;
}

// One solved pose of one root container: the request's nodes and their package nodes.
struct Tree {
  std::int64_t frame = 0;
  std::vector<std::uint32_t> nodes;  // package node of each request node, root first
  std::vector<std::uint32_t> parent; // request node's parent, PLD_TS_NONE for the root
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
      if (c.align == S::FlexAlign::Baseline) {
        at_node(d, pkg, i,
                "align=\"baseline\" is not laid out yet: an item enters the layout as a box, which carries no "
                "baseline; align the items \"end\" (or \"start\") instead");
        ok = false;
      }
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

  // Items' extents.
  std::map<std::uint32_t, const S::TypesetResult*> typeset;
  if (pkg.baked() && pkg.baked()->typeset())
    for (const S::TypesetResult* t : *pkg.baked()->typeset()) typeset[t->node()] = t;
  std::vector<Extent> extent(count);
  for (const Container& c : containers) {
    for (const std::uint32_t i : children[c.node]) {
      const S::Node* n = nodes->Get(i);
      Extent& e = extent[i];
      if (container_of[i] >= 0) continue;
      if (auto t = typeset.find(i); t != typeset.end()) {
        e.w = t->second->width();
        e.h = t->second->height() + t->second->depth();
        e.oy = t->second->height();
        e.text = true;
      } else if (const S::Path2D* p = n->kind_as_Path2D(); p && p->source_as_PathResource() &&
                                                           p->source_as_PathResource()->data()) {
        const std::uint32_t r = p->source_as_PathResource()->data()->index();
        const auto* data = r < build.resource_count() ? flatbuffers::GetRoot<S::PathData>(build.resource(r).data())
                                                      : nullptr;
        double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
        if (data && data->points())
          for (std::uint32_t k = 0; k + 1 < data->points()->size(); k += 2) {
            x0 = std::min(x0, data->points()->Get(k)), x1 = std::max(x1, data->points()->Get(k));
            y0 = std::min(y0, data->points()->Get(k + 1)), y1 = std::max(y1, data->points()->Get(k + 1));
          }
        if (x0 <= x1) e = {x1 - x0, y1 - y0, -x0, y1, false};
      } else {
        at_node(d, pkg, i,
                "a layout item is a Text, an Equation, a Path with path data, or a flex or grid container; this "
                "kind is not laid out yet: wrap it in one of those, or place it by its transform outside the container");
        ok = false;
      }
    }
  }
  if (!ok) return false;

  // Key poses: frame 0 and every frame at which a swept input changes.
  std::vector<std::int64_t> poses{0};
  std::vector<std::vector<double>> values(1);
  if (!outputs.empty()) {
    std::string error;
    const eval::Graph graph = eval::package_graph(
        pkg, {[&](std::uint32_t r) { return build.resource(r); }, std::uint32_t(build.resource_count())});
    std::optional<eval::Program> program = eval::Program::compile(graph, outputs, 0, 0, error);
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
      program->evaluate(eval::Point{eval::FrameGrid::seconds(grid.frame_start(f)), {}, {}}, v);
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
      auto add = [&](std::uint32_t node, std::uint32_t parent, std::string css, auto& self) -> void {
        const std::string& s = styles.emplace_back(std::move(css));
        const std::uint32_t me = std::uint32_t(t.nodes.size());
        t.nodes.push_back(node);
        t.parent.push_back(parent);
        ln.push_back(PldTsLayoutNode{parent, PldTsStr{s.data(), s.size()}, nullptr});
        if (const int c = container_of[node]; c >= 0) {
          for (const std::uint32_t k : children[node]) {
            if (container_of[k] >= 0) {
              const Container& kc = containers[std::size_t(container_of[k])];
              self(k, me, container_css(kc, value(kc.a, pose), value(kc.b, pose)) + "; flex-shrink: 0", self);
            } else {
              self(k, me, item_css(extent[k]), self);
            }
          }
        }
      };
      add(root.node, PLD_TS_NONE, container_css(root, value(root.a, pose), value(root.b, pose)), add);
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
      const double cx = double(pb.left) + double(pb.width) / 2, cy = double(pb.top) + double(pb.height) / 2;
      const double x0 = double(b.left) - cx, top = cy - double(b.top);  // y up from the container's centre
      const double x1 = x0 + double(b.width), y0 = top - double(b.height);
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
        box->baseline = e.text ? top - e.oy : y0;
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
