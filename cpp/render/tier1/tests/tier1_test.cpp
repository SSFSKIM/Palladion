// Tier 1's CPU arithmetic (no device): the node pool's cap (internal.h, most_nodes). The shaders index a
// node's words with 32 bits (tier1_abuf.slang, idx * 8; tile_mtl.mm, n * 5), so a pool of more than
// 2^32 words hands two node indices one storage; Metal's maxBufferLength (20 GB on an M1 Max) allows
// more, Vulkan's maxStorageBufferRange does not. K6.e.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "../src/internal.h"

namespace t1 = palladion::render::tier1::detail;

namespace {

struct Pool {
  const char* name;
  std::uint64_t node_bytes;
  bool tile;
};
constexpr Pool kPools[] = {{"abuf_px_cs", t1::kNodeBytes, false}, {"tile", t1::kTileNodeBytes, true}};
constexpr std::uint64_t kWordBytes = 4, kBoundary = t1::kMostNodeWords * kWordBytes;  // 2^34 bytes

// What any pool from most_nodes must hold to: within the binding, every word index below 2^32, and
// for tile a whole number of nodes per stripe.
void expect_addressable(const Pool& p, std::uint64_t limit) {
  const std::uint64_t n = t1::most_nodes(limit, p.node_bytes, p.tile);
  const std::string what = std::string(p.name) + ", a binding of " + std::to_string(limit) + " bytes";
  EXPECT_LE(n * p.node_bytes, limit) << what;
  EXPECT_LE(n * (p.node_bytes / kWordBytes), t1::kMostNodeWords) << what << ": " << n << " nodes, a word index past 2^32";
  if (p.tile) EXPECT_EQ(n % t1::kTileStripes, 0u) << what;
}

}  // namespace

TEST(Tier1NodePool, ThePoolStaysWithinTheBindingAndTwoToThe32WordsAtUnderAndOverTheBoundary) {
  static_assert(t1::kNodeBytes % kWordBytes == 0 && t1::kTileNodeBytes % kWordBytes == 0);
  for (const Pool& p : kPools) {
    const std::uint64_t words = p.node_bytes / kWordBytes;
    const std::uint64_t at = t1::most_nodes(kBoundary, p.node_bytes, p.tile);
    // At the boundary the binding's nodes are the most whose words 32 bits address.
    std::uint64_t want = t1::kMostNodeWords / words;
    if (p.tile) want = want / t1::kTileStripes * t1::kTileStripes;
    EXPECT_EQ(at, want) << p.name;
    // Just under it: what the binding holds.
    std::uint64_t under = (kBoundary - 1) / p.node_bytes;
    if (p.tile) under = under / t1::kTileStripes * t1::kTileStripes;
    EXPECT_EQ(t1::most_nodes(kBoundary - 1, p.node_bytes, p.tile), under) << p.name;
    // Over it, by one more node (abuf_px_cs) or one more per stripe (tile), and far over it (Metal's
    // 20 GB, any larger binding): no more than at it.
    const std::uint64_t step = p.tile ? t1::kTileStripes * p.node_bytes : p.node_bytes;
    for (std::uint64_t limit : {kBoundary + step, std::uint64_t(20100448256), std::uint64_t(1) << 40})
      EXPECT_EQ(t1::most_nodes(limit, p.node_bytes, p.tile), at) << p.name << ", a binding of " << limit << " bytes";
    for (std::uint64_t limit : {kBoundary - step, kBoundary - 1, kBoundary, kBoundary + 1, kBoundary + step, std::uint64_t(20100448256),
                                std::uint64_t(1) << 40})
      expect_addressable(p, limit);
  }
}

TEST(Tier1NodePool, ABindingBelowOneNodeHoldsNone) {
  EXPECT_EQ(t1::most_nodes(t1::kNodeBytes - 1, t1::kNodeBytes, false), 0u);
  EXPECT_EQ(t1::most_nodes(t1::kNodeBytes, t1::kNodeBytes, false), 1u);
  EXPECT_EQ(t1::most_nodes(t1::kTileStripes * t1::kTileNodeBytes - 1, t1::kTileNodeBytes, true), 0u);
  EXPECT_EQ(t1::most_nodes(t1::kTileStripes * t1::kTileNodeBytes, t1::kTileNodeBytes, true), t1::kTileStripes);
}
