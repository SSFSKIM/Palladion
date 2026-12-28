// The packages a daemon had open last (src/opened_packages.h): one asked for again is known by its file's bytes alone, and
// whatever is kept, a request gets what a new process would give it.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "opened_packages.h"
#include "scene_build.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace et = palladion::eval::test;
namespace S = palladion::schema;
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

/// A square that slides to `x`, with a second one that starts from its place.
Bytes sliding(double x) {
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square()), b = p.path(0, et::unit_square());
  for (const std::uint32_t n : {a, b}) p.base(n, S::PropertyId::FillOpacity, et::constant({1.0}));
  const std::uint32_t one = p.frames(6, "one"), two = p.frames(6, "two");
  p.t().root = p.seq({one, two});
  p.tween(a, S::PropertyId::Translation, one, et::constant({-3, 0, 0}), et::constant({x, 0, 0}));
  p.tween(b, S::PropertyId::Translation, two, et::constant({x, 1, 0}), et::constant({0, 0, 0}));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error(et::messages(d));
  return std::move(built->file);
}

struct OpenedPackagesTest : ::testing::Test {
  fs::path dir = fs::temp_directory_path() / ("pld-opened-" + std::to_string(::getpid()));
  void SetUp() override { fs::create_directories(dir); }
  void TearDown() override { fs::remove_all(dir); }
  fs::path file(const std::string& name, const Bytes& bytes) {
    std::string error;
    EXPECT_TRUE(ir::write_file_atomic(dir / name, bytes, error)) << error;
    return dir / name;
  }
};

/// Every frame's snapshot, in the order of `frames`, against a new evaluator's of the same bytes.
void expect_as_new(const OpenedPackages::Package& p, const Bytes& bytes, const std::vector<std::int64_t>& frames) {
  ir::Diagnostics d;
  ASSERT_TRUE(p);
  const eval::SceneEvaluator* kept = p->evaluator(d);
  ASSERT_TRUE(kept) << et::messages(d);
  const auto anew = eval::OpenedPackage::open(bytes, d);
  ASSERT_TRUE(anew && anew->evaluator(d));
  EXPECT_EQ(p->container().package_hash, anew->container().package_hash);
  for (const std::int64_t f : frames) EXPECT_EQ(kept->snapshot(f, {2}, d), anew->evaluator(d)->snapshot(f, {2}, d)) << f;
}

TEST_F(OpenedPackagesTest, AFileOfAKeptPackagesBytesIsThatPackage) {
  OpenedPackages opened;
  const Bytes a = sliding(2), b = sliding(3);
  ir::Diagnostics d;
  const auto built = opened.built(a);
  EXPECT_EQ(opened.open(file("a", a), d), built);
  EXPECT_EQ(opened.open(file("copy", a), d), built) << "whatever its name";
  EXPECT_EQ(opened.built(a), built) << "built again, unchanged";
  EXPECT_EQ(opened.counts().verified, 0u);
  EXPECT_EQ(opened.counts().known, 2u);
  // Another package's file is verified, once.
  const auto other = opened.open(file("b", b), d);
  EXPECT_NE(other, built);
  EXPECT_EQ(opened.counts().verified, 1u);
  for (int i = 0; i < 3; ++i) {  // the two by turns, and out of order
    EXPECT_EQ(opened.open(dir / "a", d), built);
    EXPECT_EQ(opened.open(dir / "b", d), other);
    expect_as_new(built, a, {11, 0, 7, 3});
    expect_as_new(other, b, {2, 9, 9, 1});
  }
  EXPECT_EQ(opened.counts().verified, 1u);
  // The file now holds another package: that one.
  file("a", b);
  EXPECT_EQ(opened.open(dir / "a", d), other);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
}

TEST_F(OpenedPackagesTest, AFileWrittenHereIsNotReadAgainUntilSomebodyTouchesIt) {
  const auto put = [&](OpenedPackages& o, const char* name, const Bytes& bytes, const OpenedPackages::Package& p) {
    const auto staged = file("staged", bytes);
    const auto was = OpenedPackages::file_at(staged);
    std::filesystem::rename(staged, dir / name);
    o.written(dir / name, was, p);
  };
  OpenedPackages opened;
  const Bytes a = sliding(2), b = sliding(3);
  ir::Diagnostics d;
  const auto first = opened.built(a), second = opened.built(b);
  put(opened, "scene", a, first);
  put(opened, "other", b, second);
  for (int i = 0; i < 2; ++i) {
    EXPECT_EQ(opened.open(dir / "scene", d), first);
    EXPECT_EQ(opened.open(dir / "other", d), second);
  }
  EXPECT_EQ(opened.counts().known, 4u);
  EXPECT_EQ(opened.counts().compared, 0u);
  // Another file in its place, and other bytes in the same file.
  std::filesystem::rename(dir / "other", dir / "scene");
  EXPECT_EQ(opened.open(dir / "scene", d), second);
  EXPECT_EQ(opened.counts().compared, 1u);
  // Another process put its own there between this one's file and the look at it.
  const auto mine = OpenedPackages::file_at(file("scene", a));
  file("others", b), std::filesystem::rename(dir / "others", dir / "scene");
  opened.written(dir / "scene", mine, first);
  EXPECT_EQ(opened.open(dir / "scene", d), second);
  EXPECT_EQ(opened.counts().compared, 2u);
  put(opened, "scene", a, first);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));  // a file's times go by the kernel's ticks
  Bytes damaged = a;
  damaged[a.size() / 2] ^= 0x40;
  std::fstream(dir / "scene", std::ios::in | std::ios::out | std::ios::binary).write(reinterpret_cast<const char*>(damaged.data()), std::streamsize(damaged.size()));
  EXPECT_NE(opened.open(dir / "scene", d), first);
  std::filesystem::remove(dir / "scene");
  EXPECT_FALSE(opened.open(dir / "scene", d));
  // Written by this process, and the package gone from here since: read and verified as any other's.
  OpenedPackages few(1);
  put(few, "scene", a, few.built(a));
  few.built(b), few.settle();
  ir::Diagnostics said;
  const auto again = few.open(dir / "scene", said);
  expect_as_new(again, a, {5, 4});
  EXPECT_TRUE(said.items().empty());
}

