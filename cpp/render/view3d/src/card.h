// The depth and glyph maps use the same anchor pixel. Depth follows the rasterizer's float
// matrix; the inverse glyph map uses the original double matrix so an edge on the pixel grid
// stays there even far from the card's origin.
#pragma once
#include <array>
#include <cstdint>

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

}  // namespace palladion::render::view3d::detail
