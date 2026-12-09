// Packages for the layout stage's tests: containers, typeset items and the build through the
// daemon's stages, with the laid-out boxes read back.
#pragma once
#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace palladion::daemon::jobs::test {

namespace et = palladion::eval::test;
namespace jobs = palladion::daemon::jobs;
namespace ir = palladion::ir;
namespace S = palladion::schema;

// Manim's default sizes in frame units: Text's em is font_size / 72 and MathTex's
// font_size * 72 / (96 * 72.27) (python/palladion/text/text.py, tex/mathtex.py), at 48.
inline constexpr double kTextEm = 48.0 / 72;
inline constexpr double kMathEm = 48.0 * 72 / (96 * 72.27);

inline std::uint32_t flex(et::Package& p, std::uint32_t parent, S::ValueUnion gap,
                          S::FlexAlign align = S::FlexAlign::Center,
                          S::FlexDirection direction = S::FlexDirection::Row,
                          S::ValueUnion padding = et::constant({0})) {
  S::FlexContainerT f;
  f.direction = direction;
  f.align = align;
  f.gap = std::move(gap);
  f.padding = std::move(padding);
  S::NodeKindUnion k;
  k.Set(std::move(f));
  return p.add(std::move(k), parent, "Flex");
}

inline std::uint32_t grid(et::Package& p, std::uint32_t parent, std::uint32_t columns, std::uint32_t rows,
                          S::ValueUnion column_gap, S::ValueUnion row_gap) {
  S::GridContainerT g;
  g.columns = columns;
  g.rows = rows;
  g.column_gap = std::move(column_gap);
  g.row_gap = std::move(row_gap);
  S::NodeKindUnion k;
  k.Set(std::move(g));
  return p.add(std::move(k), parent, "Grid");
}

inline std::unique_ptr<S::TextStyleT> style(double font_size, std::uint16_t weight = 400, bool italic = false) {
  auto s = std::make_unique<S::TextStyleT>();
  s->font_size = font_size;
  s->weight = weight;
  s->italic = italic;
  return s;
}

inline std::uint32_t text(et::Package& p, std::uint32_t parent, std::string source, double font_size = kTextEm,
                          std::uint16_t weight = 400, bool italic = false) {
  S::TextT t;
  t.source = std::move(source);
  t.style = style(font_size, weight, italic);
  S::NodeKindUnion k;
  k.Set(std::move(t));
  return p.add(std::move(k), parent, "Text");
}

inline std::uint32_t equation(et::Package& p, std::uint32_t parent, std::string source, double font_size = kMathEm) {
  S::EquationT e;
  e.source = std::move(source);
  e.style = style(font_size);
  S::NodeKindUnion k;
  k.Set(std::move(e));
  return p.add(std::move(k), parent, "MathTex");
}

// A built package, parsed back.
struct Laid {
  std::unique_ptr<ir::Container> c;
  std::vector<std::uint8_t> file;
  const S::Baked& baked() const { return *c->package()->baked(); }
  std::vector<const S::LayoutBox*> of(std::uint32_t node) const {
    std::vector<const S::LayoutBox*> out;
    if (baked().layout())
      for (const S::LayoutBox* b : *baked().layout())
        if (b->node() == node) out.push_back(b);
    return out;
  }
  const S::TypesetResult* typeset(std::uint32_t node) const {
    for (const S::TypesetResult* t : *baked().typeset())
      if (t->node() == node) return t;
    return nullptr;
  }
};

inline std::optional<Laid> build(et::Package& p, ir::Diagnostics& d) {
  auto built = jobs::build_package(p.wire(), d);
  if (!built) return std::nullopt;
  Laid l;
  l.file = std::move(built->file);
  auto c = ir::parse_container(l.file, ir::Verify::Full, d);
  if (!c) return std::nullopt;
  l.c = std::make_unique<ir::Container>(std::move(*c));
  return l;
}

}  // namespace palladion::daemon::jobs::test
