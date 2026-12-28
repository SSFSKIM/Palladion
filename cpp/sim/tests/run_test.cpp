// A run, its list and what an edit costs, by a solver that has nothing to do with cloth.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <thread>
#include <utility>

#include "palladion/sim/run.h"
#include "toy.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;
using toy::Springs;
using toy::SpringsPlan;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-sim-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
Progress go(const fs::path& at, const Plan& plan, const Stop& stop = {}) {
  const Names names(plan);
  List list(at, plan.start());
  Runner r(plan, names, {at}, "here");
  Springs::steps = 0;
  return r.run(list, nullptr, stop);
}
std::vector<Digest> drawn(const fs::path& at, const Plan& plan) {
  const Names names(plan);
  const List list(at, plan.start());
  std::vector<Digest> out;
  for (std::uint32_t n = plan.settle; n <= plan.moments(); ++n)
    if (const Entry* e = list.find(names.names[n])) out.push_back(e->samples.at(0).digest);
  return out;
}
std::vector<double> pulls(std::uint32_t n, std::uint32_t from = 0, double then = 0) {
  std::vector<double> p(n, 20);
  for (std::uint32_t i = from; from && i < n; ++i) p[i] = then;
  return p;
}

TEST(Run, StoppedAnywhereAndGoneOnElsewhereItGivesTheSameSamples) {
  const Folder whole, parts;
  const SpringsPlan plan(5, pulls(60));
  const Progress all = go(whole.at, plan);
  EXPECT_TRUE(all.whole);
  EXPECT_EQ(all.reached, 61u);
  EXPECT_EQ(all.differed, 0u);
  std::uint32_t turns = 0, repeated = 0;
  for (Progress p; !p.whole && turns < 100; ++turns) {
    int asked = 0;  // in the middle of a step
    p = go(parts.at, plan, [&] { return ++asked > 30; });
    EXPECT_EQ(p.differed, 0u), repeated += p.repeated;
  }
  EXPECT_GT(turns, 5u);
  EXPECT_EQ(repeated, 0u);  // whoever leaves off keeps the state
  EXPECT_EQ(drawn(whole.at, plan), drawn(parts.at, plan));
  EXPECT_EQ(drawn(whole.at, plan).size(), 56u);
}

TEST(Run, ASolverThatStaysGoesOnWhereItStoodAndWhoComesAfterItGetsTheSame) {
  const Folder whole, parts;
  const SpringsPlan plan(5, pulls(60));
  go(whole.at, plan);
  const Names names(plan);
  List list(parts.at, plan.start());
  Runner r(plan, names, {parts.at}, "here");
  r.stays();
  for (int i = 0; i < 4; ++i) {
    int asked = 0;
    const Progress p = r.run(list, nullptr, [&] { return ++asked > 30; });
    EXPECT_GT(p.worked_out, 0u); EXPECT_EQ(p.repeated, 0u); EXPECT_EQ(p.differed, 0u); EXPECT_FALSE(p.whole);
  }
  const Progress after = go(parts.at, plan);  // from a state that is some way back, maybe
  EXPECT_TRUE(after.whole); EXPECT_EQ(after.differed, 0u);
  EXPECT_EQ(drawn(whole.at, plan), drawn(parts.at, plan));
}

TEST(Run, AnEditCostsWhatFollowsItAndOneTakenBackCostsNothing) {
  const Folder f;
  const SpringsPlan plan(0, pulls(60)), edited(0, pulls(60, 40, 30));
  go(f.at, plan);
  const auto before = drawn(f.at, plan);
  const Progress p = go(f.at, edited);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(p.worked_out, 20u);
  EXPECT_LT(p.repeated, 12u);  // from the last kept state before it
  EXPECT_EQ(p.differed, 0u);
  const auto after = drawn(f.at, edited);
  EXPECT_TRUE(std::equal(before.begin(), before.begin() + 41, after.begin()));
  EXPECT_NE(before[45], after[45]);
  EXPECT_TRUE(go(f.at, plan).whole);
  EXPECT_EQ(Springs::steps, 0);
}

TEST(Run, WhatLiesStillForASecondIsNotWorkedOutUntilSomethingChanges) {
  const Folder f, g;
  const SpringsPlan plan(0, pulls(400, 300, 25));
  const Progress p = go(f.at, plan);
  EXPECT_TRUE(p.whole);
  EXPECT_GT(p.slept, 100u);
  EXPECT_EQ(Springs::steps + int(p.slept), 400);
  const auto all = drawn(f.at, plan);
  EXPECT_EQ(all[250], all[299]);
  EXPECT_NE(all[302], all[299]);
  // Left off in its sleep, it sleeps on.
  int turns = 0;
  for (Progress q; !q.whole && turns < 100; ++turns) {
    int asked = 0;
    q = go(g.at, plan, [&] { return ++asked > 77; });
    EXPECT_EQ(q.differed, 0u);
  }
  EXPECT_GT(turns, 5);
  EXPECT_EQ(all, drawn(g.at, plan));
}

TEST(Run, ARecordThatWasCutShortIsNoneAndTheRunGoesOnBeforeIt) {
  const Folder f;
  const SpringsPlan plan(0, pulls(60));
  go(f.at, plan);
  const auto all = drawn(f.at, plan);
  const fs::path file = List(f.at, plan.start()).file();
  fs::resize_file(file, fs::file_size(file) * 2 / 3 + 5);
  EXPECT_LT(drawn(f.at, plan).size(), 50u);
  const Progress p = go(f.at, plan);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(p.differed, 0u);
  EXPECT_EQ(drawn(f.at, plan), all);
}

