// Publish.OverlapOneDestination (C3's bake session, item 6): writers that finish to one
// destination at once, as two builds in one daemon do, each publish through a temporary of
// their own, so a reader of the destination only ever sees one writer's complete bytes, and
// no temporary is left behind, a failed publication's included.
#include <gtest/gtest.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "palladion/ir/container.h"

namespace fs = std::filesystem;
namespace ir = palladion::ir;

namespace {

fs::path fresh_dir(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / ("pld-publish-" + name + "-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

std::vector<std::uint8_t> bytes_of(int writer, std::size_t size) {
  std::vector<std::uint8_t> out(size);
  for (std::size_t i = 0; i < size; ++i) out[i] = static_cast<std::uint8_t>(writer * 37 + i * 7);
  return out;
}

std::vector<fs::path> leftovers(const fs::path& dir, const fs::path& keep) {
  std::vector<fs::path> out;
  for (const auto& e : fs::directory_iterator(dir)) {
    if (e.path() != keep) out.push_back(e.path());
  }
  return out;
}

TEST(Publish, OverlapOneDestination) {
  const fs::path dir = fresh_dir("overlap");
  const fs::path dest = dir / "scene.pldn";
  constexpr int kWriters = 4;
  constexpr std::size_t kSize = 4 << 20;  // large enough that writes overlap
  std::vector<std::vector<std::uint8_t>> expected;
  for (int w = 0; w < kWriters; ++w) expected.push_back(bytes_of(w, kSize));

  std::atomic<bool> stop{false};
  std::atomic<int> torn{0}, seen{0};
  std::thread reader([&] {
    while (!stop.load()) {
      std::ifstream in(dest, std::ios::binary);
      if (!in) continue;
      const std::vector<std::uint8_t> got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      bool whole = false;
      for (const auto& e : expected) whole = whole || got == e;
      ++seen;
      if (!whole) ++torn;
    }
  });
  std::vector<std::thread> writers;
  std::atomic<int> failed{0};
  for (int w = 0; w < kWriters; ++w) {
    writers.emplace_back([&, w] {
      for (int round = 0; round < 12; ++round) {
        std::string error;
        if (!ir::write_file_atomic(dest, expected[w], error)) ++failed;
      }
    });
  }
  for (auto& t : writers) t.join();
  stop = true;
  reader.join();

  EXPECT_EQ(failed.load(), 0);
  EXPECT_GT(seen.load(), 0);
  EXPECT_EQ(torn.load(), 0) << "a reader saw a destination that is no writer's whole file";
  std::string error;
  const auto last = ir::read_file(dest, error);
  ASSERT_TRUE(last) << error;
  bool whole = false;
  for (const auto& e : expected) whole = whole || *last == e;
  EXPECT_TRUE(whole);
  EXPECT_TRUE(leftovers(dir, dest).empty()) << "a temporary was left behind";
  fs::remove_all(dir);
}

TEST(Publish, AFailedPublicationLeavesNoTemporary) {
  const fs::path dir = fresh_dir("failed");
  const fs::path dest = dir / "taken";
  fs::create_directories(dest / "inside");  // a non-empty directory: the rename fails
  std::string error;
  EXPECT_FALSE(ir::write_file_atomic(dest, bytes_of(1, 1024), error));
  EXPECT_NE(error.find("cannot rename"), std::string::npos) << error;
  EXPECT_TRUE(leftovers(dir, dest).empty()) << "a failed publication left its temporary";
  fs::remove_all(dir);
}

// The temporary's name does not grow with the destination's: a destination whose name is
// at the common 255-byte limit still publishes.
TEST(Publish, ADestinationAtTheNameLimitPublishes) {
  const fs::path dir = fresh_dir("long");
  const fs::path dest = dir / (std::string(250, 'n') + ".pldn");
  std::string error;
  const auto bytes = bytes_of(3, 4096);
  ASSERT_TRUE(ir::write_file_atomic(dest, bytes, error)) << error;
  const auto got = ir::read_file(dest, error);
  ASSERT_TRUE(got) << error;
  EXPECT_EQ(*got, bytes);
  EXPECT_TRUE(leftovers(dir, dest).empty()) << "a temporary was left behind";
  fs::remove_all(dir);
}

}  // namespace
