// What a user's daemons keep for each other (src/kept_pipelines.cpp): where, and what goes when it is too much.
#include <gtest/gtest.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "render_job.h"

namespace palladion::daemon::jobs::detail {
namespace {

using namespace std::chrono_literals;

struct Folder {
  fs::path at = fs::path(::testing::TempDir()) / ("kept-pipelines-" + std::to_string(::getpid()));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};

TEST(KeptPipelines, WhatWasLongestNotUsedGoesFirst) {
  const Folder dir;
  const auto now = fs::file_time_type::clock::now();
  // Of two drivers, a file a day old and so on back; each 100 bytes.
  std::vector<fs::path> files;
  for (int i = 0; i < 10; ++i) {
    files.push_back(dir.at / (i % 2 ? "vulkan-1" : "vulkan-2") / (std::to_string(i) + ".bin"));
    fs::create_directories(files.back().parent_path());
    std::ofstream(files.back()) << std::string(100, 'x');
    fs::last_write_time(files.back(), now - 24h * i);
  }
  const auto there = [&] {
    std::set<int> out;
    for (int i = 0; i < 10; ++i)
      if (fs::exists(files[std::size_t(i)])) out.insert(i);
    return out;
  };
  EXPECT_EQ(let_go_of_old(dir.at, 1000, 24h * 30), 0u);
  EXPECT_EQ(there().size(), 10u) << "no more than it may be";
  EXPECT_EQ(let_go_of_old(dir.at, 800, 24h * 30), 4u);
  EXPECT_EQ(there(), (std::set<int>{0, 1, 2, 3, 4, 5}));
  EXPECT_EQ(let_go_of_old(dir.at, 1000, 60h), 3u) << "room for all, but nobody used them";
  EXPECT_EQ(there(), (std::set<int>{0, 1, 2}));
  EXPECT_EQ(let_go_of_old(dir.at / "nowhere", 0, 0h), 0u);
  // What the pipelines of a folder are read with stays, however old, while one of them does.
  const fs::path seed = dir.at / "vulkan-1" / "dictionary.seed";
  std::ofstream(seed) << std::string(100, 'x');
  fs::last_write_time(seed, now - 24h * 90);
  EXPECT_EQ(let_go_of_old(dir.at, 1000, 36h), 1u);
  EXPECT_EQ(there(), (std::set<int>{0, 1}));
  EXPECT_TRUE(fs::exists(seed));
  EXPECT_EQ(let_go_of_old(dir.at, 1000, 12h), 2u);
  EXPECT_FALSE(fs::exists(seed));
}

TEST(KeptPipelines, AMonthAwayTakesNothingWhereThereIsRoom) {
  const Folder dir;
  const fs::path of = dir.at / "shared-4318-10168-00";
  fs::create_directories(of);
  const auto now = fs::file_time_type::clock::now();
  const auto keep = [&](const char* name, std::chrono::hours ago) {
    std::ofstream(of / name) << std::string(100, 'x');
    fs::last_write_time(of / name, now - ago);
  };
  keep("dictionary.seed", 24h * 60), keep("mine.bin", 24h * 30), keep("mine too.bin", 24h * 30), keep("another's.bin", 24h);
  EXPECT_EQ(let_go_of_old(dir.at, 300, 24h * 14), 0u);
  // Where there is none, what this daemon has just used stays, though it was the oldest when it began.
  fs::last_write_time(of / "mine.bin", now);
  EXPECT_EQ(let_go_of_old(dir.at, 299, 24h * 14), 1u);
  EXPECT_FALSE(fs::exists(of / "mine too.bin"));
  EXPECT_TRUE(fs::exists(of / "mine.bin") && fs::exists(of / "another's.bin") && fs::exists(of / "dictionary.seed"));
}

#ifndef __APPLE__
TEST(KeptPipelines, AreTheUsersAndOfNoProject) {
  const Folder dir;
  std::map<std::string, std::string> before;
  for (const char* n : {"HOME", "XDG_CACHE_HOME"}) {
    if (const char* v = std::getenv(n)) before[n] = v;
    ::unsetenv(n);
  }
  EXPECT_EQ(kept_pipelines(), "") << "no place to be had";
  ::setenv("HOME", dir.at.c_str(), 1);
  EXPECT_EQ(kept_pipelines(), (dir.at / ".cache/palladion/pipelines").string());
  EXPECT_TRUE(fs::is_directory(kept_pipelines()));
  ::setenv("XDG_CACHE_HOME", (dir.at / "x").c_str(), 1);
  EXPECT_EQ(kept_pipelines(), (dir.at / "x/palladion/pipelines").string());
  for (const char* n : {"HOME", "XDG_CACHE_HOME"}) {
    ::unsetenv(n);
    if (before.count(n)) ::setenv(n, before[n].c_str(), 1);
  }
}
#endif

}  // namespace
}  // namespace palladion::daemon::jobs::detail
