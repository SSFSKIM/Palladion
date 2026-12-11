// The frame cache's entries (frame_cache.h), with no GPU: what a load serves and what it refuses.
// A wrong hit serves a wrong frame without a sound, so every refusal the header promises is
// exercised here; the render-side properties (G6) are in delegate_gpu_test.
#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fstream>
#include <future>
#include <memory>
#include <thread>

#include <zstd.h>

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
  // Header fields: version, layout, codec, reserved, the stated digest, both lengths, the check.
  for (std::size_t at : {std::size_t(8), std::size_t(12), std::size_t(24), std::size_t(28), std::size_t(64),
                         std::size_t(96), std::size_t(104), std::size_t(112), std::size_t(127)}) {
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
  // A wrong stated digest under a header check that agrees with it (a writer's bug, not damage):
  // only recomputing the digest catches it.
  bytes[64] ^= 1;
  const Hash check = palladion::ir::blake3(std::span<const std::uint8_t>(bytes.data(), 112));
  std::copy(check.bytes.begin(), check.bytes.begin() + 16, bytes.begin() + 112);
  overwrite(cache.path_of(key), bytes);
  EXPECT_TRUE(cache.load(key, 8, 8));
  cache.verify_digest = true;
  EXPECT_FALSE(cache.load(key, 8, 8));
}

TEST_F(FrameCacheTest, AFileLongerThanItsFrameCouldBeIsNotRead) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(10);
  ASSERT_TRUE(cache.store(key, 16, 16, frame_bytes(16, 16, 10)));
  const fs::path p = cache.path_of(key);
  // A sparse file of 4 GiB under the key's name: refused by its size, before it is read.
  fs::resize_file(p, std::uintmax_t(1) << 32);
  EXPECT_FALSE(cache.load(key, 16, 16));
  fs::remove(p);
  ASSERT_TRUE(cache.store(key, 16, 16, frame_bytes(16, 16, 10)));
  EXPECT_TRUE(cache.load(key, 16, 16));
}

// The entry `good` with its body replaced by `body`, its header (the compressed length, the
// header check) made consistent with it: only the zstd frame itself can refuse it.
std::vector<std::uint8_t> with_body(const std::vector<std::uint8_t>& good, const std::vector<std::uint8_t>& body) {
  std::vector<std::uint8_t> e(good.begin(), good.begin() + dl::FrameCache::kHeaderBytes);
  for (int i = 0; i < 8; ++i) e[104 + i] = std::uint8_t(std::uint64_t(body.size()) >> (8 * i));
  const Hash check = palladion::ir::blake3(std::span<const std::uint8_t>(e.data(), 112));
  std::copy(check.bytes.begin(), check.bytes.begin() + 16, e.begin() + 112);
  e.insert(e.end(), body.begin(), body.end());
  return e;
}

std::vector<std::uint8_t> zstd_frame(std::span<const std::uint8_t> src, bool checksum) {
  std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> c(ZSTD_createCCtx(), &ZSTD_freeCCtx);
  ZSTD_CCtx_setParameter(c.get(), ZSTD_c_checksumFlag, checksum ? 1 : 0);
  ZSTD_CCtx_setParameter(c.get(), ZSTD_c_contentSizeFlag, 1);
  std::vector<std::uint8_t> out(ZSTD_compressBound(src.size()));
  const std::size_t n = ZSTD_compress2(c.get(), out.data(), out.size(), src.data(), src.size());
  EXPECT_FALSE(ZSTD_isError(n));
  out.resize(ZSTD_isError(n) ? 0 : n);
  return out;
}

TEST_F(FrameCacheTest, AFrameWithoutAContentChecksumIsAMiss) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(12);
  const auto px = frame_bytes(32, 16, 12);
  ASSERT_TRUE(cache.store(key, 32, 16, px));
  const fs::path p = cache.path_of(key);
  const auto good = read(p);
  // The control: the same pixels re-framed with a checksum load.
  overwrite(p, with_body(good, zstd_frame(px, true)));
  ASSERT_TRUE(cache.load(key, 32, 16));
  // The same pixels in a frame without one: zstd would decode it unverified.
  overwrite(p, with_body(good, zstd_frame(px, false)));
  EXPECT_FALSE(cache.load(key, 32, 16));
  // A good frame followed by a second (empty) one: ZSTD_decompress would decode both.
  auto two = zstd_frame(px, true);
  const auto empty = zstd_frame({}, true);
  two.insert(two.end(), empty.begin(), empty.end());
  overwrite(p, with_body(good, two));
  EXPECT_FALSE(cache.load(key, 32, 16));
}

