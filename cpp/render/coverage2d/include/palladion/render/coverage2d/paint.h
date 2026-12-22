// What a draw paints a pixel with, and how that meets what lies below: the scalar definition, which the kernels repeat
// in coverage2d_paint.slang. Integers only, so that every executor has the same bits.
//
//  * A draw has one colour at a pixel, taken at its centre and scaled by the opacity. A gradient's is its list's, straight
//    between two entries. Where the pixel, seen along the gradient, meets a hard stop (or any entry, for a gradient
//    squeezed so small that its corners show), it is the list's mean over that extent instead: |grad t| wide, which for a
//    gradient along an axis is what the pixel covers.
//  * A fragment is replaced by a colour that blends normally with an alpha of exactly one, else blended. The point
//    alphas take the same alpha.
//  * Blends are the W3C compositing document's, on premultiplied encoded values, for any alpha below; each result
//    saturates at one. `plus` adds light and leaves the alpha.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/paint_layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::coverage2d {

using C4 = std::array<uint32_t, 4>;
constexpr C4 kClear{};

// A stop list's colours under one spread, as the kernels read them.
struct ColourList {
  std::vector<uint32_t> words;
  ir::Hash stops;
  schema::Spread spread;
  bool opaque = false;
  uint32_t entries() const { return words[LIST_ENTRIES]; }
  C4 end(bool last) const;  // before the first stop or after the last
  C4 mean() const;
};
// The straight pieces keep within a quarter of a code of 1023 of the colours between two stops. Kept for the lists used
// last, so a list that holds still is made once. Any thread.
std::shared_ptr<const ColourList> colour_list(const scene::StopList& stops, schema::Spread spread);

struct PlacedGradient {
  std::array<uint32_t, PLACE_WORDS> place{};
  std::shared_ptr<const ColourList> list;
};

struct Paint {
  std::array<float, 4> color{};  // solid: premultiplied, encoded. A gradient: its opacity in [3]
  uint32_t entity = 0;
  uint32_t what = PAINT_SOLID;   // PAINT_WHAT's word
  uint32_t gradient = 0;         // of Paints::gradients

  uint32_t kind() const { return what & 15u; }
  uint32_t blend() const { return PAINT_BLEND(what); }
  bool plain() const { return !(what & 255u); }  // solid and normal
  bool opaque() const { return plain() ? color[3] == 1 : (what & PAINT_OPAQUE) != 0; }
};

// Is the mean of blends the blend of the means, where one side varies?
constexpr bool linear_blend(uint32_t mode) { return mode == BLEND_NORMAL || mode == BLEND_SCREEN || mode == BLEND_MULTIPLY; }

struct GroupTable;  // groups.h

// A step's, by draw, then those of draws that took over groups (groups.h).
struct Paints {
  std::span<const Paint> draws;
  std::span<const PlacedGradient> gradients;
  std::optional<C4> base;  // what the draws lie on, opaque; nothing where absent
  const GroupTable* groups = nullptr;

  Paints(std::span<const Paint> d, std::span<const PlacedGradient> g = {}, std::optional<C4> b = {}, const GroupTable* t = nullptr)
      : draws(d), gradients(g), base(b), groups(t) {}
  Paints(const std::vector<Paint>& d) : draws(d) {}
  size_t size() const { return draws.size(); }
  const Paint* data() const { return draws.data(); }
  const Paint& operator[](size_t i) const { return draws[i]; }
  bool plain() const;  // no gradient, no blend: every kernel's older half draws it
};
C4 base_colour(const scene::Vec3& encoded);

// A description's draw, `alpha` being its colour's times its opacity. `px` takes the draw's geometry to pixels, y down.
// The gradients it needs are added to `gradients`; one that shows a single colour becomes solid.
Paint paint_of(const scene::Draw2& draw, const scene::Affine2d& px, int width, int height, std::vector<PlacedGradient>& gradients);
// The draw's geometry to pixels, before any rounding to binary32.
scene::Affine2d to_pixels(const scene::Draw2& draw, const std::optional<scene::OverlayHeader>& header, float px, int width, int height);
// The colour at pixel (x, y).
C4 colour_at(const Paint& paint, std::span<const PlacedGradient> gradients, int x, int y);
C4 blend(uint32_t mode, const C4& below, const C4& colour);
inline bool replaces(uint32_t mode, const C4& colour) { return mode == BLEND_NORMAL && colour[3] == 1u << 24; }
// What it lets through of the 3D scene where it covers.
float keep_of(const Paint& paint, const C4& colour);

// What follows the `row_words` of a table's rows: each gradient's place and each list once.
struct PaintTable {
  std::vector<uint32_t> words;
  std::vector<std::array<uint32_t, 2>> at;  // by gradient: its place, its list, from the table's start
};
PaintTable paint_table(std::span<const PlacedGradient> gradients, size_t row_words);
// A draw's row.
std::array<uint32_t, PAINT_WORDS> paint_row(const Paint& paint, std::span<const PlacedGradient> gradients, const PaintTable& table);

}  // namespace palladion::render::coverage2d
