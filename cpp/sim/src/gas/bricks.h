// Which bricks there are: about the stuff in the finest cells that it needs, each coarser level a brick wider round the finer one.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::sim::gas {

/// A brick's level and place in one number, in whose order bricks stand: by level, then z, y, x.
using Key = std::uint64_t;
using Place = std::array<std::int32_t, 3>;
inline constexpr std::int32_t kFarthest = 1 << 19;  // bricks from the middle; a place is held within
Key key_of(std::uint32_t level, const Place& at);
std::uint32_t level_of(Key k);
Place place_of(Key k);

/// What a carrying said of a brick: its highest stuff, and how rough it is in each eighth.
using Most = std::array<float, 9>;

struct Rules {
  std::uint32_t top = 4;     // the coarsest level; the one below it is the coarsest that keeps stuff
  float some = .004f;        // stuff below it is none
  float rough = .05f;
  bool ground = false;
};
/// The bricks that there are to be: `keys` in order with what is said of each, and the places of the finest level that have to be
/// there whatever they hold (a source's).
std::vector<Key> bricks_of(std::span<const Key> keys, std::span<const Most> most, std::vector<Place> sources, const Rules& rules);

inline constexpr std::uint32_t kNone = ~0u;
/// Of each brick, which one is at each of the 27 places round it (x first, then y, from -1 to 1), and which lies above it.
struct Beside {
  std::vector<std::array<std::uint32_t, 27>> beside;
  std::vector<std::uint32_t> up;
};
Beside beside_of(std::span<const Key> keys);

}  // namespace palladion::sim::gas
