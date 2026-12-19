#include "glyph_tiling.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace palladion::eval::test {

using P = S::PropertyId;

Typeset::Typeset(const std::string& source, std::uint32_t kind, float wrap_width) {
  PldTsRequest r{};
  r.kind = kind;
  r.source = {source.data(), source.size()};
  r.wrap_width = wrap_width;
  if (pld_typeset_batch(&r, 1, &out) != PLD_TS_OK || out->results[0].status != PLD_TS_OK)
    throw std::runtime_error("the typesetting library refused: " + source);
}
Typeset::~Typeset() { pld_typeset_free(out); }
const PldTsContent& Typeset::content() const { return out->results[0].content; }
std::vector<std::array<std::uint32_t, 2>> Typeset::ranges() const {
  std::vector<std::array<std::uint32_t, 2>> r;
  for (std::size_t i = 0; i < content().item_count; ++i)
    r.push_back({content().items[i].source_start, content().items[i].source_end});
  return r;
}

namespace {

// The item's placement in frame units: kEm times the library's outline-to-content map.
std::array<double, 6> placement(const PldTsItem& it) {
  std::array<double, 6> m;
  for (int k = 0; k < 6; ++k) m[std::size_t(k)] = kEm * double(it.transform[k]);
  return m;
}

std::vector<std::uint8_t> outline_data(const PldTsResults& r, std::uint32_t o, const std::array<double, 6>* m) {
  const PldTsOutline& ol = r.outlines[o];
  std::vector<S::PathVerb> verbs;
  std::vector<double> pts;
  for (std::uint32_t v = 0; v < ol.verb_count; ++v) verbs.push_back(S::PathVerb(r.verbs[ol.first_verb + v]));
  for (std::uint32_t k = 0; k < ol.point_count; ++k) {
    const double x = r.points[2 * (ol.first_point + k)], y = r.points[2 * (ol.first_point + k) + 1];
    if (m) {
      pts.push_back((*m)[0] * x + (*m)[2] * y + (*m)[4]);
      pts.push_back((*m)[1] * x + (*m)[3] * y + (*m)[5]);
    } else {
      pts.push_back(x);
      pts.push_back(y);
    }
  }
  return path_data(verbs, pts);
}

}  // namespace

std::vector<std::vector<std::uint32_t>> glyph_children(ir::PackageBuild& b) {
  const auto& nodes = b.object().composition->nodes;
  std::vector<std::vector<std::uint32_t>> out(nodes.size());
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (nodes[i]->kind.AsGlyph() && nodes[i]->parent >= 0) out[std::size_t(nodes[i]->parent)].push_back(i);
  return out;
}

// What K9's typeset stage writes for one equation node: its outlines as one path in frame units,
// and, when it declares glyphs, its items (one outline resource per outline of the batch) bound
// to its Glyph children by key.
bool typeset_stage(ir::PackageBuild& b, std::uint32_t node, const Typeset& ts,
                   std::span<const std::uint32_t> glyphs, ir::Diagnostics& d, GlyphBinding binding) {
  const PldTsResults& r = *ts.out;
  const PldTsContent& c = ts.content();
  auto result = std::make_unique<S::TypesetResultT>();
  result->node = node;
  std::vector<S::PathVerb> verbs;
  std::vector<double> pts;
  for (std::size_t i = 0; i < c.item_count; ++i) {
    const auto m = placement(c.items[i]);
    const auto bytes = outline_data(r, c.items[i].outline, &m);
    const auto* data = flatbuffers::GetRoot<S::PathData>(bytes.data());
    for (std::uint8_t v : *data->verbs()) verbs.push_back(S::PathVerb(v));
    pts.insert(pts.end(), data->points()->begin(), data->points()->end());
  }
  result->outlines = std::make_unique<S::ResourceRef>(b.add_resource(path_data(verbs, pts)));
  result->width = kEm * c.width;
  result->height = kEm * c.height;
  result->depth = kEm * c.depth;
  // The Glyph children, in node order, and their keys.
  auto& nodes = b.object().composition->nodes;
  std::vector<GlyphDecl> declared;
  for (std::uint32_t i : glyphs) {
    const auto* g = nodes[i]->kind.AsGlyph();
    GlyphDecl& decl = declared.emplace_back();
    decl.key = {g->source_start, g->source_end, g->ordinal};
    for (const S::GlyphAlt& a : g->alternates) decl.alternates.push_back({a.source_start(), a.source_end(), a.ordinal()});
  }
  if (!glyphs.empty()) {
    const auto keys = item_keys(ts.ranges());
    const auto bound = bind_glyphs(declared, keys, binding, nodes[node]->kind.AsText() ? "Text" : "Equation", d);
    if (!bound) return false;
    std::map<std::uint32_t, std::uint32_t> resource_of;  // outline -> resource
    for (std::size_t i = 0; i < c.item_count; ++i) {
      const PldTsItem& it = c.items[i];
      auto [slot, fresh] = resource_of.try_emplace(it.outline, 0);
      if (fresh) slot->second = b.add_resource(outline_data(r, it.outline, nullptr));
      const auto m = placement(it);
      result->items.emplace_back(S::ResourceRef(slot->second), flatbuffers::span<const double, 6>(m.data(), 6),
                                 it.source_start, it.source_end, keys[i].ordinal, it.flags);
    }
    for (std::size_t k = 0; k < glyphs.size(); ++k) {
      S::GlyphT& g = *nodes[glyphs[k]]->kind.AsGlyph();
      g.item = (*bound)[k][0];
      for (std::size_t c = 1; c < (*bound)[k].size(); ++c) {
        const S::GlyphAlt& a = g.alternates[c - 1];
        g.alternates[c - 1] = S::GlyphAlt(a.source_start(), a.source_end(), a.ordinal(), (*bound)[k][c]);
      }
    }
  }
  if (!b.object().baked) b.object().baked = std::make_unique<S::BakedT>();
  b.object().baked->typeset.push_back(std::move(result));
  return true;
}