TEST_F(FrameCacheTest, AFifoAtAnEntryPathIsAMissAndDoesNotBlock) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(13);
  const fs::path p = cache.path_of(key);
  fs::create_directories(p.parent_path());
  ASSERT_EQ(::mkfifo(p.c_str(), 0600), 0) << std::strerror(errno);
  auto load = std::async(std::launch::async, [&] { return bool(cache.load(key, 8, 8)); });
  const bool prompt = load.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
  if (!prompt) {  // a load blocked in open: a writer that comes and goes releases it
    const int w = ::open(p.c_str(), O_WRONLY | O_NONBLOCK);
    if (w >= 0) ::close(w);
  }
  EXPECT_TRUE(prompt) << "a load of a FIFO blocked";
  EXPECT_FALSE(load.get());
}

TEST_F(FrameCacheTest, AStagedEntryIsNeverReadUntilPublished) {
  const dl::FrameCache cache(root / "frames", epoch);
  const Hash key = hash_of(11);
  const auto px = frame_bytes(8, 8, 11);
  std::string error;
  const auto tmp = cache.stage(key, 8, 8, px, &error);
  ASSERT_TRUE(tmp) << error;
  EXPECT_TRUE(fs::exists(*tmp));
  EXPECT_FALSE(cache.load(key, 8, 8));
  ASSERT_TRUE(cache.publish(key, *tmp, &error)) << error;
  EXPECT_FALSE(fs::exists(*tmp));
  EXPECT_EQ(cache.load(key, 8, 8)->rgba8, px);
  // A staged temporary swept from under its writer: a failed publish, said, and nothing changes.
  const auto gone = cache.stage(key, 8, 8, frame_bytes(8, 8, 12), &error);
  ASSERT_TRUE(gone);
  fs::remove(*gone);
  error.clear();
  EXPECT_FALSE(cache.publish(key, *gone, &error));
  EXPECT_FALSE(error.empty());
  EXPECT_EQ(cache.load(key, 8, 8)->rgba8, px);
}

// The ordered writer (EntryWriter): published in push order while `good` holds, and nothing from
// the first entry that is not good on, whatever order the writers finish in.
class EntryWriterTest : public FrameCacheTest {
 protected:
  std::size_t files() const {
    std::size_t n = 0;
    if (fs::exists(root))
      for (const auto& f : fs::recursive_directory_iterator(root))
        if (f.is_regular_file()) ++n;
    return n;
  }
};

TEST_F(EntryWriterTest, PublishesInOrderUpToTheFirstFrameNotGood) {
  const dl::FrameCache cache(root / "frames", epoch);
  for (std::int64_t n : {0, 3, 6, 20}) {
    SCOPED_TRACE("first frame not good: " + std::to_string(n));
    fs::remove_all(root);
    std::vector<std::int64_t> asked;
    {
      dl::EntryWriter w(cache, 32, 16, [&](std::int64_t f) {
        asked.push_back(f);
        return f < n;
      }, 4);
      for (std::int64_t f = 0; f < 12; ++f) {
        w.push(f, hash_of(std::uint8_t(f)), frame_bytes(32, 16, std::uint32_t(f)));
        w.publish_ready();
      }
      w.finish(true);
      EXPECT_EQ(w.counts().published, std::uint64_t(std::min<std::int64_t>(n, 12)));
      EXPECT_EQ(w.counts().errors, 0u);
    }
    for (std::int64_t f = 0; f < 12; ++f) {
      const auto e = cache.load(hash_of(std::uint8_t(f)), 32, 16);
      EXPECT_EQ(bool(e), f < n) << "frame " << f;
      if (e) EXPECT_EQ(e->rgba8, frame_bytes(32, 16, std::uint32_t(f)));
    }
    EXPECT_EQ(files(), std::size_t(std::min<std::int64_t>(n, 12))) << "a staged temporary was left";
    EXPECT_TRUE(std::is_sorted(asked.begin(), asked.end())) << "asked out of order";
  }
}

