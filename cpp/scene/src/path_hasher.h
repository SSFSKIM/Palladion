// path32_hash and draw3_hash (hashes.h) of many paths or 3D draws at once: a frame whose every shape changes names
// hundreds of generated paths of a few hundred bytes each, and BLAKE3 hashes that many short inputs side by side for
// little more than one of them.
//
// A preimage is staged under the count of its 64-byte blocks, and as many as the machine hashes side by side go
// together: every block but the last through the many-input routine, which takes whole blocks alone, and the last, which
// of a path is seldom whole, one at a time; where all of them are whole, as the draws' are, it goes with the others. A
// preimage longer than one chunk (1,024 bytes) goes through the public hasher. The same value by every route.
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
  /// Likewise a 3D draw.
  void add(const Draw3& d, Hash* out);
  /// Makes the hashes of the paths still staged. Nothing is kept of them.
  void finish();
  /// Forgets the paths still staged, whose owner is gone (a frame that threw before its finish()).
  void drop() {
    for (Staged& s : staged_) s.count = 0;
  }
  /// The bytes it holds (a worker's accounting: the hasher is kept across frames).
  std::size_t bytes() const;

  struct Counts {
    std::uint64_t together = 0, alone = 0;  // hashed side by side, and through the public hasher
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
  /// Where a preimage of `length` bytes is to be written before the next call, its last block's rest zeros already;
  /// null where it must go alone.
  std::uint8_t* stage(std::size_t length, Hash* out);
  void staged(std::size_t length);
  void make(std::size_t blocks);

  std::size_t together_;  // how many go at once here
  std::array<Staged, kChunk / kBlock + 1> staged_;
  Counts counts_;
};

}  // namespace palladion::scene::detail
