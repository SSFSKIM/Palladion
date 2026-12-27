// The key frames that a frame takes its light from (light_keys.h). Those of a scene are in around_test.cpp, by its room.
#include <gtest/gtest.h>

#include <algorithm>
#include <random>

#include "palladion/scene/light_keys.h"

namespace palladion::scene {

static void PrintTo(const LightKeysOf& k, std::ostream* to) {
  for (std::uint32_t l = 0; l < k.levels; ++l) *to << "(" << k.at[l].before << ", " << k.at[l].after << ", " << k.at[l].weight << ") ";
}

namespace {

using Cut = LightKeys::Cut;
using Rest = LightKeys::Rest;

LightKeysOf pairs(std::initializer_list<LightKeysOf::Pair> of) {
  LightKeysOf out;
  for (const auto& p : of) out.at[out.levels++] = p;
  return out;
}

TEST(SceneLightKeys, TheyStandAsFarApartInTimeAtAnyRate) {
  for (const auto& [rate, apart] : {std::pair{60., 16}, {30., 8}, {24., 8}, {120., 32}, {1., 4}}) EXPECT_EQ(LightKeys(100, rate, {}, {}).apart(), apart) << rate;
}

TEST(SceneLightKeys, AFrameReadsThePairAboutItAtEachLevel) {
  const LightKeys k(100, 60, {}, {});
  EXPECT_EQ(k.of(5), pairs({{0, 16, 5 / 16.f}, {0, 8, 5 / 8.f}, {4, 8, .25}}));
  EXPECT_EQ(k.of(8), pairs({{0, 16, .5}, {8, 8, 0}}));
  EXPECT_EQ(k.of(16), pairs({{16, 16, 0}}));
  EXPECT_EQ(k.of(97), pairs({{96, 99, 1 / 3.f}})) << "the scene ends before the finer ones are other ones";
  EXPECT_EQ(k.of(99), pairs({{99, 99, 0}}));
  EXPECT_EQ(k.of(1000), k.of(99));
  EXPECT_EQ(k.coarsest(), (std::vector<std::int64_t>{0, 16, 32, 48, 64, 80, 96, 99}));
}

TEST(SceneLightKeys, ARestIsReadAtItsFirstFrame) {
  const LightKeys k(200, 60, {}, std::vector<Rest>{{40, 60}, {100, 105}});
  for (const std::int64_t f : {40, 50, 60}) EXPECT_EQ(k.of(f), pairs({{40, 40, 0}})) << f;
  EXPECT_EQ(k.of(62), pairs({{40, 76, 2 / 16.f}, {40, 68, 2 / 8.f}, {40, 64, .5}})) << "its last frame has the first one's name";
  EXPECT_EQ(k.of(38), pairs({{32, 40, 6 / 8.f}, {36, 40, .5}}));
  EXPECT_EQ(k.of(103).at[0].before, 92) << "too short a rest is none";
  EXPECT_EQ(LightKeys(60, 60, {}, std::vector<Rest>{{0, 59}}).coarsest(), (std::vector<std::int64_t>{0})) << "a picture that stands";
}

TEST(SceneLightKeys, WhatGoesByIsAskedPartOfTheWay) {
  const LightKeys k(200, 60, {}, std::vector<Rest>{{40, 60}});
  EXPECT_EQ(k.within(0, 16), (std::vector<std::int64_t>{5, 11}));
  EXPECT_EQ(k.within(8, 16), (std::vector<std::int64_t>{11}));
  EXPECT_EQ(k.within(12, 16), std::vector<std::int64_t>());
  EXPECT_EQ(k.begins(40, 76), 60);
  EXPECT_EQ(k.within(40, 76), (std::vector<std::int64_t>{65, 71})) << "a rest goes by the name of its first frame";
  EXPECT_EQ(k.begins(76, 92), 76);
}

TEST(SceneLightKeys, NoFrameReadsAcrossAJump) {
  const LightKeys k(100, 60, {{50, true}, {53, true}}, {});
  EXPECT_EQ(k.of(49), pairs({{49, 49, 0}}));
  for (const std::int64_t f : {50, 51, 52}) EXPECT_EQ(k.of(f).levels, 0u) << f << ": too short for keys";
  EXPECT_EQ(k.of(53), pairs({{53, 53, 0}}));
  EXPECT_EQ(k.of(60).at[0], (LightKeysOf::Pair{53, 69, 7 / 16.f}));
  EXPECT_EQ(LightKeys(1, 60, {}, {}).of(0).levels, 0u) << "a picture alone asks for its light";
}

TEST(SceneLightKeys, AnItemOfTheTimelineBeginsThemAnew) {
  const auto after = [](std::int64_t at) { return LightKeys(200, 60, {{at}}, {}).of(at + 20).at[0].before - at; };
  EXPECT_EQ(after(40), 16);
  EXPECT_EQ(after(43), 16) << "an edit before it moves them as wholes";
  const LightKeys k(200, 60, {{40}, {44}, {97}, {99, true}}, {});
  EXPECT_EQ(k.of(45).at[0].before, 40) << "one so soon after another is left out";
  EXPECT_EQ(k.of(97).at[0].before, 88) << "and one before a jump";
}

TEST(SceneLightKeys, EveryFrameStandsBetweenItsPairs) {
  std::mt19937 rng(7);
  for (int trial = 0; trial < 300; ++trial) {
    const std::int64_t frames = 1 + std::int64_t(rng() % 300);
    std::vector<Cut> cuts;
    std::vector<Rest> rests;
    for (std::int64_t f = std::int64_t(rng() % 40); f < frames; f += 1 + std::int64_t(rng() % 60)) {
      if (rng() % 3) {
        cuts.push_back({f, rng() % 2 == 0});
      } else if (const std::int64_t end = f + 1 + std::int64_t(rng() % 40); end < frames) {
        rests.push_back({f, end}), f = end + 1;
      }
    }
    const LightKeys k(frames, 60, cuts, rests);
    const auto side = [&](std::int64_t f) { return std::ranges::count_if(cuts, [&](const Cut& c) { return c.jumps && c.frame <= f; }); };
    const auto rest = [&](std::int64_t f) { return std::ranges::find_if(rests, [&](const Rest& r) { return r.last - r.first >= 11 && r.first <= f && f <= r.last; }); };
    std::int64_t apart = 0;
    for (std::int64_t f = 0; f < frames; ++f) {
      const LightKeysOf of = k.of(f);
      ASSERT_LE(of.levels, kLightLevels);
      for (std::uint32_t l = 0; l < of.levels; ++l) {
        const auto& [before, after, weight] = of.at[l];
        ASSERT_TRUE(before <= f && before <= after) << f;
        ASSERT_TRUE(side(before) == side(f) && side(after) == side(f)) << f;
        if (rest(f) != rests.end()) ASSERT_TRUE(before == rest(f)->first && after == before) << f;
        if (before == after) continue;
        ASSERT_TRUE(f < after && weight > 0 && weight < 1) << f;
        const std::int64_t from = rest(before) == rests.end() ? before : rest(before)->last;
        ASSERT_FLOAT_EQ(weight, float(f - from) / float(after - from)) << f;
        ASSERT_LE(after - from, k.apart() >> l) << f;
        apart = std::max(apart, after - from);
      }
    }
    ASSERT_LE(apart, 16);
  }
}

}  // namespace
}  // namespace palladion::scene
