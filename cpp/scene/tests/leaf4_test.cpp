// The Draw2 list's leaf of four records (leaf4.h; D18, the composite's 4.4), before it enters a
// description: the many-input routine's prototype against the public keyed hash; the batched
// leaves against the public hasher's, leaf for leaf, over list lengths and orders that cross every
// path (the accumulators kept across windows, a leaf alone at its block count, the short last
// leaf, a leaf over one chunk); the direct-store encoder's bytes against the Encoder's; and goldens
// of the leaf and the list at the counts that cross a leaf and a group, over records' encodings
// (synthetic bytes, so the goldens fix the framing whatever record D18 settles), each preimage
// written here from the contract's text, independently of leaf4.cpp.
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <tuple>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>

#include "blake3_many.h"
#include "palladion/scene/leaf4.h"

namespace palladion::scene {
namespace {

std::string hex(const Bytes& b) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (std::uint8_t x : b) s += {d[x >> 4], d[x & 15]};
  return s;
}

Hash keyed(const Bytes& key32, const std::uint8_t* p, std::size_t n) {
  blake3_hasher h;
  blake3_hasher_init_keyed(&h, key32.data());
  blake3_hasher_update(&h, p, n);
  Hash r;
  blake3_hasher_finalize(&h, r.bytes.data(), 32);
  return r;
}

Bytes leaf_key() {
  Bytes k(32);
  blake3_hasher h;
  blake3_hasher_init(&h);
  blake3_hasher_update(&h, kDraw2Leaf4Domain.data(), kDraw2Leaf4Domain.size());
  blake3_hasher_finalize(&h, k.data(), 32);
  return k;
}

TEST(SceneLeaf4, TheManyInputRoutineIsThePublicKeyedHash) {
  // For n from 1 to 17 at every block count of one chunk: the prototype's routine (blake3_many.h)
  // over n inputs equals the public keyed hash of each. A pin that moves the routine fails here.
  const Bytes key = leaf_key();
  std::uint32_t words[8];
  for (int k = 0; k < 8; ++k)
    words[k] = std::uint32_t(key[4 * k]) | std::uint32_t(key[4 * k + 1]) << 8 | std::uint32_t(key[4 * k + 2]) << 16 |
               std::uint32_t(key[4 * k + 3]) << 24;
  std::mt19937 rng(7);
  for (std::size_t blocks = 1; blocks <= 16; ++blocks)
    for (std::size_t n = 1; n <= 17; ++n) {
      Bytes in(64 * blocks * n);
      for (auto& b : in) b = std::uint8_t(rng());
      std::vector<const std::uint8_t*> ptrs(n);
      for (std::size_t k = 0; k < n; ++k) ptrs[k] = in.data() + 64 * blocks * k;
      Bytes out(32 * n);
      namespace F = blake3_flags;
      blake3_hash_many(ptrs.data(), n, blocks, words, 0, false, F::kKeyedHash, F::kChunkStart, F::kChunkEnd | F::kRoot,
                       out.data());
      for (std::size_t k = 0; k < n; ++k) {
        const Hash want = keyed(key, ptrs[k], 64 * blocks);
        EXPECT_EQ(0, std::memcmp(out.data() + 32 * k, want.bytes.data(), 32))
            << n << " inputs of " << blocks << " blocks, input " << k;
      }
    }
  EXPECT_GE(blake3_simd_degree(), 1u);
}

/// Synthetic records' encodings: record r is `len(r)` bytes, (r * 131 + j * 7) mod 256.
std::size_t synthetic(std::size_t r, std::uint8_t* p, std::size_t (*len)(std::size_t)) {
  const std::size_t n = len(r);
  for (std::size_t j = 0; j < n; ++j) p[j] = std::uint8_t(r * 131 + j * 7);
  return n;
}
std::size_t mixed_len(std::size_t r) { return 60 + (r * 37) % 60; }
/// adv_g4 (M3's measuring order): six of 81 bytes (a fill), then six of 119 (a stroked in-view
/// record), repeated, so that neighbouring leaves fall in three block counts (6, 7 and 8).
std::size_t adv_g4_len(std::size_t r) { return (r / 6) % 2 ? 119 : 81; }
std::size_t long_len(std::size_t r) { return r < 8 || r % 7 == 0 ? kRecordMax : 81; }  // leaves over one chunk

void expect_batched_equals_public(std::size_t records, std::size_t (*len)(std::size_t), Leaf4Counts* counts = nullptr,
                                  std::span<const std::size_t> some = {}) {
  const RecordEncoder enc = [len](std::size_t r, std::uint8_t* p) { return synthetic(r, p, len); };
  const std::size_t leaves = leaf4_count(records);
  std::vector<Hash> batched(leaves), want(leaves);
  for (std::size_t l = 0; l < leaves; ++l) want[l] = leaf4(records, l, enc);
  Leaf4Hasher h;
  if (some.empty()) {
    h.hash_all(records, enc, batched.data());
    for (std::size_t l = 0; l < leaves; ++l) EXPECT_EQ(batched[l], want[l]) << records << " records, leaf " << l;
  } else {
    h.hash(records, some, enc, batched.data());  // leaf some[x] into batched[x]
    for (std::size_t x = 0; x < some.size(); ++x)
      EXPECT_EQ(batched[x], want[some[x]]) << records << " records, leaf " << some[x];
  }
  const Leaf4Counts& c = h.counts();
  EXPECT_EQ(c.leaves, some.empty() ? leaves : some.size());
  EXPECT_EQ(c.many + c.public_alone + c.public_short + c.public_large, c.leaves);
  if (counts) *counts = c;
}

TEST(SceneLeaf4, BatchedLeavesAreThePublicHashersLeaves) {
  for (std::size_t records = 0; records <= 70; ++records) expect_batched_equals_public(records, mixed_len);
  for (std::size_t records : {511u, 512u, 513u, 2048u, 2049u, 4097u, 10001u}) {
    Leaf4Counts c;
    expect_batched_equals_public(records, mixed_len, &c);
    EXPECT_EQ(c.public_short, records % 4 ? 1u : 0u) << records;
    EXPECT_GT(c.many, 0u) << records;
  }
}

TEST(SceneLeaf4, TheAdversarialOrderKeepsItsAccumulatorsAcrossWindows) {
  // adv_g4 over 100,002 records: three block counts in every window. Each window flushes whole
  // multiples of the SIMD width and keeps the rest, so the many-input routine takes every leaf but
  // at most one per block count (alone at the end) and the short last leaf.
  Leaf4Counts c;
  expect_batched_equals_public(100002, adv_g4_len, &c);
  EXPECT_EQ(c.public_short, 1u);
  EXPECT_LE(c.public_alone, 3u);
  EXPECT_EQ(c.public_large, 0u);
  std::printf("adv_g4, 100,002 records: %llu leaves, %llu by the routine in %llu calls, %llu alone, degree %zu\n",
              static_cast<unsigned long long>(c.leaves), static_cast<unsigned long long>(c.many),
              static_cast<unsigned long long>(c.many_calls), static_cast<unsigned long long>(c.public_alone),
              blake3_simd_degree());
}

TEST(SceneLeaf4, ALeafOverOneChunkOrAloneOrShortGoesThroughThePublicHasher) {
  Leaf4Counts c;
  expect_batched_equals_public(4 * 50 + 2, long_len, &c);  // a 256-byte record makes its leaf over 1,024 bytes
  EXPECT_GT(c.public_large, 0u);
  EXPECT_EQ(c.public_short, 1u);
  expect_batched_equals_public(4, mixed_len, &c);  // the lone leaf
  EXPECT_EQ(c.public_alone, 1u);
  EXPECT_EQ(c.many, 0u);
  const std::size_t some[] = {0, 3, 7, 8, 300, 1023};  // leaves chosen out of order of block count
  expect_batched_equals_public(4100, mixed_len, nullptr, some);
}

TEST(SceneLeaf4, AnEncoderThatThrowsLeavesNothingStagedForTheNextCall) {
  // Review finding: a throw after leaves are staged left their bytes and slots in the
  // accumulators, which the next call then flushed into its own output (an index of the earlier
  // call's, perhaps past the end of a shorter request).
  Leaf4Hasher h;
  const RecordEncoder throwing = [](std::size_t r, std::uint8_t* p) {
    if (r >= 600) throw std::runtime_error("encoder");
    return synthetic(r, p, adv_g4_len);
  };
  std::vector<Hash> out(leaf4_count(1000));
  EXPECT_THROW(h.hash_all(1000, throwing, out.data()), std::runtime_error);
  const RecordEncoder enc = [](std::size_t r, std::uint8_t* p) { return synthetic(r, p, mixed_len); };
  // The shorter request's output inside a larger, zeroed buffer: nothing is written past its leaves.
  std::vector<Hash> buffer(leaf4_count(1000));
  h.hash_all(9, enc, buffer.data());
  for (std::size_t l = 0; l < buffer.size(); ++l)
    EXPECT_EQ(buffer[l], l < leaf4_count(9) ? leaf4(9, l, enc) : Hash{}) << "slot " << l;
}

// -- goldens ----------------------------------------------------------------------------------------

/// The contract's leaf, written from its text: u32 record count, per record a u32 length and the
/// encoding, zeros to a whole number of 64-byte blocks.
Bytes leaf_preimage(std::size_t records, std::size_t leaf) {
  Bytes out;
  auto u32 = [&](std::uint32_t v) {
    for (int k = 0; k < 4; ++k) out.push_back(std::uint8_t(v >> (8 * k)));
  };
  const std::size_t first = 4 * leaf, count = std::min<std::size_t>(4, records - first);
  u32(std::uint32_t(count));
  for (std::size_t r = first; r < first + count; ++r) {
    std::uint8_t buf[kRecordMax];
    const std::size_t n = synthetic(r, buf, mixed_len);
    u32(std::uint32_t(n));
    out.insert(out.end(), buf, buf + n);
  }
  while (out.size() % 64) out.push_back(0);
  return out;
}

TEST(SceneLeaf4, Goldens) {
  const Bytes key = leaf_key();
  const RecordEncoder enc = [](std::size_t r, std::uint8_t* p) { return synthetic(r, p, mixed_len); };
  std::vector<std::tuple<std::string, Hash, Bytes>> got;
  for (auto [records, leaf] : {std::pair<std::size_t, std::size_t>{1, 0}, {4, 0}, {5, 1}, {2049, 512}}) {
    Bytes pre;
    const Hash h = leaf4(records, leaf, enc, &pre);
    const Bytes want = leaf_preimage(records, leaf);
    EXPECT_EQ(pre, want) << records << " records, leaf " << leaf;
    EXPECT_EQ(h, keyed(key, want.data(), want.size())) << records << " records, leaf " << leaf;
    got.emplace_back("leaf4-" + std::to_string(records) + "-" + std::to_string(leaf), h, pre);
  }
  for (std::size_t records : {0u, 1u, 4u, 5u, 2048u, 2049u, 4097u}) {
    Bytes pre;
    const Hash h = draw2_list_hash(kDraw2ListDomain, records, enc, &pre);
    // The root by hand: the domain behind its u64 length, the u64 leaf count, the u64 group count,
    // each group's hash over its leaves (leaf-group.v1, 512 leaves by position).
    const std::size_t leaves = leaf4_count(records), groups = (leaves + 511) / 512;
    Bytes root;
    auto u64 = [&](std::uint64_t v) {
      for (int k = 0; k < 8; ++k) root.push_back(std::uint8_t(v >> (8 * k)));
    };
    u64(kDraw2ListDomain.size());
    root.insert(root.end(), kDraw2ListDomain.begin(), kDraw2ListDomain.end());
    u64(leaves);
    u64(groups);
    for (std::size_t g = 0; g < groups; ++g) {
      Encoder e(kLeafGroupDomain);
      const std::size_t n = std::min<std::size_t>(512, leaves - 512 * g);
      e.u64(n);
      for (std::size_t l = 512 * g; l < 512 * g + n; ++l) {
        const Bytes p = leaf_preimage(records, l);
        e.hash(keyed(key, p.data(), p.size()));
      }
      const Hash gh = e.done();
      root.insert(root.end(), gh.bytes.begin(), gh.bytes.end());
    }
    EXPECT_EQ(pre, root) << records << " records";
    got.emplace_back("list4-" + std::to_string(records), h, pre);
  }
  if (const char* out = std::getenv("PLD_SCENE_WRITE_LEAF4_GOLDENS")) {
    std::ofstream f(out);
    f << "# Goldens of the Draw2 list's leaf of four records and of its list hash (leaf4.h; D18, the\n"
         "# composite's 4.4 at 4f6728559), over synthetic records' encodings as leaf4_test.cpp makes\n"
         "# them: <name> <BLAKE3-256 hex> <preimage hex> (a leaf's padded bytes; a list's root).\n"
         "# A difference is an epoch change that goes through the composite's writer; never regenerate to pass.\n";
    for (const auto& [name, h, pre] : got) f << name << " " << h.hex() << " " << hex(pre) << "\n";
    return;
  }
  std::ifstream in(PLD_SCENE_LEAF4_GOLDENS);
  ASSERT_TRUE(in) << PLD_SCENE_LEAF4_GOLDENS;
  std::map<std::string, std::pair<std::string, std::string>> golden;
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream ls(line);
    std::string name, h, pre;
    ls >> name >> h >> pre;
    golden[name] = {h, pre};
  }
  EXPECT_EQ(golden.size(), got.size());
  for (const auto& [name, h, pre] : got) {
    ASSERT_TRUE(golden.count(name)) << name << " has no golden";
    EXPECT_EQ(h.hex(), golden[name].first) << name;
    EXPECT_EQ(hex(pre), golden[name].second) << name;
  }
}

}  // namespace
}  // namespace palladion::scene
