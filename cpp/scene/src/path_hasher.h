// path32_hash (hashes.h) of many paths at once: a frame whose every shape changes names hundreds of generated paths of a
// few hundred bytes each, and BLAKE3 hashes that many short inputs side by side for little more than one of them.
//
// A path is staged under the count of its preimage's 64-byte blocks, and as many as the machine hashes side by side
// go together: every block but the last through the many-input routine, which takes whole blocks alone, and the last,
// which is seldom whole, one path at a time. A preimage longer than one chunk (1,024 bytes) goes through the public
// hasher. The same value by every route.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene::detail {

class PathHasher {
 public:
  PathHasher();
  /// Stages a path; *out is its hash after the next finish() at the latest.
  void add(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Hash* out, std::span<const float> widths = {});
  /// Makes the hashes of the paths still staged. Nothing is kept of them.
  void finish();
  /// Forgets the paths still staged, whose owner is gone (a frame that threw before its finish()).
  void drop() {
    for (Staged& s : staged_) s.count = 0;
  }
  /// The bytes it holds (a worker's accounting: the hasher is kept across frames).
  std::size_t bytes() const;

  struct Counts {
    std::uint64_t together = 0, alone = 0;  // paths hashed side by side, and through the public hasher
  };
  const Counts& counts() const { return counts_; }

 private:
  static constexpr std::size_t kChunk = 1024, kBlock = 64, kMost = 16;  // BLAKE3's, and its widest machine's side by side
  struct Staged {  // the paths of one block count
    std::vector<std::uint8_t> bytes;  // each one's preimage, zeros to whole blocks
    std::array<std::uint32_t, kMost> length{};
    std::array<Hash*, kMost> out{};
    std::size_t count = 0;
  };
  void make(std::size_t blocks);

  std::size_t together_;  // how many go at once here
  std::array<Staged, kChunk / kBlock + 1> staged_;
  Counts counts_;
};

}  // namespace palladion::scene::detail
