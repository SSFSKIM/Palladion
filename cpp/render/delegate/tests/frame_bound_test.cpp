// The frame cache's bound (frame_bound.h): what goes, what stays, and that a load says when an entry was served.
#include "palladion/render/delegate/frame_bound.h"

#include <gtest/gtest.h>
#include <stdlib.h>

#include <chrono>
#include <fstream>
#include <thread>

#include "palladion/render/delegate/frame_cache.h"

namespace dl = palladion::render::delegate;
namespace fs = std::filesystem;
using palladion::ir::Hash;
using std::chrono::hours;

namespace {

struct FrameBound : ::testing::Test {
  fs::path frames;
  void SetUp() override {
    std::string name = ::testing::TempDir() + "pld_bound_XXXXXX";
    ASSERT_NE(::mkdtemp(name.data()), nullptr);
    frames = name;
  }
  void TearDown() override { fs::remove_all(frames); }
  fs::path put(const std::string& name, int hours_ago, std::size_t bytes = 1000) {
    const fs::path p = frames / name;
    fs::create_directories(p.parent_path());
    std::ofstream(p) << std::string(bytes, 'x');
    fs::last_write_time(p, fs::file_time_type::clock::now() - hours(hours_ago));
    return p;
  }
};

}  // namespace

TEST_F(FrameBound, TheFramesServedLongestAgoGoFirst) {
  const fs::path old = put("aaaa/00/1.frame", 30), older = put("bbbb/01/2.frame", 40), fresh = put("aaaa/02/3.frame", 1),
                 middle = put("bbbb/01/4.frame", 20), other = put("aaaa/02/notes.txt", 90), dead = put("aaaa/02/.5.frame.1.tmp", 3),
                 live = put("aaaa/02/.6.frame.1.tmp", 0);
  dl::FrameCacheUse u = dl::bound_frame_cache(frames, 5000);
  EXPECT_EQ(u.entries, 4u);
  EXPECT_EQ(u.bytes, 5000u);  // the live temporary counted, the killed writer's gone
  EXPECT_EQ(u.temporaries, 1u);
  EXPECT_EQ(u.removed, 0u);
  EXPECT_FALSE(fs::exists(dead));
  u = dl::bound_frame_cache(frames, 4000);  // to 3600: two go
  EXPECT_EQ(u.removed, 2u);
  EXPECT_EQ(u.bytes, 3000u);
  EXPECT_FALSE(fs::exists(older));
  EXPECT_FALSE(fs::exists(old));
  EXPECT_TRUE(fs::exists(middle) && fs::exists(fresh) && fs::exists(live) && fs::exists(other));
  EXPECT_EQ(dl::bound_frame_cache(frames / "nothing here", 0).bytes, 0u);
}

TEST_F(FrameBound, NothingOutsideTheCacheGoes) {
  const fs::path elsewhere = put("elsewhere/1.frame", 90), cache = frames / "frames", note = put("frames/note", 90),
                 file = put("frames/aaaa/file", 90);
  fs::create_directory_symlink(frames / "elsewhere", cache / "aaaa/00");
  fs::create_directory_symlink(frames, cache / "bbbb");
  EXPECT_EQ(dl::bound_frame_cache(cache, 0).entries, 0u);
  EXPECT_TRUE(fs::exists(elsewhere) && fs::exists(note) && fs::exists(file));
}

TEST_F(FrameBound, EveryPublishedEntryCounts) {
  ::setenv("PALLADION_FRAME_CACHE_GB", "0", 1);
  const dl::FrameCache cache(frames, Hash{});
  dl::EntryWriter w(cache, 16, 9, [](std::int64_t) { return true; }, 1);
  std::vector<std::uint8_t> rgba(16 * 9 * 4, 7);
  const Hash key = palladion::ir::blake3(rgba);
  w.push(0, key, rgba);
  bool stays = true;  // though the writer goes on
  for (int i = 0; i < 500 && (stays || w.counts().published == 0); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    w.publish_ready();
    stays = fs::exists(cache.path_of(key));
  }
  EXPECT_EQ(w.counts().published, 1u);
  EXPECT_FALSE(stays);
  w.finish(true);
  ::unsetenv("PALLADION_FRAME_CACHE_GB");
}

TEST_F(FrameBound, ALoadSaysTheEntryWasServed) {
  const dl::FrameCache cache(frames, Hash{});
  const std::vector<std::uint8_t> rgba(16 * 9 * 4, 7);
  const Hash key = palladion::ir::blake3(rgba);
  ASSERT_TRUE(cache.store(key, 16, 9, rgba));
  const fs::path file = cache.path_of(key);
  const auto then = fs::file_time_type::clock::now() - hours(5);
  fs::last_write_time(file, then);
  ASSERT_TRUE(cache.load(key, 16, 9));
  const auto served = fs::last_write_time(file);
  EXPECT_TRUE(fs::file_time_type::clock::now() - served < hours(1));  // libc++ prints no file time
  ASSERT_TRUE(cache.load(key, 16, 9));
  EXPECT_TRUE(fs::last_write_time(file) == served) << "at most once an hour";
  EXPECT_EQ(dl::bound_frame_cache(frames, 0).removed, 1u);
  EXPECT_FALSE(cache.load(key, 16, 9)) << "a miss";
  ASSERT_TRUE(cache.store(key, 16, 9, rgba)) << "and written again";
}

TEST_F(FrameBound, ADaemonKeepsItAsItGrows) {
  ::setenv("PALLADION_FRAME_CACHE_GB", "0.000003", 1);  // 3000 bytes
  for (int i = 0; i < 8; ++i) put("aaaa/00/" + std::to_string(i) + ".frame", 20 - i);
  dl::frame_cache_grew(frames, 8000);
  std::uint64_t left = 8;
  for (int i = 0; i < 500 && left > 2; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    left = std::uint64_t(std::distance(fs::directory_iterator(frames / "aaaa/00"), {}));
  }
  EXPECT_EQ(left, 2u);
  EXPECT_TRUE(fs::exists(frames / "aaaa/00/7.frame"));
  ::unsetenv("PALLADION_FRAME_CACHE_GB");
  EXPECT_EQ(dl::frame_cache_bound(), 10'000'000'000u);
}