TEST_F(EntryWriterTest, AFrameMarkedNotGoodEndsPublicationThere) {
  const dl::FrameCache cache(root / "frames", epoch);
  {
    dl::EntryWriter w(cache, 8, 8, [](std::int64_t) { return true; }, 2);
    for (std::int64_t f = 0; f < 5; ++f) w.push(f, hash_of(std::uint8_t(f)), frame_bytes(8, 8, std::uint32_t(f)));
    w.end_before(5);
    EXPECT_FALSE(w.accepting());
    w.push(6, hash_of(6), frame_bytes(8, 8, 6));  // ignored
    w.finish(true);
    EXPECT_EQ(w.counts().published, 5u);
  }
  for (std::int64_t f = 0; f < 7; ++f) EXPECT_EQ(bool(cache.load(hash_of(std::uint8_t(f)), 8, 8)), f < 5) << f;
  EXPECT_EQ(files(), 5u);
}

TEST_F(EntryWriterTest, AnUnfinishedOrThrownCallLeavesItsStagedTailUnpublished) {
  const dl::FrameCache cache(root / "frames", epoch);
  {
    dl::EntryWriter w(cache, 8, 8, [](std::int64_t) { return true; }, 2);
    for (std::int64_t f = 0; f < 6; ++f) w.push(f, hash_of(std::uint8_t(f)), frame_bytes(8, 8, std::uint32_t(f)));
    w.finish(false);
    EXPECT_EQ(w.counts().published, 0u);
  }
  EXPECT_EQ(files(), 0u);
  {
    dl::EntryWriter w(cache, 8, 8, [](std::int64_t) { return true; }, 2);
    for (std::int64_t f = 0; f < 6; ++f) w.push(f, hash_of(std::uint8_t(f)), frame_bytes(8, 8, std::uint32_t(f)));
  }  // destroyed: finish(false)
  EXPECT_EQ(files(), 0u);
}

TEST_F(EntryWriterTest, AnEntryThatCannotBeWrittenIsCountedAndSkipped) {
  const dl::FrameCache cache(root / "frames", epoch);
  dl::EntryWriter w(cache, 8, 8, [](std::int64_t) { return true; }, 2);
  w.push(0, hash_of(0), frame_bytes(8, 8, 0));
  w.push(1, hash_of(1), std::vector<std::uint8_t>(5));  // not a frame of 8x8
  w.push(2, hash_of(2), frame_bytes(8, 8, 2));
  w.finish(true);
  EXPECT_EQ(w.counts().published, 2u);
  EXPECT_EQ(w.counts().errors, 1u);
  EXPECT_FALSE(w.counts().first_error.empty());
  EXPECT_TRUE(cache.load(hash_of(0), 8, 8));
  EXPECT_FALSE(cache.load(hash_of(1), 8, 8));
  EXPECT_TRUE(cache.load(hash_of(2), 8, 8));
}

TEST_F(EntryWriterTest, AFrameNotGoodEndsPublicationEvenWhenItsEntryFailedToStage) {
  const dl::FrameCache cache(root / "frames", epoch);
  {
    dl::EntryWriter w(cache, 8, 8, [](std::int64_t f) { return f != 1; }, 2);
    w.push(0, hash_of(0), frame_bytes(8, 8, 0));
    w.push(1, hash_of(1), std::vector<std::uint8_t>(5));  // fails to stage, and is not good
    w.push(2, hash_of(2), frame_bytes(8, 8, 2));           // good, but after a frame that was not
    w.finish(true);
    EXPECT_EQ(w.counts().published, 1u);
  }
  EXPECT_TRUE(cache.load(hash_of(0), 8, 8));
  EXPECT_FALSE(cache.load(hash_of(2), 8, 8));
  EXPECT_EQ(files(), 1u);
}

TEST_F(EntryWriterTest, StagedEntriesStayBoundedWithoutAnExplicitPublish) {
  // Pushed without publish_ready between: the writer publishes the oldest itself at its cap, so
  // the temporaries on disk never exceed the cap (2 threads: 8) however many frames are pushed.
  const dl::FrameCache cache(root / "frames", epoch);
  std::size_t most = 0;
  {
    dl::EntryWriter w(cache, 8, 8, [](std::int64_t) { return true; }, 2);
    for (std::int64_t f = 0; f < 64; ++f) {
      w.push(f, hash_of(std::uint8_t(f)), frame_bytes(8, 8, std::uint32_t(f)));
      std::size_t staged = 0;
      std::error_code ec;
      for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator();
           it.increment(ec))
        if (it->path().extension() == ".tmp") ++staged;
      most = std::max(most, staged);
    }
    w.finish(true);
    EXPECT_EQ(w.counts().published, 64u);
  }
  EXPECT_LE(most, 8u);
  EXPECT_EQ(files(), 64u);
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
