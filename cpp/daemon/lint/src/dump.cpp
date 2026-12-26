#include "palladion/daemon/lint/lint.h"

#include <array>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <utility>
#include <vector>

#include "palladion/eval/paint_order.h"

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

std::string rgba(const std::array<double, 4>& c, double opacity) {
  return "[" + num(c[0]) + ", " + num(c[1]) + ", " + num(c[2]) + ", " + num(opacity) + "]";
}

// What only some nodes have: the words of a text or a letter of one, and how a node that draws is painted.
std::string text_and_paint(const flatbuffers::Vector<flatbuffers::Offset<S::Node>>& nodes, const S::Node& n,
                           const eval::EvaluatedNode& e) {
  std::string o;
  auto written = [](const S::Node& x) -> std::pair<std::string_view, const S::TextStyle*> {
    if (const auto* t = x.kind_as_Text()) return {t->source() ? t->source()->string_view() : "", t->style()};
    if (const auto* q = x.kind_as_Equation()) return {q->source() ? q->source()->string_view() : "", q->style()};
    return {"", nullptr};
  };
  const S::NodeKind kind = n.kind_type();
  if (kind == S::NodeKind::Text || kind == S::NodeKind::Equation) {
    const auto [source, style] = written(n);
    o += ", \"text\": " + json_string(source);
    if (style) o += ", \"font_size\": " + num(style->font_size());
  } else if (const S::Glyph* g = n.kind_as_Glyph(); g && n.parent() >= 0) {
    // The part of the source it draws now: of a live number's slot, the digit chosen.
    std::uint32_t from = g->source_start(), to = g->source_end();
    const double k = e[S::PropertyId::Choice][0];
    const bool alternate = g->alternates() && k >= 1 && k <= g->alternates()->size() && k == std::floor(k);
    if (alternate) from = g->alternates()->Get(std::uint32_t(k) - 1)->source_start(), to = g->alternates()->Get(std::uint32_t(k) - 1)->source_end();
    const std::string_view source = written(*nodes.Get(std::uint32_t(n.parent()))).first;
    const bool drawn = (alternate || k == 0) && from <= to && to <= source.size();
    o += ", \"text\": " + json_string(drawn ? source.substr(from, to - from) : std::string_view());
  } else if (kind != S::NodeKind::Path2D) {
    return o;
  }
  const double width = eval::stroke_width(e);
  // Its own colour, or what the gradient it uses comes to.
  const auto paint = [&](S::PropertyId color, double opacity) -> std::string {
    using K = eval::EvaluatedPaint::Kind;
    const auto* use = !e.paints ? nullptr : color == S::PropertyId::FillColor ? &e.paints->fill : &e.paints->stroke;
    if (!use || !*use) return rgba(e[color], opacity);
    const eval::EvaluatedPaint& g = **use;
    if (g.kind == K::None) return "null";
    if (g.kind == K::Solid) return rgba(g.color, g.color[3] * opacity);
    if (g.kind == K::Soft)
      return "{\"picture_of\": " + std::to_string(g.source) + ", \"blur\": [" + num(g.sigma[0]) + ", " + num(g.sigma[1]) + "], " +
             (g.growth.even() && g.growth.by[0] == 1 ? "" : "\"growth\": [" + num(g.growth.by[0]) + ", " + num(g.growth.by[1]) + ", " + num(g.growth.by[2]) + ", " + num(g.growth.horizon[0]) + ", " + num(g.growth.horizon[1]) + "], ") + (g.tinted ? "\"tint\": " + rgba(e[color], opacity * g.alpha) : "\"opacity\": " + num(opacity * g.alpha)) +
             (g.inverse ? ", \"inverse\": true}" : "}");
    if (g.kind == K::Image) return "{\"image\": \"" + g.image.hex() + "\", \"opacity\": " + num(opacity) + "}";
    if (g.kind == K::Field) return "{\"field\": " + std::to_string(g.field.sets.size()) + ", \"opacity\": " + num(opacity) + "}";
    if (g.kind == K::Shader) return "{\"shader\": " + json_string(nodes.Get(g.source)->kind_as_Shader()->type_name()->string_view()) + ", \"opacity\": " + num(opacity) + "}";
    return std::string("{\"gradient\": \"") + (g.kind == K::Radial ? "radial" : "linear") + "\", \"opacity\": " + num(opacity) + "}";
  };
  o += ", \"fill\": " + (eval::fill_shows(e[S::PropertyId::FillOpacity][0])
                            ? paint(S::PropertyId::FillColor, e[S::PropertyId::FillOpacity][0]) : "null");
  if (e.paints && e.paints->edge) o += ", \"edge\": " + num(e.paints->edge->widest());
  const bool stroke = eval::stroke_shows(width, e[S::PropertyId::StrokeOpacity][0]);
  o += ", \"stroke\": " + (stroke ? paint(S::PropertyId::StrokeColor, e[S::PropertyId::StrokeOpacity][0]) : "null");
  if (stroke) o += ", \"stroke_width\": " + num(width);
  return o;
}

}  // namespace

