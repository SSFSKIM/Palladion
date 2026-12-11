#include "palladion/daemon/lint/lint.h"

#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <optional>
#include <vector>

namespace palladion::daemon::lint {

namespace S = palladion::schema;

namespace {

struct Frame {
  double half_w = 0, half_h = 0;
};

Frame frame_of(const S::ScenePackage& pkg) {
  Frame f;
  if (const auto* c = pkg.composition(); c && c->frame_size()) {
    f.half_w = c->frame_size()->x() / 2;
    f.half_h = c->frame_size()->y() / 2;
  }
  return f;
}

bool off_frame(const eval::EvaluatedNode& n, const Frame& f) {
  if (n.embedding != S::Embedding::Screen || !n.visible || !(n.opacity > 0)) return false;
  if (n.geometry.kind == eval::NodeGeometry::Kind::None || n.bounds.empty()) return false;
  return n.bounds.max[0] < -f.half_w || n.bounds.min[0] > f.half_w || n.bounds.max[1] < -f.half_h ||
         n.bounds.min[1] > f.half_h;
}

std::string json_string(std::string_view s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += c;
    else if (static_cast<unsigned char>(c) < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else o += c;
  }
  return o + "\"";
}

std::string num(double v) {
  if (!std::isfinite(v)) return "null";
  char b[40];
  std::snprintf(b, sizeof b, "%.9g", v);
  return b;
}

}  // namespace

void lint(const ir::Container& package, const eval::SceneEvaluator& evaluator, ir::Diagnostics& diagnostics) {
  const S::ScenePackage& pkg = *package.package();
  const Frame f = frame_of(pkg);
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  if (!nodes) return;
  const std::int64_t frames = evaluator.duration();
  const eval::FrameGrid& grid = evaluator.grid();
  std::vector<std::optional<std::int64_t>> since(nodes->size());  // the first frame of an open run
  auto close = [&](std::uint32_t i, std::int64_t end) {
    const S::Node* n = nodes->Get(i);
    const std::string name = (n->type_name() ? n->type_name()->str() : "node") +
                             (n->key() ? " \"" + n->key()->str() + "\"" : std::string());
    ir::Diagnostic& d = diagnostics.add(
        ir::code("OFF_FRAME"), name + " (node " + std::to_string(i) + ") is wholly outside the frame from frame " +
                                   std::to_string(*since[i]) + " to frame " + std::to_string(end - 1));
    d.node_id = n->id();
    if (const S::Provenance* p = n->provenance()) {
      d.file = p->file() ? p->file()->str() : "";
      d.line = p->line();
    }
    d.time_start = grid.frame_start(*since[i]);
    d.time_end = grid.frame_start(end);
    since[i].reset();
  };
  for (std::int64_t t = 0; t < frames; ++t) {
    const eval::EvaluatedScene s = evaluator.evaluate(grid.frame_start(t));
    for (std::uint32_t i = 0; i < s.nodes.size(); ++i) {
      const bool off = off_frame(s.nodes[i], f);
      if (off && !since[i]) since[i] = t;
      if (!off && since[i]) close(i, t);
    }
  }
  for (std::uint32_t i = 0; i < since.size(); ++i)
    if (since[i]) close(i, frames);
}

std::string layout_dump(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                        std::span<const std::int64_t> frames) {
  const S::ScenePackage& pkg = *package.package();
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  const Frame f = frame_of(pkg);
  // The entity of each node's own geometry (FD5: entry i + 1 names node i, sub-element -1).
  std::vector<std::uint32_t> entity(nodes ? nodes->size() : 0, 0);
  if (const auto* es = pkg.entities())
    for (std::uint32_t e = 1; e < es->size(); ++e)
      if (es->Get(e)->sub_element() < 0 && es->Get(e)->node() < entity.size() && entity[es->Get(e)->node()] == 0)
        entity[es->Get(e)->node()] = e;
  const eval::FrameGrid& grid = evaluator.grid();
  std::string o = "{\n  \"format\": \"palladion.layout/0\",\n  \"frame_size\": [" + num(2 * f.half_w) + ", " +
                  num(2 * f.half_h) + "],\n  \"frame_rate\": [" + std::to_string(grid.num()) + ", " +
                  std::to_string(grid.den()) + "],\n  \"timestamps\": [";
  for (std::size_t k = 0; k < frames.size(); ++k) {
    const std::int64_t t = grid.frame_start(frames[k]);
    const eval::EvaluatedScene s = evaluator.evaluate(t);
    o += std::string(k ? "," : "") + "\n    {\"frame\": " + std::to_string(frames[k]) + ", \"seconds\": " +
         num(eval::FrameGrid::seconds(t)) + ", \"nodes\": [";
    for (std::uint32_t i = 0; nodes && i < s.nodes.size(); ++i) {
      const S::Node* n = nodes->Get(i);
      const eval::EvaluatedNode& e = s.nodes[i];
      char id[24];
      std::snprintf(id, sizeof id, "%016" PRIx64, n->id());
      o += std::string(i ? "," : "") + "\n      {\"entity\": " + std::to_string(entity[i]) + ", \"node_id\": \"" + id +
           "\", \"type\": " + json_string(n->type_name() ? n->type_name()->string_view() : "") +
           ", \"key\": " + (n->key() ? json_string(n->key()->string_view()) : "null") + ", \"parent\": " +
           std::to_string(n->parent());
      if (const S::Provenance* p = n->provenance())
        o += ", \"file\": " + json_string(p->file() ? p->file()->string_view() : "") + ", \"line\": " +
             std::to_string(p->line());
      o += ", \"bounds\": ";
      if (e.bounds.empty())
        o += "null";
      else
        o += "[" + num(e.bounds.min[0]) + ", " + num(e.bounds.min[1]) + ", " + num(e.bounds.min[2]) + ", " +
             num(e.bounds.max[0]) + ", " + num(e.bounds.max[1]) + ", " + num(e.bounds.max[2]) + "]";
      o += ", \"embedding\": " + json_string(S::EnumNameEmbedding(e.embedding));
      o += ", \"visible\": " + std::string(e[S::PropertyId::Visible][0] != 0 ? "true" : "false") +
           ", \"shown\": " + (e.visible ? "true" : "false") + ", \"order\": " + std::to_string(i) +
           ", \"z_index\": " + num(e[S::PropertyId::ZIndex][0]) +
           ", \"paint_rank\": " + num(e[S::PropertyId::PaintRank][0]) + ", \"opacity\": " + num(e.opacity) + "}";
    }
    o += "\n    ]}";
  }
  // The build's layout poses as baked (src/layout.cpp of cpp/daemon/jobs): per item and pose,
  // its box (minimum corner and size) and the origin written for it, in its container's local
  // coordinates, y up.
  o += "\n  ],\n  \"layout\": [";
  if (const auto* boxes = pkg.baked() ? pkg.baked()->layout() : nullptr)
    for (std::uint32_t k = 0; k < boxes->size(); ++k) {
      const S::LayoutBox* b = boxes->Get(k);
      const double x0 = b->min() ? b->min()->x() : 0, y0 = b->min() ? b->min()->y() : 0;
      const double x1 = b->max() ? b->max()->x() : 0, y1 = b->max() ? b->max()->y() : 0;
      o += std::string(k ? "," : "") + "\n    {\"node\": " + std::to_string(b->node()) + ", \"frame\": " +
           std::to_string(b->frame()) + ", \"min\": [" + num(x0) + ", " + num(y0) + "], \"size\": [" +
           num(x1 - x0) + ", " + num(y1 - y0) + "], \"origin\": " +
           (b->origin() ? "[" + num(b->origin()->x()) + ", " + num(b->origin()->y()) + "]" : std::string("null")) +
           ", \"baseline\": " + num(b->baseline()) + "}";
    }
  return o + "\n  ]\n}\n";
}

}  // namespace palladion::daemon::lint