TEST(Run, WithoutItsKeptStatesItBeginsAgainAndFindsWhatItHad) {
  const Folder f;
  const SpringsPlan plan(0, pulls(60)), longer(0, pulls(61, 60, 3));
  go(f.at, plan);
  const Names names(plan);
  List list(f.at, plan.start());
  for (const ir::Hash& n : names.names)
    if (const Entry& e = *list.find(n); e.kept_size) fs::remove(Store{f.at}.path(e.kept));
  const Progress p = go(f.at, longer);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(p.repeated, 60u);
  EXPECT_EQ(p.differed, 0u);
  EXPECT_EQ(p.worked_out, 1u);
}

// What moves so little that sample 1 is sample 0 again: whoever goes on after moment 0 has to know that sample 0 was taken.
TEST(Run, StoppedAtItsVeryStartItGoesOnAsIfItHadNotBeen) {
  for (const bool kept : {true, false}) {
    const Folder whole, parts;
    SpringsPlan plan(0, pulls(12));
    plan.pace = 2e-4;
    go(whole.at, plan);
    const auto all = drawn(whole.at, plan);
    ASSERT_EQ(all[1], all[0]); ASSERT_NE(all.back(), all[0]);
    EXPECT_EQ(go(parts.at, plan, [] { return true; }).reached, 1u);
    if (!kept) fs::remove(Store{parts.at}.path(List(parts.at, plan.start()).find(Names(plan).names[0])->kept));
    const Progress p = go(parts.at, plan);
    EXPECT_EQ(p.differed, 0u); EXPECT_EQ(p.repeated, 0u);
    EXPECT_EQ(drawn(parts.at, plan), all) << kept;
  }
}

TEST(Run, WhatIsThereIsNeverReplaced) {
  const Folder f;
  const SpringsPlan plan(0, pulls(3));
  const Names names(plan);
  const Store store{f.at};
  const Digest one = store.put(Bytes(8, 1)), two = store.put(Bytes(8, 2));
  List list(f.at, plan.start()), other(f.at, plan.start());
  const auto entry = [&](const Digest& sample, const Digest* kept) {
    Entry e;
    e.name = names.names[0], e.samples = {{sample, 8, {}, {}, {}}}, e.machine = "here";
    if (kept) e.kept = *kept, e.kept_size = 8;
    return e;
  };
  list.add(entry(one, nullptr));
  other.add(entry(two, &two));  // by somebody who had not seen the first
  const List again(f.at, plan.start());
  for (const List* l : {&std::as_const(other), &again}) {
    EXPECT_EQ(l->find(names.names[0])->samples[0].digest, one); EXPECT_EQ(l->find(names.names[0])->kept_size, 0u);
  }
  other.add(entry(one, &one));  // the state that it lacked
  EXPECT_EQ(List(f.at, plan.start()).find(names.names[0])->kept, one);
}

TEST(Run, TwoAtOnceOnUnlikeCardsMakeOneRun) {
  const Folder f;
  SpringsPlan here(0, pulls(60)), there(0, pulls(60));
  there.off = 1e-4;
  {  // one waits for the other, and leaves when it is told to
    List held(f.at, here.start());
    ASSERT_TRUE(held.hold({}));
    int asked = 0;
    const Progress p = go(f.at, there, [&] { return ++asked > 3; });
    EXPECT_TRUE(p.waited); EXPECT_EQ(p.worked_out, 0u); EXPECT_EQ(p.reached, 0u);
  }
  std::uint32_t done[2] = {0, 0};
  const auto work = [&](int i, const SpringsPlan& plan) {
    const Names names(plan);
    List list(f.at, plan.start());
    Runner r(plan, names, {f.at}, i ? "there" : "here");
    for (Progress p; !p.whole;) {
      int asked = 0;
      p = r.run(list, nullptr, [&] { return ++asked > 20; });
      done[i] += p.worked_out;
      EXPECT_EQ(p.repeated, 0u);  // each goes on from the very state that the other left
      std::this_thread::yield();
    }
  };
  std::thread beside(work, 1, std::cref(there));
  work(0, here);
  beside.join();
  EXPECT_EQ(done[0] + done[1], 61u);  // each moment once
  EXPECT_EQ(drawn(f.at, here).size(), 61u);
}

TEST(Run, OneThatBreaksOffKeepsWhatWasSound) {
  const Folder f;
  SpringsPlan plan(0, pulls(60));
  plan.fails = 7;
  EXPECT_THROW(go(f.at, plan), std::runtime_error);
  EXPECT_EQ(drawn(f.at, plan).size(), 8u);
  plan.fails = -1;
  EXPECT_EQ(go(f.at, plan).worked_out, 53u);
}

TEST(Run, AListThatCannotBeReadIsNotTakenForAnEmptyOne) {
  const Folder f;
  const SpringsPlan plan(0, pulls(10));
  const fs::path file = List(f.at, plan.start()).file();
  fs::create_directories(file);  // where a file should be
  EXPECT_THROW(List(f.at, plan.start()), std::runtime_error);
  fs::remove(file);
  std::ofstream(file) << "something else altogether, and longer than a head";
  const auto size = fs::file_size(file);
  EXPECT_THROW(List(f.at, plan.start()), std::runtime_error);
  EXPECT_EQ(fs::file_size(file), size);
}

}  // namespace
}  // namespace palladion::sim
