// A film's plan that is made while its first chunks are drawn (src/plan_ahead.h), against the whole plan of each part.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>

#include "jobs_fixture.h"
#include "mixed.h"
#include "palladion/media/chunks.h"
#include "palladion/render/loop/engine.h"
#include "plan_ahead.h"

namespace palladion::daemon::jobs::detail {
namespace {

using namespace palladion::daemon::jobs::test;
namespace media = palladion::media;
using namespace std::chrono_literals;

// A square that moves for a beat of `length` frames, rests for the next, and so on. `to`: how far it is at the end of a
// move. Past a float's range, the frames there have no description.
std::vector<std::uint8_t> moves_and_rests(int beats, std::int64_t length, double to) {
  et::Package p;
  static int made = 0;  // each is another package: the plans of a process are remembered
  const std::uint32_t sq = p.path(0, et::unit_square());
  p.base(sq, S::PropertyId::FillColor, et::constant({0.2, 0.6, 1.0 / ++made}));
  p.base(sq, S::PropertyId::FillOpacity, et::constant({1.0}));
  std::vector<std::uint32_t> all;
  for (int i = 0; i < beats; ++i) all.push_back(p.frames(length));
  p.t().root = p.seq(all);
  for (int i = 0; i < beats; i += 2) {
    const double side = i % 4 ? -1 : 1;
    p.tween(sq, S::PropertyId::Translation, all[std::size_t(i)], et::constant({-side, double(i), 0}),
            et::constant({i + 2 < beats ? side : to, double(i), 0}));
  }
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

// A triangle in 3D at `x` of each frame.
// `items`: the lengths of what its timeline plays beside that, one after another; the rest of it is one more. `camera`: the camera
// goes there, and not the triangle. `lit`: under a sky that things keep off one another.
std::vector<std::uint8_t> placed_3d(const std::vector<double>& x, const std::vector<std::int64_t>& items = {}, bool camera = false, bool lit = false) {
  et::Package p;
  std::vector<std::uint32_t> each;
  for (std::size_t f = 0; f < x.size(); ++f) each.push_back(p.frames(1));
  std::vector<std::uint32_t> parts;  // each is several things at once
  auto from = each.begin();
  for (const std::int64_t n : items) parts.push_back(p.par({p.seq({from, from + n})})), from += n;
  if (!items.empty()) parts.push_back(p.par({p.seq({from, each.end()})}));
  p.t().root = p.seq(items.empty() ? each : parts);
  const std::uint32_t eye = p.camera(), mesh = p.mesh(0);
  if (lit) p.light(0, S::LightKind::Sky);
  for (std::size_t f = 0; f < x.size(); ++f)
    p.tween(camera ? eye : mesh, S::PropertyId::Translation, each[f], et::constant({x[f], 0, 0}), et::constant({x[f], 0, 0}));
  ir::Diagnostics d;
  std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
  if (!built) throw std::runtime_error("the test package does not build: " + et::messages(d));
  return std::move(built->file);
}

struct Film : ::testing::Test {
  Daemon files;  // for its directory
  std::vector<ChunkPackage> packages;
  std::mutex m;
  std::map<std::string, int> looked;
  std::set<std::string> kept;  // the store
  std::atomic<bool> somebody_draws{false};
  std::function<void()> before_a_frame;  // is described, on its thread
  render::source::Blur blur;

  std::uint32_t add(const std::vector<std::uint8_t>& package) {
    const fs::path at = files.dir / (std::to_string(packages.size()) + ".pldn");
    const ir::Hash hash = *ir::Hash::from_hex(write_package(at, package));
    ir::Diagnostics d;
    const auto frames = dl::PackageFrames::open(opened_packages().open(at, d), d);
    packages.push_back({{at, hash}, facts_of(*frames)});
    return std::uint32_t(packages.size() - 1);
  }
  static std::string name(std::span<const ir::Hash> keys) { return media::chunkKey("a stream", {}, keys).hex(); }
  static constexpr media::CutRule kRule{.window = 20, .longest = 60};
  PlanAhead::With with(std::vector<PlanAhead::Part> parts) {
    return {.packages = packages, .parts = std::move(parts), .blur = blur, .rule = kRule, .name = name,
            .there = [this](const PlanAhead::Chunk& c) {
              std::lock_guard l(m);
              ++looked[c.key];
              return kept.contains(c.key);
            },
            .give_way = [this] {
              if (before_a_frame) before_a_frame();
              return somebody_draws.load();
            }};
  }
  PlanAhead::Part shot(std::uint32_t package, std::int64_t first = 0, std::int64_t end = 0) const {
    return {package, first, (end ? end : packages[package].facts.frames) - first, {}};
  }
  // Every frame's key, each described for itself.
  std::vector<ir::Hash> keys_of(std::uint32_t package) const {
    std::vector<std::int64_t> frames(std::size_t(packages[package].facts.frames));
    std::iota(frames.begin(), frames.end(), std::int64_t(0));
    ir::Diagnostics d;
    std::vector<ir::Hash> out;
    eval::LooseCurves loose;
    for (const Shown& s : describe_frames(opened_scene(packages[package].file), frames, blur, d, loose).value()) out.push_back(s.key);
    return out;
  }
  std::vector<ir::Hash> keys_of(const PlanAhead::Part& p) const {
    if (p.mixed.empty()) {
      const auto all = keys_of(p.package);
      return {all.begin() + p.first, all.begin() + p.first + p.count};
    }
    std::vector<ir::Hash> out;
    for (const W::MixedFrame& x : p.mixed)
      out.push_back(mixed_key(x, keys_of(x.package())[std::size_t(x.frame())],
                              x.over() == W::Over::Picture ? keys_of(x.over_package())[std::size_t(x.over_frame())] : ir::Hash{}));
    return out;
  }
  std::vector<media::ChunkRange> cut(const PlanAhead::Part& p) const {
    std::vector<std::int64_t> beats;
    if (p.mixed.empty())
      for (const std::int64_t b : packages[p.package].facts.beats) beats.push_back(b - p.first);
    return media::chunkRanges(keys_of(p), beats, kRule);
  }
  static std::vector<const PlanAhead::Chunk*> all_of(PlanAhead& plan) {
    std::vector<const PlanAhead::Chunk*> out;
    const auto end = std::chrono::steady_clock::now() + 60s;
    while (!plan.over() && std::chrono::steady_clock::now() < end)
      for (const PlanAhead::Chunk* c : plan.take(20ms)) out.push_back(c);
    EXPECT_TRUE(plan.over());
    return out;
  }
};

// A pause that is a frame longer changes the names of the frames at its ends and of no later one, though each reads four others
// and has another number in the scene.
TEST_F(Film, ALongerPauseRenamesNoLaterFrame) {
  blur.beside = true;
  constexpr int kMoves = 40, kRests = 36;
  const auto film = [&](int rests, bool parts) {
    std::vector<double> x;
    for (int f = 0; f < kMoves; ++f) x.push_back(.1 * f);
    x.resize(x.size() + std::size_t(rests), 7);
    for (int f = 0; f < kMoves; ++f) x.push_back(8 + .1 * f);
    return keys_of(add(placed_3d(x, parts ? std::vector<std::int64_t>{kMoves, rests} : std::vector<std::int64_t>{})));
  };
  const auto renamed = [&](bool parts) {
    const std::vector<ir::Hash> before = film(kRests, parts), after = film(kRests + 1, parts);
    std::set<int> out;
    for (int f = 0; f < kMoves + kRests; ++f)
      if (before[std::size_t(f)] != after[std::size_t(f)]) out.insert(f);
    for (int f = 0; f < kMoves; ++f)
      if (before[std::size_t(kMoves + kRests + f)] != after[std::size_t(kMoves + kRests + 1 + f)]) out.insert(1000 + f);
    return out;
  };
  // The pause's last frames read the move after it, and its first three frames read back into the pause: over the border each
  // of the five has the set of its own place, which moved by one.
  const std::set<int> parts = renamed(true);
  for (const int f : parts) EXPECT_TRUE((f >= kMoves + kRests - 3 && f < kMoves + kRests) || (f >= 1000 && f < 1003)) << f;
  EXPECT_LE(parts.size(), 6u);
  EXPECT_GE(renamed(false).size(), std::size_t(kMoves - 3)) << "where nothing says that the pause is an item of its own";
}

// Whatever comes first: the chunks, their names and the frames' keys are those of the whole plan, each name is looked up
// once, and what is there is nobody's to make. A frame that is to be drawn has the description it was named by, once.
TEST_F(Film, TheChunksAreThoseOfTheWholePlan) {
  const std::uint32_t a = add(moves_and_rests(9, 25, 2)), b = add(moves_and_rests(5, 31, 3));
  using M = W::MixedFrame;
  PlanAhead::Part passage;
  for (int k = 0; k < 9; ++k) passage.mixed.push_back(M(180 + k, k, k + 1, 10, a, b, 0, W::Over::Picture));
  passage.mixed.push_back(M(9, 0, 1, 2, b, 0, 0x102030, W::Over::Color));
  passage.count = 10;
  const std::vector<PlanAhead::Part> parts{shot(a, 0, 180), passage, shot(b, 9), shot(a, 0, 180), shot(a, 30, 90)};

  const auto first = keys_of(a);
  const std::string stored = name(std::span(first).subspan(0, std::size_t(cut(parts[0])[0].count)));
  kept.insert(stored);
  PlanAhead plan(with(parts));
  const auto made = all_of(plan);
  ir::Diagnostics d;
  EXPECT_FALSE(plan.failed(d));

  std::set<std::string> names, asked;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    SCOPED_TRACE(i);
    EXPECT_TRUE(plan.whole(i));
    const std::vector<ir::Hash> keys = keys_of(parts[i]);
    EXPECT_TRUE(std::ranges::equal(plan.keys(i), keys));
    const auto ranges = cut(parts[i]);
    const auto got = plan.chunks(i);
    ASSERT_EQ(got.size(), ranges.size());
    for (std::size_t k = 0; k < got.size(); ++k) {
      EXPECT_EQ((media::ChunkRange{got[k]->first, got[k]->count}), ranges[k]);
      EXPECT_EQ(got[k]->key, name(std::span(keys).subspan(std::size_t(ranges[k].first), std::size_t(ranges[k].count))));
      names.insert(got[k]->key);
    }
  }
  EXPECT_GT(cut(parts[0]).size(), 2u);
  for (const PlanAhead::Chunk* c : made) EXPECT_TRUE(asked.insert(c->key).second) << "to be made twice";
  EXPECT_FALSE(asked.contains(stored));
  asked.insert(stored);
  EXPECT_EQ(asked, names);
  for (const auto& [key, times] : looked) EXPECT_EQ(times, 1) << key;
  EXPECT_EQ(looked.size(), names.size());

  for (const std::uint32_t part : {0u, 2u})
    for (const PlanAhead::Chunk* c : made) {
      if (c->part != part) continue;
      const PlanAhead::Part& p = parts[part];
      const auto keys = keys_of(p);
      for (std::size_t k = std::size_t(c->first); k < std::size_t(c->first + c->count); ++k) {
        if (k && keys[k] == keys[k - 1]) continue;  // of a hold, which is drawn at its first frame
        const auto description = plan.description(p.package, p.first + std::int64_t(k));
        ASSERT_TRUE(description) << part << ' ' << k;
        EXPECT_EQ(shown_by(*opened_scene(packages[p.package].file), *description, {}).key, keys[k]);
        EXPECT_FALSE(plan.description(p.package, p.first + std::int64_t(k))) << "given twice";
      }
    }
}

// However unevenly the threads get on, and whatever they take over from one another, every frame is one thread's.
TEST_F(Film, EveryFrameIsDescribedOnce) {
  std::atomic<int> described{0};
  std::atomic<unsigned> seed{0};
  before_a_frame = [&] {
    thread_local std::mt19937 random(++seed);
    ++described;
    std::this_thread::sleep_for(std::chrono::microseconds(random() % 8 ? random() % 100 : random() % 4000));
  };
  for (const std::int64_t frames : {3, 40, 41, 230, 900}) {
    SCOPED_TRACE(frames);
    const std::uint32_t a = add(moves_and_rests(1, frames, 2));
    described = 0;
    PlanAhead plan(with({shot(a)}));
    all_of(plan);
    EXPECT_EQ(described, frames);
    EXPECT_TRUE(plan.whole(0));
    EXPECT_TRUE(std::ranges::equal(plan.keys(0), keys_of(a)));
  }
  // Those too that a shot's first and last frames are only made from, wherever a block is taken apart: of these, no
  // description is kept.
  blur.beside = true;
  static int made = 0;  // each is another package, as above
  for (int round = 0; round < 40; ++round) {
    SCOPED_TRACE(round);
    ++made;
    const int first = round % 5, frames = 1 + round * 7 % 60, after = round % 4;
    std::vector<double> x;
    for (int f = 0; f < first + frames + after; ++f) x.push_back(f + .001 * made);
    const std::uint32_t a = add(placed_3d(x));
    described = 0;
    PlanAhead plan(with({shot(a, first, first + frames)}));
    all_of(plan);
    EXPECT_EQ(described, std::min(first, 3) + frames + std::min(after, 3));
    EXPECT_TRUE(plan.whole(0));
    EXPECT_TRUE(std::ranges::equal(plan.keys(0), keys_of(shot(a, first, first + frames))));
    for (int f = 0; f < int(x.size()); ++f) EXPECT_EQ(plan.description(a, f) != nullptr, f >= first && f < first + frames) << f;
  }
}

// A film of 40 frames is more than two threads' work, and what one thread is slow at is not left to it.
TEST_F(Film, NoThreadIsLeftWithTheRest) {
  const std::size_t processors = render::loop::usableCpus();
  if (processors < 4) GTEST_SKIP() << "too few processors";
  std::map<std::thread::id, int> of;
  std::mutex mine;
  std::thread::id slow;
  before_a_frame = [&] {
    bool is_slow;
    {
      std::lock_guard l(mine);
      if (of.empty()) slow = std::this_thread::get_id();
      is_slow = slow == std::this_thread::get_id();
      ++of[std::this_thread::get_id()];
    }
    std::this_thread::sleep_for(is_slow ? 40ms : 2ms);
  };
  {
    PlanAhead plan(with({shot(add(moves_and_rests(1, 40, 2)))}));
    all_of(plan);
  }
  EXPECT_GT(of.size(), 2u);
  of.clear();
  {
    PlanAhead plan(with({shot(add(moves_and_rests(1, std::int64_t(48 * processors), 2)))}));
    all_of(plan);
  }
  EXPECT_LT(of[slow], 24);  // a whole block, as it had at the start
}

// A frame whose light is read from key instants has them in its name, whoever makes it: one alone, a plan of all, or the plan ahead; and an
// edit renames those whose keys it touches, and no others.
TEST_F(Film, AFrameIsNamedByTheKeysOfItsLight) {
  std::vector<double> x(96);
  for (std::size_t f = 0; f < x.size(); ++f) x[f] = .01 * double(f * f);
  const std::uint32_t a = add(placed_3d(x, {}, false, true));
  const std::vector<ir::Hash> own = keys_of(a);
  blur.arriving_keys = true;
  const std::vector<ir::Hash> names = keys_of(a);
  for (std::size_t f = 0; f < names.size(); ++f) EXPECT_NE(names[f], own[f]) << f;
  ir::Diagnostics d;
  eval::LooseCurves loose;
  for (const std::int64_t f : {0, 17, 50, 95})
    EXPECT_EQ(describe_frames(opened_scene(packages[a].file), std::span(&f, 1), blur, d, loose).value()[0].key, names[std::size_t(f)]) << f;

  x[40] += 3;  // no key, and in nobody's way but between two of them
  const std::uint32_t b = add(placed_3d(x, {}, false, true));
  const std::vector<ir::Hash> edited = keys_of(b);
  EXPECT_NE(names[40], edited[40]);
  for (const std::size_t f : {0, 10, 20, 70, 95}) EXPECT_EQ(names[f], edited[f]) << f;

  x[41] += 3;
  const std::uint32_t c = add(placed_3d(x, {}, false, true));
  PlanAhead plan(with({shot(c)}));
  all_of(plan);
  EXPECT_FALSE(plan.failed(d));
  EXPECT_TRUE(std::ranges::equal(plan.keys(0), keys_of(c)));
}

// A frame that shares its light with those beside it is named by them too: by an edit of one, those that read it change their
// names and no others, a still stretch has one but for its start, and a plan that is made ahead names every frame, of a part
// whose frames read some outside it too, as the whole plan does.
TEST_F(Film, AFrameIsNamedByTheFramesItIsMadeFrom) {
  std::vector<double> x;
  for (int f = 0; f < 70; ++f) x.push_back(f < 20 ? .1 * f : f < 40 ? 2 : 2 - .1 * (f - 39));
  const std::uint32_t a = add(placed_3d(x));
  const std::vector<ir::Hash> themselves = keys_of(a);
  blur.beside = true;
  const std::vector<ir::Hash> names = keys_of(a);
  std::set<std::size_t> same;  // as the frame before
  for (std::size_t f = 1; f < names.size(); ++f)
    if (names[f] == names[f - 1]) same.insert(f);
  std::set<std::size_t> rest;
  for (std::size_t f = 24; f < 37; ++f) rest.insert(f);  // 23 is the first that reads nothing of the move before, 36 the last of the next
  EXPECT_EQ(same, rest);

  x[50] += .05;  // no jump
  const std::vector<ir::Hash> edited = keys_of(add(placed_3d(x)));
  std::set<std::size_t> renamed;
  for (std::size_t f = 0; f < names.size(); ++f)
    if (names[f] != edited[f]) renamed.insert(f);
  EXPECT_EQ(renamed, (std::set<std::size_t>{47, 49, 50, 51, 53}));

  // One frame's name by itself, as an author's picture has it, and of some that lie apart.
  ir::Diagnostics d;
  eval::LooseCurves loose;
  const std::vector<std::int64_t> some{0, 23, 24, 69, 68, 41};
  for (const std::int64_t f : some)
    EXPECT_EQ(describe_frames(opened_scene(packages[a].file), std::span(&f, 1), blur, d, loose).value()[0].key, names[std::size_t(f)]) << f;
  const auto apart = describe_frames(opened_scene(packages[a].file), some, blur, d, loose).value();
  for (std::size_t k = 0; k < some.size(); ++k) EXPECT_EQ(apart[k].key, names[std::size_t(some[k])]) << some[k];

  // Of a package that nobody has planned, so that the plan ahead describes what it needs.
  using M = W::MixedFrame;
  x[50] += 1;
  const std::uint32_t fresh = add(placed_3d(x)), other = add(placed_3d(std::vector<double>(x.rbegin(), x.rend())));
  PlanAhead::Part passage;
  for (int k = 0; k < 6; ++k) passage.mixed.push_back(M(30 + k, k, k + 1, 7, fresh, other, 0, W::Over::Picture));
  passage.count = 6;
  // (The first part is described from frame 7 on, 24 at a time, so a thread begins inside the still stretch.)
  const std::vector<PlanAhead::Part> parts{shot(fresh, 10, 60), passage, shot(other, 6, 33)};
  PlanAhead plan(with(parts));
  all_of(plan);
  EXPECT_FALSE(plan.failed(d));
  for (std::size_t i = 0; i < parts.size(); ++i) EXPECT_TRUE(std::ranges::equal(plan.keys(i), keys_of(parts[i]))) << i;
  EXPECT_NE(names, themselves);
}

// A cut ends what a frame is named by, as it ends what its picture is made from: two stills with one between them have two
// names, by whichever way a frame is named.
TEST_F(Film, AFrameIsNamedByNothingAcrossAJump) {
  std::vector<double> x(30, -1);
  x.resize(60, 1);
  const std::uint32_t a = add(placed_3d(x, {}, true));
  blur.beside = true;
  const std::vector<ir::Hash> names = keys_of(a);
  for (std::size_t f = 0; f < names.size(); ++f) EXPECT_EQ(names[f], names[f < 30 ? 0 : 59]) << f;
  EXPECT_NE(names[0], names[59]);
  ir::Diagnostics d;
  eval::LooseCurves loose;
  for (const std::int64_t f : {27, 29, 30, 32})
    EXPECT_EQ(describe_frames(opened_scene(packages[a].file), std::span(&f, 1), blur, d, loose).value()[0].key, names[std::size_t(f)]) << f;
  // One that nobody has planned, whose parts begin and end beside the jump.
  x[0] += .01;
  const std::uint32_t fresh = add(placed_3d(x, {}, true));
  const std::vector<PlanAhead::Part> parts{shot(fresh, 5, 29), shot(fresh, 29, 32), shot(fresh, 31, 60)};
  PlanAhead plan(with(parts));
  all_of(plan);
  EXPECT_FALSE(plan.failed(d));
  for (std::size_t i = 0; i < parts.size(); ++i) EXPECT_TRUE(std::ranges::equal(plan.keys(i), keys_of(parts[i]))) << i;
  // What lies across it is described for nobody.
  for (const std::int64_t first : {0, 30}) {
    x[0] += .01;
    std::atomic<int> described{0};
    before_a_frame = [&] { ++described; };
    PlanAhead half(with({shot(add(placed_3d(x, {}, true)), first, first + 30)}));
    all_of(half);
    EXPECT_FALSE(half.failed(d));
    EXPECT_EQ(described, 30) << first;
    before_a_frame = {};
  }
}

// A frame that cannot be described ends the plan there: what stands before it is still to be made, in every part.
TEST_F(Film, WhatComesBeforeAFrameWithoutADescriptionIsPlanned) {
  before_a_frame = [] {
    thread_local std::mt19937 random(std::random_device{}());
    std::this_thread::sleep_for(std::chrono::microseconds(random() % 3000));
  };
  const std::uint32_t good = add(moves_and_rests(7, 25, 2)), bad = add(moves_and_rests(9, 26, 1e39));
  const std::vector<PlanAhead::Part> parts{shot(good), shot(bad), shot(good, 10)};
  PlanAhead plan(with(parts));
  const auto made = all_of(plan);
  ir::Diagnostics d;
  EXPECT_EQ(plan.failed(d), 1u);
  EXPECT_TRUE(d.has_errors());
  EXPECT_TRUE(plan.whole(0));
  EXPECT_FALSE(plan.whole(1));
  EXPECT_GE(plan.keys(1).size(), 208u);  // all before the last move, whoever had them
  EXPECT_EQ(plan.chunks(0).size(), cut(parts[0]).size());
  EXPECT_GE(plan.chunks(1).size(), 2u);  // of the 208 frames before the last move
  std::size_t of_the_second = 0;
  for (const PlanAhead::Chunk* c : made) of_the_second += c->part == 1;
  EXPECT_EQ(of_the_second, plan.chunks(1).size());
}

// It leaves at once when it is no longer wanted, and what it knew by then is not described again.
TEST_F(Film, APlanThatIsLeftGoesOnWhereItWas) {
  const std::uint32_t a = add(moves_and_rests(9, 250, 2));
  const std::vector<PlanAhead::Part> parts{shot(a)};
  std::vector<std::string> before;
  {
    PlanAhead plan(with(parts));
    while (before.empty())
      for (const PlanAhead::Chunk* c : plan.take(20ms)) before.push_back(c->key);
  }
  PlanAhead plan(with(parts));
  const auto made = all_of(plan);
  std::set<std::string> names;
  for (const PlanAhead::Chunk* c : plan.chunks(0)) names.insert(c->key);  // a long rest's are equal
  EXPECT_EQ(plan.chunks(0).size(), cut(parts[0]).size());
  EXPECT_EQ(made.size(), names.size());
  EXPECT_TRUE(names.contains(before.at(0)));
  EXPECT_TRUE(planned(packages[a].file.hash, {}));
}

// A draw that made room at the very end of the planning: every frame has its chunk, and one of them reached nobody.
TEST_F(Film, APlanLeftBeforeItsLastChunkWasTakenIsNotOver) {
  const std::vector<PlanAhead::Part> parts{shot(add(moves_and_rests(7, 25, 2)))};
  PlanAhead plan(with(parts));
  const auto end = std::chrono::steady_clock::now() + 60s;
  while (!plan.whole(0) && std::chrono::steady_clock::now() < end) std::this_thread::sleep_for(1ms);
  plan.stop();
  EXPECT_TRUE(plan.whole(0));
  EXPECT_FALSE(plan.over());
}

// Each once for every run of the package's frames that the film shows, by whichever part; those of a hold too, of which one
// frame was described.
TEST_F(Film, TheCurvesItCouldNotResolveAreSaid) {
  for (const bool holds : {false, true}) {
    SCOPED_TRACE(holds);
    et::Package p;
    p.t().root = p.frames(12);
    const auto t = p.b.param(0);
    const auto finer = t * 3294198.0;  // than any sampling
    p.curve(0, t, holds ? sin(finer) : sin(finer + p.b.time()), 0, 1);
    ir::Diagnostics d;
    const std::optional<ir::BuiltPackage> built = ir::build_package(p.wire(), d);
    ASSERT_TRUE(built) << et::messages(d);
    const std::uint32_t noise = add(built->file);
    PlanAhead plan(with({shot(noise, 1, 4), shot(noise, 8), shot(noise, 3, 6)}));
    all_of(plan);
    plan.stop();
    ir::Diagnostics said;
    plan.report_loose(said);
    ASSERT_EQ(said.items().size(), 2u) << et::messages(said);
    for (const auto& [i, frames] : {std::pair(0u, "frames 1 to 5"), std::pair(1u, "frames 8 to 11")}) {
      EXPECT_EQ(said.items()[i].code->code, "PLOT_APPROXIMATE");
      EXPECT_NE(said.items()[i].message.find(frames), std::string::npos) << said.items()[i].message;
    }
  }
}

TEST_F(Film, NothingIsDescribedWhileAnAuthorsPictureIsDrawn) {
  const std::vector<PlanAhead::Part> parts{shot(add(moves_and_rests(7, 25, 2)))};
  somebody_draws = true;
  PlanAhead plan(with(parts));
  EXPECT_TRUE(plan.take(200ms).empty());
  EXPECT_TRUE(plan.keys(0).empty());
  EXPECT_FALSE(plan.over());
  somebody_draws = false;
  EXPECT_EQ(all_of(plan).size(), cut(parts[0]).size());
}

// A package that is another one by now, or gone: nobody can plan it, and the message names it.
TEST_F(Film, APackageThatDoesNotOpenIsSaid) {
  const std::uint32_t a = add(moves_and_rests(7, 25, 2)), b = add(moves_and_rests(3, 26, 2));
  write_package(packages[b].file.path, moves_and_rests(3, 27, 2));
  PlanAhead plan(with({shot(a), shot(b)}));
  all_of(plan);
  ir::Diagnostics d;
  expect_refused([&] { plan.failed(d); }, "1.pldn");
}

}  // namespace
}  // namespace palladion::daemon::jobs::detail
