// The frame cache's entries (frame_cache.h), with no GPU: what a load serves and what it refuses.
// A wrong hit serves a wrong frame without a sound, so every refusal the header promises is
// exercised here; the render-side properties (G6) are in delegate_gpu_test.
#include <gtest/gtest.h>

#include <fstream>
#include <thread>

#include "palladion/render/delegate/frame_cache.h"

namespace dl = palladion::render::delegate;
namespace fs = std::filesystem;
using palladion::ir::Hash;

namespace {

Hash hash_of(std::uint8_t v) {
  Hash h;
  for (std::size_t i = 0; i < h.bytes.size(); ++i) h.bytes[i] = std::uint8_t(v + i * 7);
  return h;
}

// A frame with flat regions and noise, as rendered frames have both.
std::vector<std::uint8_t> frame_bytes(std::uint32_t w, std::uint32_t h, std::uint32_t seed) {
  std::vector<std::uint8_t> b(std::size_t(w) * h * 4);
  std::uint32_t x = seed * 2654435761u + 1;
  for (std::size_t i = 0; i < b.size(); ++i) {
    x = x * 1664525u + 1013904223u;
    b[i] = (i / 4) % w < w / 2 ? std::uint8_t(seed) : std::uint8_t(x >> 24);
  }
  return b;
}

std::vector<std::uint8_t> read(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}
void overwrite(const fs::path& p, const std::vector<std::uint8_t>& b) {
  std::ofstream(p, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(b.data()), b.size());
}

class FrameCacheTest : public ::testing::Test {
 protected:
  void SetUp() override {
    root = fs::temp_directory_path() / ("pld-frame-cache-" + std::to_string(::getpid()) + "-" +
                                        ::testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::remove_all(root);
  }
  void TearDown() override { fs::remove_all(root); }
  fs::path root;
  const Hash epoch = hash_of(200);
};

TEST_F(FrameCacheTest, AnEntryLivesUnderItsEpochAndKeyAndRoundTrips) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(3);
  const std::string k = key.hex();
  EXPECT_EQ(cache.path_of(key), root / "frames" / epoch.hex().substr(0, 16) / k.substr(0, 2) / (k + ".frame"));
  EXPECT_FALSE(cache.load(key, 64, 32));  // absent: a miss
  const auto px = frame_bytes(64, 32, 9);
  std::string error;
  ASSERT_TRUE(cache.store(key, 64, 32, px, &error)) << error;
  const auto e = cache.load(key, 64, 32);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->rgba8, px);
  EXPECT_EQ(e->digest, palladion::ir::blake3(px));
  // Only the entry is left: no temporary.
  std::size_t files = 0;
  for (const auto& f : fs::recursive_directory_iterator(root))
    if (f.is_regular_file()) ++files;
  EXPECT_EQ(files, 1u);
  // The header as frame_cache.h states it.
  const auto bytes = read(cache.path_of(key));
  ASSERT_GE(bytes.size(), dl::FrameCache::kHeaderBytes);
  EXPECT_EQ(std::string(bytes.begin(), bytes.begin() + 8), "PLDFRAME");
  EXPECT_TRUE(std::equal(key.bytes.begin(), key.bytes.end(), bytes.begin() + 32));
}

TEST_F(FrameCacheTest, AnotherEpochSeesNothing) {
  const dl::FrameCache a(root / "frames", epoch), b(root / "frames", hash_of(201));
  ASSERT_TRUE(a.store(hash_of(1), 8, 8, frame_bytes(8, 8, 1)));
  EXPECT_FALSE(b.load(hash_of(1), 8, 8));
}

TEST_F(FrameCacheTest, AMisfiledEntryDoesNotAnswerForAnotherKey) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash a = hash_of(1), b = hash_of(2);
  ASSERT_TRUE(cache.store(a, 16, 16, frame_bytes(16, 16, 1)));
  fs::create_directories(cache.path_of(b).parent_path());
  fs::copy_file(cache.path_of(a), cache.path_of(b));  // a's entry under b's name
  EXPECT_FALSE(cache.load(b, 16, 16));
  EXPECT_TRUE(cache.load(a, 16, 16));
}

TEST_F(FrameCacheTest, AnEntryOfAnotherSizeIsAMiss) {
  const dl::FrameCache cache(root / "frames", epoch);
  ASSERT_TRUE(cache.store(hash_of(1), 16, 8, frame_bytes(16, 8, 1)));
  EXPECT_FALSE(cache.load(hash_of(1), 8, 16));
  EXPECT_FALSE(cache.load(hash_of(1), 16, 9));
  EXPECT_TRUE(cache.load(hash_of(1), 16, 8));
}

