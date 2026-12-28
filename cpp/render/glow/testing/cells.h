// What engine.glow makes of a frame's glowing triangles, on the processor: the same pieces, keys, tree, sums and maps, for the
// tests to hold the kernels to (shaders/glow, shaders/cells). It says the same in the same order, and where the two round
// otherwise a piece at a cell's border may lie in its neighbour.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/glow/abi.h"

namespace palladion::render::glow::testing {

using V = std::array<float, 3>;

/// A triangle in its body's own frame, and its light.
struct Triangle {
  std::array<V, 3> corner;
  V light{1, 1, 1};
  std::uint32_t body = 0;  // of the frame's
  bool both = false;       // it shines from its back, too
};
struct Room {
  std::uint32_t cells = 1u << 14, leaves = 5u << 14;
};

struct Tree {
  cells::abi::Head head{};
  std::vector<std::uint32_t> order;     // which piece comes in each place
  std::vector<cells::abi::Key> keys;    // in that order
  std::vector<cells::abi::Leaf> leaves;
  std::vector<cells::abi::Cell> cells;
  std::vector<cells::abi::Pair> pairs;
  std::uint32_t number_of_cell(std::uint32_t k) const { return head.room + k; }
  std::uint32_t number_of_leaf(std::uint32_t k) const { return 2 * head.room + k; }
};
/// Of keys as they come. `body_bits` lie over 3 * `bits` that say where.
Tree tree_of(std::span<const cells::abi::Key> keys, std::uint32_t bits, const Room& room);

struct Maps {
  // By direction of cell after cell and then of each pair:
  std::vector<std::array<float, 4>> sends;  // the light that gets out that way, and as one number what the body itself hides from afar
  std::vector<float> hidden;                // that times how far off the part is that hides it
  std::vector<float> running;               // by direction, then cell: what all the cells before it send that way, as one number, and after the last what all do
  std::vector<std::array<V, kKept>> kept;   // by cell and direction: places whose light gets out
  std::vector<std::uint8_t> many;           // of those
};

struct Glowing {
  std::vector<abi::Piece> pieces;           // as they are cut
  std::vector<std::uint32_t> body;          // of each
  Tree tree;
  std::vector<abi::Sum> sums;               // by number: of what there is, else zeros
  Maps maps;
};

std::vector<cells::abi::Key> keys_of(std::span<const Triangle>, std::span<const abi::Body>, Glowing& out);
/// `others`: triangles in the anchored world that don't glow, which a map asks about no further off than half of a cell's side.
Glowing glowing(std::span<const Triangle>, std::span<const abi::Body>, std::span<const std::array<V, 3>> others, const Room& room = {}, std::uint32_t rays = kMapRays);

/// Of an abi::Body that keeps still.
abi::Body resting(float side, std::uint32_t bits, V low, std::uint32_t mask = 2);

V way_of(std::uint32_t direction, float u = .5f, float v = .5f);
float weight_of(const V& light);

}  // namespace palladion::render::glow::testing
