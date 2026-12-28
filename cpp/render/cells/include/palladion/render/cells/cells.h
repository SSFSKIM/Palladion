// The passes that make a tree of cells (abi.h) on the GPU inside a node of the frame's graph, for whatever its user sums up:
// the light of glowing pieces (cpp/render/glow), or the density and the mean direction of strands.
//
// The user's kernels write a key for each item, 64 bits, all of them ones for an item that is left out, and how many items there
// are; then
//   cells::Passes tree({.key_bits = ..., .sum_bytes = ...}, {.scratch = ..., .args = ..., .product = ..., .rows = ...});
//   tree.order(fragment, "what");   // behind its own passes
//   tree.sums(fragment, "what");    // behind those, and what of the user's puts its items in their order
// and in its record callback hands each of these to tree.record(). What a cell holds is said by a module of the user's that includes
// shaders/cells/sums.slang: a sum's fields, that of an item, and how two are joined (cells::declare). A tree without `sum_bytes` is
// the order, the leaves, the cells and the pairs alone.
//
// What it leaves:
//   in the product  the Head, the leaves, the cells and the pairs (Kept), of the frame's own numbers, at the front of what
//                   the user keeps
//   in scratch      the items' order (Scratch::order) and the sums by number, for the user's next passes.
// All of it is the same on every device but for the sums' last digits: an item's place comes from its key and from where it was
// among the others, and sums are added up in one order.
//
// Its passes are one behind the other: about 14, three for every eight bits of a key, and one for every three.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/render/cells/abi.h"

namespace palladion::render::cells {

struct Shape {
  std::uint32_t key_bits = 64;  // from the lowest on, that two keys can differ in
  std::uint32_t sum_bytes = 0;
};
/// The most of each that a frame has room for. `bits`: the times three lowest of a key that say where in its body an item lies.
struct Room {
  std::uint32_t items = 1, cells = 1, leaves = 1, bits = 1;
  bool operator==(const Room&) const = default;
};
/// Where things lie in the user's scratch, in bytes from where the tree's part of it begins.
struct Scratch {
  std::uint64_t keys = 0, keys_other = 0, order = 0, order_other = 0, counts = 0, runs = 0, cell_keys = 0, levels = 0, level_order = 0, level_starts = 0,
                sums = 0, bytes = 0;
};
Scratch scratch_of(const Shape&, const Room&);
/// The numbers that sums and what a user makes of them are counted by: pairs, cells and leaves (abi.h).
constexpr std::uint64_t numbers(const Room& r) { return 2ull * r.cells + r.leaves; }
struct Kept {
  std::uint64_t head = 0, leaves = 0, cells = 0, pairs = 0, bytes = 0;
};
Kept kept_of(const Room&);
/// Which of the scratch's two orders holds the items' at the end.
std::uint64_t order_at(const Shape&, const Scratch&);

/// For dispatches of the user's own that go by how many there are: a group for each 64 (Leaves, Cells, All) or for each 1024
/// items. Bytes in the slot `args`.
enum class Args : std::uint8_t { Blocks, Leaves, Cells, All };
constexpr std::uint64_t args_at(Args a) { return 16ull * std::uint32_t(a); }
inline constexpr std::uint64_t kArgsBytes = 16 * (4 + kLevels);

struct Slots {
  graph::SlotRef scratch, args, product;  // an own slot of bytes, one of kArgsBytes, and where what is kept goes
  std::uint32_t rows = 0;                 // an own Stream slot that is a table (PassTemplate::table), of kRowBytes a row at least
};
inline constexpr std::uint64_t kRowBytes = 192;

/// A tree's addresses while a pass is recorded. `items`: of the number of keys there are; `things` and `packed`: what the user's own
/// kernels of sums.slang read and write by these names.
struct At {
  std::uint64_t scratch = 0, args = 0, product = 0, items = 0, things = 0, packed = 0;
};

class Passes {
 public:
  Passes(const Shape&, const Slots&);
  /// Behind what the fragment has: the order of the items and all that is in the product; and the sums. `more`: uses that all
  /// of them have as well, after their own.
  void order(graph::Fragment&, const char* name, std::span<const graph::UseTemplate> more = {});
  void sums(graph::Fragment&, const char* name, std::span<const graph::UseTemplate> more = {});
  /// Whether the pass is one of them; then it is recorded. `at` gives the addresses once the pass is open: its uses 0 to 2 are the
  /// slots in their order, and then `more`. `pipelines`: where declare() put its own.
  bool record(graph::RecordContext&, const Room&, std::uint32_t pipelines, const std::function<At(const gpu::PassEncoder&)>& at) const;
  /// What work.slang's kernels find by their push's address, for one of the user's that reads the tree by it: kRowBytes at most.
  void put(std::span<std::byte> row, const Room&, const At&) const;

 private:
  struct Step {
    std::uint32_t pipeline = 0;
    std::uint32_t pass = 0, swapped = 0;
    std::uint32_t groups = 0;    // or by the args, at `by`
    std::uint32_t by = 0;
    bool levels = false;         // it orders the pairs by levels
  };
  Shape shape_;
  Slots slots_;
  struct Part {
    std::vector<Step> steps;
    std::uint32_t first = 0;  // among the fragment's passes
  };
  void append(graph::Fragment&, Part&, const char* name, std::span<const graph::UseTemplate> more);
  Part order_, sums_;
};

/// How many pipelines a tree with sums has.
inline constexpr std::uint32_t kKernels = 13;
/// Adds the kernels to an implementation, those of `sums`, which includes sums.slang, among them where it is not null, and says where its
/// pipelines begin.
std::uint32_t declare(graph::Executable&, std::shared_ptr<const gpu::ShaderModule> sums);

}  // namespace palladion::render::cells
