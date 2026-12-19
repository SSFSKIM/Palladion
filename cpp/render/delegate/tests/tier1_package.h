// The Tier-1 elements of K9.b's fixture as one built package, through the daemon's build
// (jobs::build_package: typeset, glyph binding, layout, blobs), for the delegate's and the
// jobs' GPU tests:
//   - a lit parametric surface with a material (an ExprIR surface: kernel geometry), under a
//     camera and a directional light;
//   - an in-world text card (a PlanarInWorld group holding a Text);
//   - a screen label (a Text in Screen space);
//   - a screen equation that declares a Glyph per item (C3 AD9).
// Every node is keyed and carries a source line, so node ids, and what a pixel maps to, do
// not depend on the order nodes are added in: `scrambled` adds the same nodes in another
// order, the glyphs declared in reverse. Built with K1's C++ package helper
// (cpp/eval/tests/scene_build.h, read-only here).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion_typeset.h"
#include "scene_build.h"

namespace palladion::render::delegate::test {

namespace S = palladion::schema;
namespace et = palladion::eval::test;

struct Tier1Options {
  bool scrambled = false;
  bool lit = true;               // false: no light, so the surface is black
  double surface_opacity = 1.0;  // under 1: a translucent surface (both transparency variants)
  bool glyphs = true;            // false: the equation as one node, without Glyph children
  std::int64_t moving = 0;       // over 0: that many frames, each distinct (the surface and the card
                                 // slide, the light brightens); else a two-frame hold
};

/// The nodes' keys and source lines (what a pick names).
inline constexpr struct {
  const char* key;
  std::uint32_t line;
} kCamera{"camera", 11}, kLight{"light", 12}, kSurface{"surface", 13}, kCard{"card", 14}, kCardText{"card_text", 15},
    kLabel{"label", 16}, kEquation{"equation", 17};

inline const std::string kEquationTex = "x^{2} + y";

/// Where the elements fall, as fractions of the output's width and height from its top-left
/// corner (the camera looks along +Y from (0, -6, 0) with a vertical field of view of pi/4).
inline constexpr std::array<double, 2> kSurfaceCentre{0.5, 0.5};
inline constexpr std::array<double, 4> kCardTextBox{0.25, 0.08, 0.5, 0.24};  // x0, y0, x1, y1
inline constexpr std::array<double, 4> kLabelBox{0.05, 0.84, 0.2, 0.95};
inline constexpr std::array<double, 4> kEquationBox{0.78, 0.8, 0.95, 0.95};

/// The library's keys of the equation's items (the measurement a builder declares glyphs from).
inline std::vector<eval::GlyphKey> equation_keys() {
  PldTsRequest q{};
  q.kind = PLD_TS_MATH;
  q.source = {kEquationTex.data(), kEquationTex.size()};
  PldTsResults* r = nullptr;
  if (pld_typeset_batch(&q, 1, &r) != PLD_TS_OK || r->results[0].status != PLD_TS_OK) {
    pld_typeset_free(r);
    throw std::runtime_error("the library refused the equation");
  }
  std::vector<std::array<std::uint32_t, 2>> ranges;
  for (std::size_t i = 0; i < r->results[0].content.item_count; ++i)
    ranges.push_back({r->results[0].content.items[i].source_start, r->results[0].content.items[i].source_end});
  pld_typeset_free(r);
  return eval::item_keys(ranges);
}

inline std::vector<std::uint8_t> tier1_package(const Tier1Options& o = {}) {
  using P = S::PropertyId;
  et::Package p;
  auto keyed = [&](std::uint32_t n, const auto& id) {
    p.pkg->composition->nodes[n]->key = id.key;
    p.pkg->composition->nodes[n]->provenance = et::at_line(id.line);
  };
  auto filled = [&](std::uint32_t n, std::array<double, 3> colour) {
    p.base(n, P::FillColor, et::constant({colour[0], colour[1], colour[2]}));
    p.base(n, P::FillOpacity, et::constant({1}));
    p.base(n, P::StrokeWidth, et::constant({0}));
  };
  auto typeset = [&](std::uint32_t parent, bool math, const std::string& source, double size) {
    S::TextStyleT style;
    style.font_size = size;
    style.weight = 400;
    S::NodeKindUnion k;
    if (math) {
      S::EquationT e;
      e.source = source;
      e.style = std::make_unique<S::TextStyleT>(style);
      k.Set(std::move(e));
    } else {
      S::TextT t;
      t.source = source;
      t.style = std::make_unique<S::TextStyleT>(style);
      k.Set(std::move(t));
    }
    return p.add(std::move(k), parent, math ? "MathTex" : "Text");
  };
  const double h45 = std::numbers::pi / 4;
  auto camera = [&] {
    const auto c = p.camera();
    keyed(c, kCamera);
    p.base(c, P::Translation, et::constant({0, -6, 0}));
    p.base(c, P::Rotation, et::constant({std::sin(h45), 0, 0, std::cos(h45)}));  // looks along +Y
  };
  auto light = [&] {
    if (!o.lit) return;
    const auto l = p.light();
    keyed(l, kLight);
    // It shines along its local -Z: turned to shine along d (from the camera's left, above),
    // so the surface's wave shows in its shading.
    const double d[3] = {0.6 / 1.0247, 0.7 / 1.0247, -0.4 / 1.0247};  // |(0.6, 0.7, -0.4)| = 1.0247
    const double q[4] = {d[1], -d[0], 0, 1 - d[2]}, n = std::hypot(q[0], q[1], q[3]);
    p.base(l, P::Rotation, et::constant({q[0] / n, q[1] / n, 0, q[3] / n}));
    p.base(l, P::Illuminance, et::constant({4}));
  };
  auto surface = [&] {
    const eval::E u = p.b.param(0), v = p.b.param(1);
    const auto s = p.surface(0, u * 4.0 - 2.0, 0.25 * sin(u * 6.0), v - 1.0, 24);
    keyed(s, kSurface);
    p.base(s, P::BaseColor, et::constant({0.8, 0.3, 0.2}));
    p.base(s, P::Roughness, et::constant({0.4}));
    p.base(s, P::Metalness, et::constant({0}));
    if (o.surface_opacity < 1) p.base(s, P::Opacity, et::constant({o.surface_opacity}));
  };
  auto card = [&] {
    const auto g = p.group(0, S::Embedding::PlanarInWorld);
    keyed(g, kCard);
    p.base(g, P::Translation, et::constant({-1.2, -2, 1.0}));
    p.base(g, P::Rotation, et::constant({std::sin(h45), 0, 0, std::cos(h45)}));  // faces the camera
    const auto t = typeset(g, false, "Card", 0.35);
    keyed(t, kCardText);
    filled(t, {1, 1, 1});
  };
  auto label = [&] {
    const auto t = typeset(0, false, "Label", 0.5);
    keyed(t, kLabel);
    filled(t, {1, 1, 1});
    p.base(t, P::Translation, et::constant({-6.2, -3.4, 0}));
  };
  auto equation = [&] {
    const auto e = typeset(0, true, kEquationTex, 0.6);
    keyed(e, kEquation);
    filled(e, {0.9, 0.8, 0.2});
    p.base(e, P::Translation, et::constant({4.4, -3.3, 0}));
    if (!o.glyphs) return;
    std::vector<eval::GlyphKey> keys = equation_keys();
    if (o.scrambled) std::reverse(keys.begin(), keys.end());
    for (const eval::GlyphKey& k : keys) {
      S::GlyphT g;
      g.source_start = k.start;
      g.source_end = k.end;
      g.ordinal = k.ordinal;
      S::NodeKindUnion u;
      u.Set(std::move(g));
      const auto n = p.add(std::move(u), e, "Glyph");
      p.pkg->composition->nodes[n]->key =
          "g" + std::to_string(k.start) + "_" + std::to_string(k.end) + "_" + std::to_string(k.ordinal);
      p.pkg->composition->nodes[n]->provenance = et::at_line(kEquation.line);
      filled(n, {0.9, 0.8, 0.2});
    }
  };
  const std::vector<std::function<void()>> in_order = {camera, light, surface, card, label, equation};
  const std::vector<std::function<void()>> scrambled = {equation, label, card, surface, light, camera};
  for (const auto& add : o.scrambled ? scrambled : in_order) add();
  if (o.moving > 0) {
    const auto& nodes = p.pkg->composition->nodes;
    auto keyed_node = [&](const char* key) {
      for (std::uint32_t n = 0; n < nodes.size(); ++n)
        if (nodes[n]->key == key) return n;
      throw std::runtime_error(std::string("no node keyed ") + key);
    };
    const std::uint32_t all = p.frames(o.moving);
    p.tween(keyed_node(kSurface.key), P::Translation, all, et::constant({-0.4, 0, -0.2}), et::constant({0.4, 0, 0.2}));
    p.tween(keyed_node(kCard.key), P::Translation, all, et::constant({-1.2, -2, 1.0}), et::constant({-0.9, -2, 1.2}));
    if (o.lit) p.tween(keyed_node(kLight.key), P::Illuminance, all, et::constant({2}), et::constant({6}));
    p.t().root = p.seq({all});
  } else {
    p.t().root = p.seq({p.frames(2)});
  }
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = daemon::jobs::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the Tier-1 package does not build: " + et::messages(d));
  return std::move(built->file);
}

}  // namespace palladion::render::delegate::test
