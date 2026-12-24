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

// A display glyph's quad must reach every pixel whose footprint meets its ink, whatever basis its
// path is written in. Keep the ordinary padded quad where it does at every step. Otherwise give the
// glyph a box in the card's plane, one for all steps like that padding, and an identity transform:
// a display card's colour reads neither. A glyph stays as it was if at any step its view has a
// horizon in reach or the box's corners would not survive the vertex stage's float arithmetic. Steps at
// which the card is far smaller than at others have no say, and those at which it has no area none at all.
// clips: the card's double clip matrix at every step, or one for all.
struct Outline {
  std::span<const float> curves;  // two float4s a curve, the first three points its controls
  double lo[2], hi[2];            // the bounds of the controls
};
Outline outline_of(std::span<const float> curves);
// outlines[i] is glyphs[i]'s.
void cover_card(std::span<CardGlyph> glyphs, std::span<const Outline* const> outlines,
                std::span<const std::array<double, 16>> clips, std::uint32_t width, std::uint32_t height);

// prepare_view without the pass above: Tier 1's own records, byte for byte. For comparisons.
PreparedView prepare_tier1(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&);
// A card read as a picture has no glyphs here, and so keeps out of it.
void cover_cards(PreparedView&, const scene::FrameDescription&, const Pictured& = {});

}  // namespace palladion::render::view3d::detail