std::string layout_dump(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                        std::span<const std::int64_t> frames) {
  const S::ScenePackage& pkg = *package.package();
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  const std::vector<eval::Ordered> ordered = nodes ? eval::ordered_nodes(*pkg.composition()) : std::vector<eval::Ordered>{};
  const Frame f = frame_of(pkg);
  const eval::FrameGrid& grid = evaluator.grid();
  std::string o = "{\n  \"format\": \"palladion.layout/1\",\n  \"frame_size\": [" + num(2 * f.half_w) + ", " +
                  num(2 * f.half_h) + "],\n  \"frame_rate\": [" + std::to_string(grid.num()) + ", " +
                  std::to_string(grid.den()) + "],\n  \"timestamps\": [";
  for (std::size_t k = 0; k < frames.size(); ++k) {
    const std::int64_t t = grid.frame_start(frames[k]);
    const eval::EvaluatedScene s = evaluator.evaluate(t);
    o += std::string(k ? "," : "") + "\n    {\"frame\": " + std::to_string(frames[k]) + ", \"seconds\": " +
         num(eval::FrameGrid::seconds(t)) + ", \"nodes\": [";
    auto next = ordered.begin();
    for (std::uint32_t i = 0; nodes && i < s.nodes.size(); ++i) {
      const S::Node* n = nodes->Get(i);
      const eval::EvaluatedNode& e = s.nodes[i];
      char id[24];
      std::snprintf(id, sizeof id, "%016" PRIx64, n->id());
      o += std::string(i ? "," : "") + "\n      {\"entity\": " + std::to_string(evaluator.entity(i)) + ", \"node_id\": \"" + id +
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
      if (n->part() != S::Part::Content) o += ", \"part\": " + json_string(S::EnumNamePart(n->part()));
      if (e[S::PropertyId::LayerOpacity][0] != 1) o += ", \"layer_opacity\": " + num(e[S::PropertyId::LayerOpacity][0]);
      o += ", \"visible\": " + std::string(e[S::PropertyId::Visible][0] != 0 ? "true" : "false") +
           ", \"shown\": " + (e.visible ? "true" : "false") + ", \"order\": " + std::to_string(i) +
           ", \"z_index\": " + num(e[S::PropertyId::ZIndex][0]) +
           ", \"paint_rank\": " + num(e[S::PropertyId::PaintRank][0]);
      if (next != ordered.end() && next->node == i) {  // the node it is ordered by, while it is
        if (const eval::Ordered::Entry* by = next->at(e[S::PropertyId::Order][0]))
          o += std::string(by->behind ? ", \"behind\": " : ", \"in_front_of\": ") + std::to_string(by->node);
        ++next;
      }
      o += ", \"opacity\": " + num(e.opacity) + text_and_paint(*nodes, *n, e) + "}";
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
