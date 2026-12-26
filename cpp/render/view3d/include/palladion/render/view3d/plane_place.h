// Where a pixel of a view lies on a card's drawing, for a card at any angle and a drawing in plan (rule 12 of
// docs/doperpowers/specs/2026-12-23-c12-card-pictures-design.md). shaders/view3d/plane_place.slang reads the same numbers.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::render::view3d {

// A card's plane as a view has it at one moment. Pixels are places in the picture, a pixel's middle at a half, y down. All
// sixteen are polynomials in the card's pose and the camera's: between two moments they are mixed, and divided after that.
struct PlanePlace {
  std::array<double, 9> to{};      // by columns: (pixel, 1) to the drawing's (x, y, 1), times `det` and a number that is positive where it shows
  std::array<double, 3> away{};    // of (pixel, 1), over `det`: one over the distance ahead of the eye; 1 without perspective
  std::array<double, 3> depth{};   // of (pixel, 1), over `det`: the depth that the raster has, the greater the nearer
  double det = 0;                  // below 0 where the drawing's back is seen
};
struct PlaneSpot {
  double x = 0, y = 0;              // in the drawing
  std::array<double, 4> slopes{};   // gained by a pixel along x, then along y
  double away = 0, depth = 0;       // `away` also where it doesn't show, and there it may be 0 or less
  bool shows = false, back = false;
};
PlaneSpot plane_spot(const PlanePlace&, double px, double py);
PlanePlace between(const PlanePlace&, const PlanePlace&, double t);

// Of a card at one of the shutter's steps.
PlanePlace plane_place(const scene::FrameDescription&, std::uint32_t card, std::uint32_t width, std::uint32_t height, std::uint32_t step);

}  // namespace palladion::render::view3d
