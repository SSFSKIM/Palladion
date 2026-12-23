// What a draw paints a pixel with, and how that meets what lies below: the scalar definition, which the kernels repeat
// in coverage2d_paint.slang. Coverage and blends are integers; a gradient and a picture are read in binary32 by single
// operations that every device rounds alike, in one order. So every executor has the same bits.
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
  bool opaque = false, hard = false;  // has it a hard stop?
  bool plain = false;                 // every cell holds its colours
  uint32_t bits = 0;                  // PAINT_BITS
  float fine = 0;                     // with a reach past this a pixel needs the mean at every corner, else at hard stops alone
  C4 first, last, mean;               // before the first stop, after the last, and over the whole period
  uint32_t entries() const { return words[LIST_ENTRIES]; }
};
// The straight pieces keep within a quarter of a code of 1023 of the colours between two stops. Kept for the lists used
// last, so a list that holds still is made once. Any thread.
std::shared_ptr<const ColourList> colour_list(const scene::StopList& stops, schema::Spread spread);

struct PlacedGradient {
  std::array<float, 3> form{};              // T
  float reach = 0;                          // PLACE_REACH
  std::array<uint32_t, PLACE_WORDS> place{};  // a radial one's
  std::shared_ptr<const ColourList> list;
};

// A blurred picture's cells (soft.h makes them).
struct Cells {
  uint32_t width = 0, height = 0;
  bool colour = false;
  std::vector<uint32_t> words;  // as PICTURE_KEPT's
  ir::Hash name;                // of all that made them
  uint32_t pitch() const { return colour ? 2 * width : (width + 1) / 2; }
  uint32_t at(uint32_t x, uint32_t y, uint32_t channel) const {  // channel 3 of an alpha alone is its one
    const uint32_t w = words[size_t(y) * pitch() + (colour ? 2 * x + channel / 2 : x / 2)];
    return (colour ? channel : x) & 1 ? w >> 16 : w & 0xffffu;
  }
};
struct ImageCopy;  // image.h
struct LayerView;  // layer_read.h
struct PlacedPicture {
  std::array<uint32_t, IMAGE_WORDS> place{};    // PICTURE_WORDS of them, or an image's; the words of the table in it are the table's to fill
  std::shared_ptr<const Cells> kept, narrow;    // either may be missing
  std::shared_ptr<const Cells> points;          // the narrow one's alphas at the four positions, with PICTURE_POINTS
  std::array<std::shared_ptr<const ImageCopy>, 2> copies;  // of an image, whose place it then is
  std::shared_ptr<const LayerView> layer;       // it is a kept one, and none of the above
  std::array<int, 4> reach{};                   // the pixels it can show in: from, up to
};

struct Paint {
  std::array<float, 4> color{};  // solid: premultiplied, encoded. A gradient: its opacity in [3]. A picture: its tint
  uint32_t entity = 0;
  uint32_t what = PAINT_SOLID;   // PAINT_WHAT's word
  uint32_t gradient = 0;         // of Paints::gradients, or of its pictures, images among them

  uint32_t kind() const { return what & 15u; }
  uint32_t blend() const { return PAINT_BLEND(what); }
  bool pictured() const { return kind() >= PAINT_PICTURE; }
  bool whole() const { return kind() == PAINT_PICTURE || kind() == PAINT_LAYER; }  // drawn where it reaches, by a draw without a shape of its own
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
  std::span<const PlacedPicture> pictures{};
  std::optional<C4> base;  // what the draws lie on, opaque; nothing where absent
  const GroupTable* groups = nullptr;

  Paints(std::span<const Paint> d, std::span<const PlacedGradient> g = {}, std::optional<C4> b = {}, const GroupTable* t = nullptr,
         std::span<const PlacedPicture> p = {})
      : draws(d), gradients(g), pictures(p), base(b), groups(t) {}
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
C4 colour_at(const Paint& paint, const Paints& of, int x, int y);
inline C4 colour_at(const Paint& paint, std::span<const PlacedGradient> gradients, int x, int y) {
  return colour_at(paint, Paints({}, gradients), x, y);
}

// sRGB-encoded and linear light, premultiplied; what a colour has beyond its alpha is light added to it.
C4 to_linear(const C4& encoded);
C4 to_encoded(const C4& linear);
C4 blend(uint32_t mode, const C4& below, const C4& colour);
inline bool replaces(uint32_t mode, const C4& colour) { return mode == BLEND_NORMAL && colour[3] == 1u << 24; }
// What it lets through of the 3D scene where it covers, at the four positions of a pixel's samples.
std::array<float, 4> keep_of(const Paint& paint, const Paints& of, const C4& colour, int x, int y);

// What follows the `row_words` of a table's rows: each gradient's place, each list once, and each picture's place. The
// pictures' own words, which can be megabytes, are named and not copied: they go last, from the word that `end_at` is told.
struct PaintTable {
  std::vector<uint32_t> words;
  std::vector<std::shared_ptr<const std::vector<uint32_t>>> pixels;  // each to four words
  size_t pixel_words = 0;
  std::vector<uint32_t> named;  // the words above that count from the first of the pixels
  void end_at(std::span<uint32_t> own, size_t word) const;  // `own`: `words`, wherever they are now
  void put_pixels(std::byte* to) const;
  std::vector<std::array<uint32_t, 2>> at;  // by gradient: its place, its list, from the table's start
  std::vector<uint32_t> pictures;           // by picture: its place
};
PaintTable paint_table(const Paints& paints, size_t row_words);
// A draw's row.
std::array<uint32_t, PAINT_WORDS> paint_row(const Paint& paint, const Paints& of, const PaintTable& table);

}  // namespace palladion::render::coverage2d
