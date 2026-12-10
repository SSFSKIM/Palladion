// C3 V2's glyph tiling: a stand-in for K9's typeset stage, and the scenes glyph nodes are
// measured on (a tiling of one equation, whole form or one Glyph node per item). Shared by
// glyph_nodes_test.cpp and the perf workload perf/workloads/glyph_tiling/. The typesetting
// library is linked by the tests only: pld_eval never links it.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/glyph_nodes.h"
#include "palladion_typeset.h"
#include "scene_build.h"

namespace palladion::eval::test {

/// One typesetting request's output (math, or text wrapped at `wrap_width` em; 0 is one line).
struct Typeset {
  PldTsResults* out = nullptr;
  explicit Typeset(const std::string& source, std::uint32_t kind = PLD_TS_MATH, float wrap_width = 0);
  ~Typeset();
  Typeset(const Typeset&) = delete;
  Typeset& operator=(const Typeset&) = delete;
  const PldTsContent& content() const;
  std::vector<std::array<std::uint32_t, 2>> ranges() const;
};

constexpr double kEm = 0.5;  // frame units per em in these scenes

/// Each node's Glyph children, in node order.
std::vector<std::vector<std::uint32_t>> glyph_children(ir::PackageBuild& build);

/// What K9's typeset stage writes for one typeset node: its outlines as one path in frame units,
/// and, when it declares `glyphs`, its items bound to them by key (bind_glyphs).
bool typeset_stage(ir::PackageBuild& build, std::uint32_t node, const Typeset& ts,
                   std::span<const std::uint32_t> glyphs, ir::Diagnostics& diagnostics,
                   GlyphBinding binding = GlyphBinding::Declared);

/// The build's stages with the stand-in typesetting `nodes` from `ts`; `before_entities` may
/// change the package after typesetting (the tests' tampering).
std::unique_ptr<Built> build_typeset(Package& scene, const std::vector<std::uint32_t>& nodes, const Typeset& ts,
                                     ir::Diagnostics& diagnostics,
                                     const std::function<void(ir::PackageBuild&)>& before_entities = {},
                                     GlyphBinding binding = GlyphBinding::Declared);

/// A filled style, no stroke.
void style(Package& scene, std::uint32_t node);

/// An Equation node (a Text node when `text`) at (x, y) declaring a Glyph child per item of
/// `ts` when `glyphs`; with `alternates`, items 1 to `alternates` are the first glyph's
/// alternates (C3 AD9) instead of Glyph children of their own.
std::uint32_t equation(Package& scene, const std::string& tex, const Typeset& ts, bool glyphs, std::string key,
                       std::array<double, 2> at = {-2, 0}, bool text = false, std::uint32_t alternates = 0);

/// The tiling's equation: 14 items.
extern const std::string kTilingTex;

/// `count` copies of kTilingTex tiled over the 16:9 frame, all visible; their node indices.
std::vector<std::uint32_t> tile(Package& scene, const Typeset& ts, int count, bool glyphs);

}  // namespace palladion::eval::test
