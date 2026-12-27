// In which order the cards of a frame with a shutter lie over one another (card_pictures.h). A pixel goes through them from
// the nearest to the farthest, all moments of one before the next, so there is one order for the whole shutter and for the
// whole picture. Cards that stand on one another, go through one another, or lie in a ring have none as they are, and are
// cut along the lines where their planes meet: each piece has a place of its own in the order, and the kernels read of a
// card at a pixel and a moment only what lies on the piece's side (shaders/view3d/moment_cards.slang).
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/render/coverage2d/plane_draw.h"
#include "palladion/render/view3d/card_pictures.h"

namespace palladion::render::view3d::card_order {
using U = std::uint32_t;
constexpr double kPlane = 0x1p-17;  // of a depth: cards no further apart lie in one plane, of matrices in floats

using Outline = std::vector<std::array<double, 2>>;  // convex, in the picture's pixels
// Where a card lies in one of the shutter's two views: its depth at a pixel, as CardPictures::Card's depth_at, and what of
// it a frame of the size, and a little more, shows.
struct Lying {
  std::array<double, 3> depth{};
  Outline at;
};
// `box`: of the drawing, in its own space, y up. `map`: to the picture, of which what `keep` has is shown.
Outline outline_of(const std::array<double, 4>& box, const coverage2d::PlaneMap& map, U width, U height);

struct Piece {
  U card = 0;
  bool leans = false;
  std::array<Outline, 2> at;                // in the two views
  std::vector<CardPictures::Cut> cuts;      // at the shutter's start and at its end
};
struct Views {
  U width, height;
  std::array<double, 2> times;  // of the shutter, at which they are
};
// `lying`: by the scene's cards, in each view, nothing where it isn't seen. `upright`: those that are parallel to the picture,
// in their order, the nearest first, which they keep, and whole. `leaning`: the others. At most `most` pieces: past that a card is left
// whole where most of it is right.
std::vector<Piece> arrange(const std::vector<std::array<std::optional<Lying>, 2>>& lying, const std::vector<U>& upright, const std::vector<U>& leaning,
                           const Views&, std::size_t most);

}  // namespace palladion::render::view3d::card_order