TEST_F(FrameCacheTest, ATornOrDamagedEntryIsAMissAndIsReplaced) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(5);
  const auto px = frame_bytes(32, 32, 5);
  ASSERT_TRUE(cache.store(key, 32, 32, px));
  const fs::path p = cache.path_of(key);
  const auto good = read(p);
  // Torn at every kind of place: in the header, at its end, inside the frame, one byte short.
  for (std::size_t n : {std::size_t(0), std::size_t(7), dl::FrameCache::kHeaderBytes, good.size() / 2, good.size() - 1}) {
    overwrite(p, std::vector<std::uint8_t>(good.begin(), good.begin() + n));
    EXPECT_FALSE(cache.load(key, 32, 32)) << "torn at " << n;
  }
  // One flipped bit anywhere in the compressed frame: zstd's content checksum (or the frame's
  // own structure) refuses it.
  for (std::size_t at = dl::FrameCache::kHeaderBytes; at < good.size(); at += std::max<std::size_t>(1, (good.size() - dl::FrameCache::kHeaderBytes) / 37)) {
    auto bad = good;
    bad[at] ^= 0x10;
    overwrite(p, bad);
    EXPECT_FALSE(cache.load(key, 32, 32)) << "bit flipped at " << at;
  }
  // Header fields: version, layout, codec, reserved, both lengths.
  for (std::size_t at : {std::size_t(8), std::size_t(12), std::size_t(24), std::size_t(28), std::size_t(96), std::size_t(104), std::size_t(120)}) {
    auto bad = good;
    bad[at] ^= 1;
    overwrite(p, bad);
    EXPECT_FALSE(cache.load(key, 32, 32)) << "header byte " << at;
  }
  // Trailing bytes after the frame.
  auto longer = good;
  longer.push_back(0);
  overwrite(p, longer);
  EXPECT_FALSE(cache.load(key, 32, 32));
  // The next store replaces it.
  ASSERT_TRUE(cache.store(key, 32, 32, px));
  ASSERT_TRUE(cache.load(key, 32, 32));
  EXPECT_EQ(cache.load(key, 32, 32)->rgba8, px);
}

TEST_F(FrameCacheTest, TheDigestIsRecomputedOnlyWhenAsked) {
  dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(6);
  ASSERT_TRUE(cache.store(key, 8, 8, frame_bytes(8, 8, 6)));
  auto bytes = read(cache.path_of(key));
  bytes[64] ^= 1;  // the stated digest only
  overwrite(cache.path_of(key), bytes);
  EXPECT_TRUE(cache.load(key, 8, 8));
  cache.verify_digest = true;
  EXPECT_FALSE(cache.load(key, 8, 8));
}

TEST_F(FrameCacheTest, ATemporaryIsNeverRead) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(7);
  const auto entry = cache.encode(key, 8, 8, frame_bytes(8, 8, 7));
  const fs::path p = cache.path_of(key);
  fs::create_directories(p.parent_path());
  overwrite(p.parent_path() / ("." + p.filename().string() + ".0123456789abcdef.tmp"), entry);
  EXPECT_FALSE(cache.load(key, 8, 8));
}

TEST_F(FrameCacheTest, WritersOfOneKeyLeaveOneWholeEntry) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(8);
  const auto px = frame_bytes(128, 64, 8);
  std::vector<std::thread> t;
  for (int i = 0; i < 8; ++i)
    t.emplace_back([&] {
      for (int k = 0; k < 10; ++k) EXPECT_TRUE(cache.store(key, 128, 64, px));
    });
  for (auto& x : t) x.join();
  ASSERT_TRUE(cache.load(key, 128, 64));
  EXPECT_EQ(cache.load(key, 128, 64)->rgba8, px);
  std::size_t files = 0;
  for (const auto& f : fs::recursive_directory_iterator(root))
    if (f.is_regular_file()) ++files;
  EXPECT_EQ(files, 1u);
}

TEST_F(FrameCacheTest, AStoreThatCannotWriteSaysWhyAndLeavesNothing) {
  const dl::FrameCache cache(root / "frames", epoch);
  fs::create_directories(root);
  overwrite(root / "frames", {1});  // a file where the directory would be
  std::string error;
  EXPECT_FALSE(cache.store(hash_of(9), 4, 4, frame_bytes(4, 4, 9), &error));
  EXPECT_FALSE(error.empty());
  EXPECT_FALSE(cache.store(hash_of(9), 4, 4, std::vector<std::uint8_t>(3), &error));  // bytes of another size
}

}  // namespace
