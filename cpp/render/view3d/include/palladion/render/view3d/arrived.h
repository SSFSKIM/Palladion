// The light that comes to places other than from their lamps, as whoever finds it hands it on: shaders/view3d/arrived.slang says
// what it is and has all that writes or reads it.
//
// Whoever finds it makes one product in this form from a view's surfaces, by any means (whole paths; a few rays, and past them what
// is measured). A film uses one of them throughout: what a key instant has and what a frame asks afresh between two then hold the same
// light, and a place that goes over from one to the other changes by its grain alone, never in level. Which one it was, and what
// that one leaves out, is a word of the setting, and never the place's.
#pragma once
#include <cstdint>
#include <initializer_list>

namespace palladion::render::view3d {

///   places   kArrivedBytes a place, by rows of the view's cells of n x n pixels, n of 1, 2, 4 or 8. A place is one pixel's first
///            surface that is lit: which pixel of its cell stands in its fourth word (arrivedPixel; by rows, from 1; 0: the cell has none).
inline constexpr char kArrivedForm[] = "arrived.v1";
enum ArrivedComponent : std::uint32_t { ArrivedPlaces, kArrivedComponents };
inline constexpr std::uint32_t kArrivedWays = 16, kArrivedBytes = 48;
/// What a finder may be asked for alone, so that each can be judged; what is kept is their sum.
enum ArrivedPart : std::uint32_t { ArrivedFromSurfaces = 1, ArrivedFromSky = 2, ArrivedAll = 3 };

constexpr std::uint64_t arrived_places(std::uint32_t width, std::uint32_t height, std::uint32_t cell) {
  return std::uint64_t((width + cell - 1) / cell) * ((height + cell - 1) / cell);
}
/// How wide the cells of a product are, by its bytes; 0: it is of no such view.
constexpr std::uint32_t arrived_cell(std::uint32_t width, std::uint32_t height, std::uint64_t bytes) {
  for (const std::uint32_t n : {1U, 2U, 4U, 8U})
    if (bytes == kArrivedBytes * arrived_places(width, height, n)) return n;
  return 0;
}
static_assert(arrived_cell(2176, 1336, kArrivedBytes * arrived_places(2176, 1336, 2)) == 2);

}  // namespace palladion::render::view3d
