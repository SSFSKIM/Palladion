// Things summed up in cells: many small ones (the pieces of what gives off light, the strands of a coat) as a tree that is made
// anew in a frame. What the kernels of shaders/cells and who reads their tree share.
//
// Every item has a key of up to 64 bits, whose uppermost say which body it belongs to and whose lowest say where in that body's
// own frame it lies: three bits, one an axis, for each halving of a cube. Items in the order of their keys lie in cells one
// after another, so everything here is a stretch of that order:
//   a leaf    the items in one cube of the finest size,
//   a cell    those in one of twice its side: up to eight leaves. A film's sizes are chosen so that cells fit into `cells`,
//   a pair    of cells or of smaller pairs: the tree above them, by the keys' shared beginnings, a halving at a time.
// Where a frame has more than there is room for, leaves and cells are all twice as large, or four times: nothing is left out.
//
// One number says which of them something is: pairs from 0, cells from `cells` on, leaves from twice `cells` on.
#pragma once
#include <cstdint>

namespace palladion::render::cells {

inline constexpr std::uint32_t kGrowths = 8;      // sizes that are tried, each twice the one before
inline constexpr std::uint32_t kSharedSteps = 3;  // bits of a key that one pass of sums upward takes
inline constexpr std::uint32_t kLevels = 64 / kSharedSteps + 1;
inline constexpr std::uint32_t kNoKey = ~0u;      // both words of an item that is left out: it comes after all others

namespace abi {
struct Key {
  std::uint32_t low, high;
};
/// What a tree says of itself, at its beginning.
struct Head {
  std::uint32_t items;    // with a key
  std::uint32_t growth;   // how many times all sizes were doubled
  std::uint32_t leaves, cells, pairs;  // how many there are
  std::uint32_t root;     // the number of the one that holds them all; ~0 where there is none
  std::uint32_t room;     // for cells: `cells` above
  std::uint32_t leaf_room;
};
static_assert(sizeof(Head) == 32);
struct Leaf {
  std::uint32_t first, count;  // items in the order
  std::uint32_t cell;          // which it lies in, from 0
};
struct Cell {
  std::uint32_t first, count;  // leaves, from 0
  std::uint32_t body;          // the keys' body
  std::uint32_t name;          // a number of its own, the same in every frame that has it
};
struct Pair {
  std::uint32_t left, right;   // numbers
  std::uint32_t first, last;   // the cells below it, from 0
};
}  // namespace abi
}  // namespace palladion::render::cells