std::unique_ptr<Built> build_typeset(Package& s, const std::vector<std::uint32_t>& nodes, const Typeset& ts,
                                     ir::Diagnostics& d, const std::function<void(ir::PackageBuild&)>& before_entities,
                                     GlyphBinding binding) {
  const auto wire = s.wire();  // the build keeps spans into it until finish
  auto pb = ir::PackageBuild::from_wire(wire, d);
  // Typeset after validation, as the daemon's build orders it: the bakes see the package typeset.
  if (!pb || !ir::validate_stage(*pb, d)) return nullptr;
  const auto children = glyph_children(*pb);
  for (auto node : nodes)
    if (!typeset_stage(*pb, node, ts, children[node], d, binding)) return nullptr;
  if (!ir::solve_stage(*pb, d) || !ir::resolve_stage(*pb, d) || !ir::bake_stage(*pb, d)) return nullptr;
  if (before_entities) before_entities(*pb);
  if (!ir::entity_stage(*pb, d)) return nullptr;
  auto built = pb->finish(d);
  if (!built) return nullptr;
  auto out = std::make_unique<Built>();
  out->file = std::move(built->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  return out->container ? std::move(out) : nullptr;
}

void style(Package& s, std::uint32_t n) {
  s.base(n, P::FillColor, constant({0.9, 0.8, 0.2}));
  s.base(n, P::FillOpacity, constant({1}));
  s.base(n, P::StrokeWidth, constant({0}));
}

// An Equation node at (x, y), with a Glyph child per item when `glyphs`.
std::uint32_t equation(Package& s, const std::string& tex, const Typeset& ts, bool glyphs, std::string key,
                       std::array<double, 2> at, bool text, std::uint32_t alternates) {
  S::NodeKindUnion k;
  if (text) {
    S::TextT t;
    t.source = tex;
    t.style = std::make_unique<S::TextStyleT>();
    t.style->font_size = kEm;
    k.Set(std::move(t));
  } else {
    S::EquationT eq;
    eq.source = tex;
    eq.style = std::make_unique<S::TextStyleT>();
    eq.style->font_size = kEm;
    k.Set(std::move(eq));
  }
  const auto e = s.add(std::move(k), 0, text ? "Text" : "MathTex");
  s.pkg->composition->nodes[e]->key = std::move(key);
  s.base(e, P::Translation, constant({at[0], at[1], 0}));
  style(s, e);
  if (glyphs) {
    const auto keys = item_keys(ts.ranges());
    for (std::size_t j = 0; j < keys.size(); ++j) {
      const GlyphKey& gk = keys[j];
      if (j >= 1 && j <= alternates) {  // the first glyph's alternate
        auto& first = s.pkg->composition->nodes[e + 1]->kind.AsGlyph()->alternates;
        first.emplace_back(gk.start, gk.end, gk.ordinal, kNoItem);
        continue;
      }
      S::GlyphT g;
      g.source_start = gk.start;
      g.source_end = gk.end;
      g.ordinal = gk.ordinal;
      S::NodeKindUnion gu;
      gu.Set(std::move(g));
      const auto n = s.add(std::move(gu), e, "Glyph");
      s.pkg->composition->nodes[n]->key = "g" + std::to_string(gk.start) + "_" + std::to_string(gk.end) + "_" +
                                          std::to_string(gk.ordinal);
      style(s, n);
    }
  }
  return e;
}


const std::string kTilingTex = "x^2 + \\frac{a_1}{b} = \\sum_{k=1}^{n} k";

std::vector<std::uint32_t> tile(Package& s, const Typeset& ts, int count, bool glyphs) {
  const int cols = int(std::ceil(std::sqrt(count * 16.0 / 9.0)));
  const int rows = (count + cols - 1) / cols;
  const double cell = std::min(8.0 * 16 / 9 / cols, 8.0 / rows);
  const double scale = cell / (kEm * ts.content().width * 1.1);
  std::vector<std::uint32_t> eqs;
  for (int i = 0; i < count; ++i) {
    const double x = -8.0 * 16 / 18 + cell * (i % cols), y = 4 - cell * (i / cols + 0.5);
    const auto e = equation(s, kTilingTex, ts, glyphs, "eq" + std::to_string(i), {x, y});
    s.base(e, S::PropertyId::Scale, constant({scale, scale, 1}));
    eqs.push_back(e);
  }
  return eqs;
}

}  // namespace palladion::eval::test
