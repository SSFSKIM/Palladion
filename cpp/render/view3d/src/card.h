// The depth and glyph maps use the same anchor pixel. Depth follows the rasterizer's float
// matrix; the inverse glyph map uses the original double matrix so an edge on the pixel grid
// stays there even far from the card's origin.
#pragma once
#include <array>
#include <cstdint>
#include <span>

#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d::detail {

// A function a dx + b dy + c relative to the anchor. The shader sums four pieces of each
// slope ([0..3], [4..7]) times the integer pixel offsets, then c as hi + lo ([8..9]).
// [10] holds the packed anchor. A depth plane also carries sample-offset slopes in [12..13].
using CardPlane = std::array<float, 16>;
CardPlane card_depth_plane(const float mvp[16], std::uint32_t width, std::uint32_t height);

// The inverse homography's three rows, with path point (x/w, y/w) wherever w > 0.
using CardGlyphMap = std::array<CardPlane, 3>;
CardGlyphMap card_glyph_map(const double mvp[16], const float xf[6], std::uint32_t width, std::uint32_t height,
                            std::array<std::uint32_t, 2> anchor);
std::array<std::uint32_t, 2> card_anchor(const float mvp[16], std::uint32_t width, std::uint32_t height);

// Inverse map of centred screen pixels to the card plane, common to
// one draw's glyphs. A zero radius means no safe expansion was found.
struct PlaneSupport {
  PlaneSupport(const double clip[16], std::uint32_t width, std::uint32_t height);
  void expand(CardGlyph&, std::span<const float> curves) const;

 private:
  bool safe_vertices(const CardGlyph&) const;
  double inverse[3][2]{}, projection[4][3]{}, half_size[2], radius = 0;
};

// Each view has its own glyph upload. Replace only the raster enclosures
// of eligible display glyphs; retain the original inverse maps and depth.
void write_plane_glyphs(const PreparedView&, const scene::FrameDescription&, std::uint32_t step,
                        std::span<std::byte> destination);

}  // namespace palladion::render::view3d::detail
