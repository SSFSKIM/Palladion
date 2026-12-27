// In which order the cards of a frame with a shutter lie over one another (card_pictures.h). A pixel goes through them from
// the nearest to the farthest, all moments of one before the next, so there is one order for the whole shutter and for the
// whole picture. Cards that stand on one another, go through one another, or lie in a ring have none as they are, and are
// cut along the lines where their planes meet: each piece has a place of its own in the order, and the kernels read of a
// card at a pixel and a moment only what lies on the piece's side (shaders/view3d/moment_cards.slang).
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/view3d/card_pictures.h"

namespace palladion::render::view3d::card_order {
using U = std::uint32_t;
constexpr double kPlane = 0x1p-17;  // of a depth: cards no further apart lie in one plane, of matrices in floats

using Outline = std::vector<std::array<double, 2>>;  // convex, in the picture's pixels
using Depth = std::array<double, 3>;
using Back = std::array<double, 9>;  // from a pixel back to the drawing, by columns
struct Sweep {
  std::array<Depth, CardPictures::kMoments + 2> depth{};  // first, the eight moments, last
  Outline at;  // bounds every place it passes
  void extend();  // from the eight moments to the ends, as the pixels read them
};
// Bounds what the frame reads of a drawing's box. The maps are those of its eight moments, mixed before dividing.
Outline swept(const std::array<double, 4>& box, std::span<const Back, CardPictures::kMoments> maps, U width, U height);

struct Piece {
  U card = 0;
  bool leans = false;
  Outline at;                              // swept, on the side of all its cuts
  std::vector<CardPictures::Cut> cuts;      // at the shutter's start and at its end
};
// `lying`: by the scene's cards. `upright`: the chain of those parallel to the picture in one order throughout,
// the nearest first. `leaning`: the others. At most `most` pieces: past that a card is left whole where most of it is right.
std::vector<Piece> arrange(const std::vector<Sweep>& lying, const std::vector<U>& upright, const std::vector<U>& leaning,
                           U width, U height, std::size_t most);

}  // namespace palladion::render::view3d::card_order
