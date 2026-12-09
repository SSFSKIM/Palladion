// An Equation typeset by hand, for tests that need glyph nodes without the typesetting library
// (glyph_tiling.h links it): its items are given outlines, item k the source byte [k, k + 1).
// What the build's typeset stage writes for it is `typeset`, run by build_typeset below.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "scene_build.h"

namespace palladion::eval::test {

struct HandEquation {
  std::uint32_t node = 0;              // the Equation
  std::vector<std::uint32_t> glyphs;   // item k's Glyph node at k; empty in the whole form
  std::vector<std::vector<std::uint8_t>> outlines;  // PathData per item, outline units
  std::vector<std::array<double, 6>> placements;    // [a b c d e f] per item, outline -> the node's units

  /// As K9's typeset stage: the whole form's outlines (each item's placed) and, with glyphs,
  /// the items bound to them (one resource per item).
  void typeset(ir::PackageBuild& pb) const {
    auto result = std::make_unique<S::TypesetResultT>();
    result->node = node;
    std::vector<std::uint8_t> verbs;
    std::vector<double> points;
    for (std::size_t k = 0; k < outlines.size(); ++k) {
      const auto* d = flatbuffers::GetRoot<S::PathData>(outlines[k].data());
      const auto& m = placements[k];
      verbs.insert(verbs.end(), d->verbs()->begin(), d->verbs()->end());
      for (std::uint32_t j = 0; j + 1 < d->points()->size(); j += 2) {
        const double x = d->points()->Get(j), y = d->points()->Get(j + 1);
        points.push_back(m[0] * x + m[2] * y + m[4]);
        points.push_back(m[1] * x + m[3] * y + m[5]);
      }
    }
    std::vector<S::PathVerb> v;
    for (std::uint8_t x : verbs) v.push_back(S::PathVerb(x));
    result->outlines = std::make_unique<S::ResourceRef>(pb.add_resource(path_data(v, points)));
    result->width = 1;
    result->height = 1;
    auto& nodes = pb.object().composition->nodes;
    if (!glyphs.empty()) {
      for (std::uint32_t k = 0; k < outlines.size(); ++k) {
        const auto r = pb.add_resource(outlines[k]);
        result->items.emplace_back(S::ResourceRef(r), flatbuffers::span<const double, 6>(placements[k].data(), 6), k,
                                   k + 1, 0, 0);
      }
      // Each key binds to the item of its source byte: a glyph's own and its alternates' (C3 AD9).
      for (const std::uint32_t g : glyphs) {
        S::GlyphT& glyph = *nodes[g]->kind.AsGlyph();
        glyph.item = glyph.source_start;
        for (S::GlyphAlt& a : glyph.alternates) a = S::GlyphAlt(a.source_start(), a.source_end(), a.ordinal(), a.source_start());
      }
    }
    if (!pb.object().baked) pb.object().baked = std::make_unique<S::BakedT>();
    pb.object().baked->typeset.push_back(std::move(result));
  }
};

/// An Equation under `parent` with one item per outline, a Glyph child per item when `glyphs`;
/// each node filled and stroked.
inline HandEquation hand_equation(Package& s, std::vector<std::vector<std::uint8_t>> outlines,
                                  std::vector<std::array<double, 6>> placements, bool glyphs,
                                  std::uint32_t parent = 0) {
  using P = S::PropertyId;
  auto style = [&](std::uint32_t n) {
    s.base(n, P::FillColor, constant({0.9, 0.8, 0.2}));
    s.base(n, P::FillOpacity, constant({1}));
    s.base(n, P::StrokeColor, constant({0.2, 0.4, 0.9}));
    s.base(n, P::StrokeWidth, constant({0.05}));
  };
  HandEquation h;
  S::EquationT eq;
  eq.source = std::string(outlines.size(), 'x');
  eq.style = std::make_unique<S::TextStyleT>();
  eq.style->font_size = 0.5;
  S::NodeKindUnion k;
  k.Set(std::move(eq));
  h.node = s.add(std::move(k), parent, "MathTex");
  style(h.node);
  if (glyphs)
    for (std::uint32_t i = 0; i < outlines.size(); ++i) {
      S::GlyphT g;
      g.source_start = i;
      g.source_end = i + 1;
      S::NodeKindUnion gu;
      gu.Set(std::move(g));
      const auto n = s.add(std::move(gu), h.node, "Glyph");
      s.pkg->composition->nodes[n]->key = "g" + std::to_string(i);
      style(n);
      h.glyphs.push_back(n);
    }
  h.outlines = std::move(outlines);
  h.placements = std::move(placements);
  return h;
}

/// Builds through K1's stages with `typeset` (HandEquation::typeset, the typeset stage's stand-in)
/// before the entity stage, as the build orders them; fails the test on any diagnostic.
inline std::unique_ptr<Built> build_typeset(Package& p, const std::function<void(ir::PackageBuild&)>& typeset) {
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = p.wire();  // the build keeps spans into it until finish
  std::optional<ir::BuiltPackage> built;
  if (auto pb = ir::PackageBuild::from_wire(wire, d); pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) &&
                                                       ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d)) {
    typeset(*pb);
    if (ir::entity_stage(*pb, d)) built = pb->finish(d);
  }
  EXPECT_TRUE(built) << messages(d);
  if (!built) return nullptr;
  auto out = std::make_unique<Built>();
  out->file = std::move(built->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  EXPECT_TRUE(out->container) << messages(d);
  return out->container ? std::move(out) : nullptr;
}

/// Three items: a closed square, an open curve (a line and a cubic) and two closed subpaths, each
/// placed in its own cell at 0.5 scale.
inline HandEquation three_items(Package& s, bool glyphs, std::uint32_t parent = 0) {
  using V = S::PathVerb;
  std::vector<std::vector<std::uint8_t>> outlines = {
      unit_square(),
      path_data({V::MoveTo, V::LineTo, V::CubicTo}, {-1, -1, 0, 1, 0.5, 1.5, 1, 0.5, 1, -1}),
      path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close, V::MoveTo, V::QuadTo, V::QuadTo, V::Close},
                {-1, -1, 1, -1, 0, 1, -0.5, 0.25, 0, 0.75, 0.5, 0.25, 0, -0.25, -0.5, 0.25}),
  };
  std::vector<std::array<double, 6>> placements = {
      {0.5, 0, 0, 0.5, -2, 0}, {0.5, 0, 0, 0.5, 0, 0}, {0.5, 0, 0, 0.5, 2, 0}};
  return hand_equation(s, std::move(outlines), std::move(placements), glyphs, parent);
}

}  // namespace palladion::eval::test
