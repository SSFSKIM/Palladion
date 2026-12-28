// What gives off light, summed up in cells: the records that the glow's kernels share (shaders/glow), and its numbers.
#pragma once
#include <cstdint>

#include "palladion/render/cells/abi.h"

namespace palladion::render::glow {

inline constexpr std::uint32_t kWays = 8;        // directions of a cell's map along either side of the octahedron's square
inline constexpr std::uint32_t kDirections = kWays * kWays;
inline constexpr std::uint32_t kKept = 8;        // places of a map's direction that the picture's rays go to
inline constexpr std::uint32_t kMapRays = 16;    // a direction
inline constexpr std::uint32_t kMostSummed = 4096, kMostPicked = 512;  // pieces of a leaf and of a cell's map that are looked at: of more, evenly so many
inline constexpr std::uint32_t kBodyBits = 7;    // of a ray's mask that tell glowing bodies apart: bits 1 to 7; bit 0 is all that doesn't glow

namespace abi {
/// A piece of a triangle that shines, in the anchored world, and its light: radiance as other things get it.
struct Piece {
  float corner[3][3];
  float light[3];
};
static_assert(sizeof(Piece) == 48);
struct Body {
  float place[12];   // from its own frame to the anchored world: a turn and a place, three rows of four
  float per_half;    // halves of cells to a metre
  float side;        // of a cell
  std::uint32_t bits;  // 2^bits halves hold it along an axis
  std::uint32_t mask;  // of the rays that meet it
};
static_assert(sizeof(Body) == 64);

/// What a leaf, a cell or a pair gives off, in 32 numbers while it is summed; no vector over a border of 16 bytes.
struct Sum {
  float light[3];  // radiance times area, over its pieces
  float weight;    // the same as one number (ir::kGlowWeights), by which every mean below counts
  float mid[3];
  float area;
  float normal[3], pad0;
  float low[3], pad1;
  float high[3], pad2;
  float spread[6];   // of the places: xx yy zz xy xz yz
  float normals[6];  // the mean of the normals' squares, in that order
};
static_assert(sizeof(Sum) == 128);
/// The same as a place reads it: what is small against the cell's size is kept so, in 16-bit floats. What it sends by direction
/// is in a map: a leaf's and a cell's is the cell's own (`map`), a pair's comes after those, by its number.
struct Cell {
  float mid[3], size;       // the root of the spread
  float light[3];
  std::uint32_t spread[3];  // over size squared
  std::uint32_t normals[3];
  std::uint32_t normal[2];  // and in the last half how much sqrt(d normals d) counts: 1 of a plane, .9 of a rod, .866 of a ball
  std::uint32_t area;       // over size squared; and nothing
  std::uint32_t box[3];     // half of its sides, and its middle less `mid`, over size
  std::uint32_t from, many; // of a leaf its pieces; of a cell its leaves, by number; of a pair its two
  std::uint32_t map, to;    // the first of the cells' own maps that it holds a part of, and the one after the last
  std::uint32_t name;
};
static_assert(sizeof(Cell) == 96);
/// What of it a tile's cut looks at.
struct Walk {
  float mid[3], size, weight;
  std::uint32_t box[3], from, many;
};
static_assert(sizeof(Walk) == 40);
}  // namespace abi

}  // namespace palladion::render::glow
