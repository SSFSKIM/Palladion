// The samples of a frame's gases (scene::Cloud::Gas): blocks as ir/field_block.h says, which the device keeps as they lie in their files.
// And how the form of each is laid out for the frame's moment, which the node that works it out (bodies.h, engine.clouds.shape) and all who read
// it go by: in bricks of 8 x 8 x 8 cells, that are there where either sample has one or what is in one comes by, as fine as the finest of
// those. So what is empty takes no room, and what is smooth little.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/blobs.h"
#include "palladion/ir/field_block.h"
#include "palladion/render/loop/residency.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

/// A gas's form. Its space is cut into blocks of 8 cells a side; a brick of level L has as many cells, each 2^L of the blocks' wide, and lies on
/// a multiple of its own size. Blocks are named by groups of 4 x 4 x 4: one in which nothing is says so itself, so that a trail through
/// a wide space takes little.
struct GasForm {
  static constexpr std::uint32_t kSide = 8, kGroup = 4, kInGroup = kGroup * kGroup * kGroup, kLevels = 5, kFar = 5;
  static constexpr std::uint32_t kEmpty = 0x80000000u;
  // Of the picture that holds it, in texels, where there is a number and no other word (gas_bricks.slang): the most that lie beside each other.
  static constexpr std::uint32_t kWide = 4096, kBricksAcross = 45, kBrickWide = 90, kBrickHigh = 10, kBlocksAcross = 506, kBlocksSide = 8;
  std::array<double, 3> low{};              // where its blocks begin, in the gas's space
  double cell = 0;                          // of level 0
  std::uint32_t finer = 1;                  // looks a side in a cell: more than one where the samples' cells are as many times smaller
  std::array<std::uint32_t, 3> blocks{};    // an even number, on even places, so that its light's cells stay on one lattice whatever comes and goes
  std::array<std::uint32_t, 3> before{};    // blocks from the last multiple of the longest brick to where these begin
  std::array<std::uint32_t, 3> groups{};
  std::vector<std::uint32_t> tops;          // a group's: which of `words`' 64s, or kEmpty and how many groups it is to one that has some, up to kFar
  std::vector<std::uint32_t> words;         // a block's: which of the bricks it is in, times 8, and that one's level; or kEmpty and how many blocks it is to one, up to kFar
  struct Brick {
    std::uint32_t at[2];   // its first block, from that multiple on: x | y << 16, z | level << 16
    std::uint32_t way[2];  // halves x | y << 16, z: metres a second, what goes there by a sample that has no brick there itself
  };
  std::vector<Brick> bricks;
  std::uint32_t per_row() const { return std::clamp(kWide / groups[0], 1u, groups[2]); }  // slices of its groups beside each other
  /// Where in the picture its blocks and its bricks begin, in rows of theirs, if its groups begin at the texel `y`; and where all of it ends.
  struct Rows { std::uint32_t blocks, bricks, end; };
  Rows rows(std::uint32_t y) const {
    const auto up = [](std::size_t n, std::uint32_t by) { return std::uint32_t((n + by - 1) / by); };
    Rows r{};
    r.blocks = up(std::size_t(y) + std::size_t(up(groups[2], per_row())) * groups[1], kBlocksSide);
    r.bricks = up(std::size_t(r.blocks + up(words.size() / kInGroup, kBlocksAcross)) * kBlocksSide, kBrickHigh);
    r.end = (r.bricks + up(bricks.size(), kBricksAcross)) * kBrickHigh;
    return r;
  }
  /// A block's word; where its group has none, kEmpty and nothing more.
  std::uint32_t word(std::uint32_t x, std::uint32_t y, std::uint32_t z) const {
    const std::uint32_t top = tops[x / kGroup + groups[0] * (y / kGroup + groups[1] * std::size_t(z / kGroup))];
    return top & kEmpty ? kEmpty : words[std::size_t(top) * kInGroup + x % kGroup + kGroup * (y % kGroup + kGroup * (z % kGroup))];
  }
};

class Gases {
 public:
  struct Sample {
    ir::FieldHead head;
    ir::Blobs::Held held;
    std::uint32_t place;  // in set()
  };
  /// Null where the scenes have none. Throws std::runtime_error, naming it, for a sample that is missing or is none.
  static std::shared_ptr<const Gases> of(loop::ResidentStore&, std::span<const scene::Scene3* const>, std::shared_ptr<const ir::Blobs>);
  const std::shared_ptr<const loop::ResidentSet>& set() const { return set_; }
  const Sample& sample(const ir::Hash& blob) const { return samples_.at(blob); }
  const GasForm& form(const scene::Cloud& gas) const { return forms_.at(gas.hash); }

 private:
  std::shared_ptr<const loop::ResidentSet> set_;
  std::map<ir::Hash, Sample> samples_;
  std::map<ir::Hash, GasForm> forms_;  // by scene::Cloud::hash
};

/// Bricks of a frame's gases, all together: a run writes 60,000 at the most (package.fbs GasSolver), and two samples of one lie nearly alike.
inline constexpr std::size_t kMostGasBricks = 66'000;
inline constexpr std::uint32_t kMostGasRows = 16'000;  // and texels that their part of the picture is high
/// The form of a gas that stands between these two; `most`: bricks, above which its cells are twice as long, and above as large a part of
/// the rows.
GasForm gas_form(const scene::Cloud::Gas&, const Gases::Sample& was, const Gases::Sample& is, std::size_t most = kMostGasBricks);

}  // namespace palladion::render::view3d