TEST_F(OpenedPackagesTest, ADamagedFileIsRefusedAsByANewDaemon) {
  const Bytes good = sliding(2);
  OpenedPackages opened;
  opened.built(good);
  std::vector<Bytes> damaged;
  for (const std::size_t at : {std::size_t(1), std::size_t(60), std::size_t(ir::kHeaderSize + 40), good.size() / 2, good.size() - 9}) {
    damaged.push_back(good);
    damaged.back()[at] ^= 0x40;
  }
  damaged.push_back({good.begin(), good.end() - 64});  // cut short
  damaged.push_back(good);
  damaged.back().resize(good.size() + 64);  // padded
  damaged.push_back({});
  for (std::size_t i = 0; i < damaged.size(); ++i) {
    ir::Diagnostics d, anew;
    const auto got = opened.open(file("scene", damaged[i]), d);
    const auto want = eval::OpenedPackage::open(damaged[i], anew);
    EXPECT_EQ(bool(got), bool(want)) << i;  // a flipped bit of padding is no package's
    EXPECT_EQ(et::messages(d), et::messages(anew)) << i;
    if (!want) {
      EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << i;
    }
  }
  // And the good one is still known after them.
  ir::Diagnostics d;
  const auto again = opened.open(file("scene", good), d);
  EXPECT_TRUE(d.items().empty());
  expect_as_new(again, good, {5, 4});
  EXPECT_FALSE(opened.open(dir / "missing", d));
  EXPECT_NE(et::messages(d).find((dir / "missing").string()), std::string::npos);
}

TEST_F(OpenedPackagesTest, KeepsTheLastFewWithinItsBytes) {
  std::vector<Bytes> bytes;
  for (int i = 0; i < 4; ++i) bytes.push_back(sliding(i));
  ir::Diagnostics d;
  {
    OpenedPackages opened(2);
    std::weak_ptr<const eval::OpenedPackage> first = opened.built(bytes[0]);
    for (int i = 1; i < 4; ++i) opened.built(bytes[std::size_t(i)]);
    opened.settle();
    EXPECT_EQ(opened.counts().entries, 2u);
    EXPECT_TRUE(first.expired());
    opened.open(file("2", bytes[2]), d);
    opened.open(file("0", bytes[0]), d);  // the third goes, used before the second
    EXPECT_EQ(opened.counts().known, 1u);
    EXPECT_EQ(opened.counts().verified, 1u);
    opened.open(dir / "2", d);
    EXPECT_EQ(opened.counts().known, 2u);
  }
  // Its evaluator counts with a package. One alone past the bound is not kept, and opens every time.
  OpenedPackages small(2, bytes[0].size() / 2);
  const auto a = small.open(file("0", bytes[0]), d);
  ASSERT_TRUE(a && a->evaluator(d));
  EXPECT_GT(a->held_bytes(), bytes[0].size());
  EXPECT_EQ(small.counts().entries, 0u);
  EXPECT_TRUE(small.open(dir / "0", d));
  EXPECT_EQ(small.counts().verified, 2u);
}

// Authors who edit at the same time, each with the two builds of a preview: every frame finds its package.
TEST_F(OpenedPackagesTest, SeveralAuthorsDoNotPushOutEachOthersPackages) {
  constexpr int kAuthors = 4;
  OpenedPackages opened;
  std::barrier together(kAuthors);
  std::vector<std::thread> authors;
  for (int a = 0; a < kAuthors; ++a)
    authors.emplace_back([&, a] {
      for (int edit = 0; edit < 5; ++edit) {
        ir::Diagnostics d;
        const Bytes picture = sliding(100 * a + 2 * edit), whole = sliding(100 * a + 2 * edit + 1);
        opened.built(picture);
        const auto of = file("picture" + std::to_string(a), picture);
        opened.built(whole);
        together.arrive_and_wait();  // everyone's builds are over before anyone's frame
        const auto p = opened.open(of, d);
        EXPECT_TRUE(p && p->evaluator(d) && std::ranges::equal(p->container().file, picture));
        const auto w = opened.open(file("whole" + std::to_string(a), whole), d);
        EXPECT_TRUE(w && w->evaluator(d));
        together.arrive_and_wait();
      }
    });
  for (std::thread& t : authors) t.join();
  opened.settle();
  EXPECT_EQ(opened.counts().verified, 0u) << "a package was gone before its frame";
  EXPECT_EQ(opened.counts().known, std::uint64_t(kAuthors) * 5 * 2);
}

TEST_F(OpenedPackagesTest, WhatIsBuiltIsOpenedAhead) {
  OpenedPackages opened;
  std::atomic<int> ahead = 0;
  opened.ahead([&](const OpenedPackages::Package& p) {
    ir::Diagnostics d;
    ahead += p->evaluator(d) ? 1 : 100;
    throw std::runtime_error("the request meets this again");
  });
  opened.built(sliding(1));
  opened.settle();
  EXPECT_EQ(ahead, 1);
  opened.built(sliding(2));
  opened.settle();
  EXPECT_EQ(ahead, 2) << "a failure of the one before does not end it";
}

}  // namespace
}  // namespace palladion::daemon::jobs::detail
