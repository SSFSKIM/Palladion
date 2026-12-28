// Where light is kept on a body that it wanders in (Surface.inside): some thousands of places on its skin at rest, tied to its triangles so
// that they go along however it bends. How much of the light at one place comes out at another is found once (shares, by walks on the card);
// in a frame the lamps are asked at the places, that light goes through the shares, and a pixel reads what comes out about it.
//
// The places lie evenly at random, none nearer to another that faces its way than about half of how far light goes in there, nearer where
// the skin turns within that distance (a nostril's wing, an ear, a rim) and further where it is flat. Coarser groups of them, each about
// six of the finer ones, stand for what is far off. All of it follows from the shape and the way alone, on every machine alike.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::render::inside {

/// A body's skin at rest, in metres; triangles face outwards.
struct Skin {
  std::span<const std::array<float, 3>> points;
  std::span<const std::uint32_t> corners;  // three a triangle
};
/// On its skin: a triangle and the shares of its second and third corner.
struct Spot {
  std::uint32_t triangle = 0;
  float u = 0, v = 0;
};

struct Places {
  static constexpr std::uint32_t kMost = 16384;   // places of a body
  static constexpr std::uint32_t kSpots = 8;      // where a place asks for its light: itself first, the rest spread over its area
  static constexpr std::uint32_t kLevels = 5;     // the places, and four coarser ones
  /// Places first, then the groups, level by level.
  struct Node {
    std::array<float, 3> at{};
    float reach = 0;  // how far from a place it is read (0 for a group)
    std::array<float, 3> normal{};
    float area = 0;
  };
  std::vector<Node> nodes;
  std::array<std::uint32_t, kLevels + 1> level{};  // the first of each, and how many in all
  std::vector<Spot> spots;                         // kSpots for each place
  std::vector<std::uint32_t> parent;               // of each node, among the nodes; of the coarsest itself
  std::vector<std::uint32_t> first, members;       // of each node, and one more: where its members begin in the second
  /// Which places a point reads: those whose reach touches its cell of side `side`. A cell's place in `cells` is cell_of its three numbers.
  float side = 0;
  std::vector<std::array<std::uint32_t, 2>> cells;  // the first of its places in `inside` and how many; a power of two of them
  std::vector<std::uint32_t> inside;

  std::uint32_t count() const { return level[1]; }
};
/// Of the cells, `mask` one less than how many there are. The shaders have the same (inside/places.slang).
constexpr std::uint32_t cell_of(std::int32_t x, std::int32_t y, std::int32_t z, std::uint32_t mask) {
  return ((std::uint32_t(x) * 73856093u) ^ (std::uint32_t(y) * 19349663u) ^ (std::uint32_t(z) * 83492791u)) & mask;
}

/// `way`: how far light goes in the body before it meets something, by channel, in metres at rest. Without triangles, or of no area, none.
Places places_on(const Skin&, const std::array<double, 3>& way, std::uint32_t most = Places::kMost);

}  // namespace palladion::render::inside
