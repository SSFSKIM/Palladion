// How a gas's form is laid out for a frame's moment (view3d/gas.h): no brick where nothing is, all of them where something may be, on one lattice
// for the whole of its life, and never more than there is room for.
#include "palladion/render/view3d/gas.h"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <optional>

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
using At = std::array<std::int32_t, 3>;

// A sample of these bricks, all of whose stuff goes the same way.
struct Made {
  std::vector<std::uint8_t> bytes;
  Gases::Sample sample;
};
std::unique_ptr<Made> sample(const std::vector<std::pair<At, U>>& bricks, std::array<float, 3> way = {}, float cell = .1f, const std::vector<At>& empty = {}) {
  ir::FieldMoment m;
  m.cell = cell, m.flows = way != std::array<float, 3>{};
  for (const auto& [at, level] : bricks) {
    ir::FieldBrick b;
    b.at = at, b.level = level, b.cells.assign(512, 1), b.flow.fill(way);
    m.bricks.push_back(std::move(b));
  }
  for (const At& at : empty) m.bricks.push_back({.at = at, .level = 0, .cells = std::vector<float>(512)});
  auto out = std::make_unique<Made>();
  out->bytes = ir::field_block(std::move(m));
  std::string why;
  const auto head = ir::field_head(out->bytes, out->bytes.size(), why);
  EXPECT_TRUE(head) << why;
  out->sample = {*head, {out->bytes, nullptr}, 0};
  return out;
}
scene::Cloud::Gas between(double opens, double closes, double step = .1) {
  scene::Cloud::Gas g;
  g.step = float(step), g.opens = float(opens * step), g.closes = float(closes * step), g.cell = .1f, g.most = 1;
  return g;
}
// Which brick a place lies in: its level, or none.
std::optional<U> level_at(const GasForm& f, std::array<double, 3> p) {
  std::array<U, 3> b;
  for (std::size_t k = 0; k < 3; ++k) {
    const double at = std::floor((p[k] - f.low[k]) / (GasForm::kSide * f.cell));
    if (at < 0 || at >= f.blocks[k]) return {};
    b[k] = U(at);
  }
  const U word = f.word(b[0], b[1], b[2]);
  if (word & GasForm::kEmpty) return {};
  // Its brick holds the block, from the same multiple on as all others.
  const GasForm::Brick& brick = f.bricks.at(word >> 3);
  const std::array<U, 3> first{brick.at[0] & 0xffff, brick.at[0] >> 16, brick.at[1] & 0xffff};
  EXPECT_EQ(brick.at[1] >> 16, word & 7);
  for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ((b[k] + f.before[k]) >> (word & 7) << (word & 7), first[k]);
  return word & 7;
}

TEST(GasForm, OfNothingIsOneBlockThatSaysSo) {
  const auto none = sample({});
  const GasForm f = gas_form(between(.5, .5), none->sample, none->sample);
  EXPECT_TRUE(f.bricks.empty() && f.words.empty());
  ASSERT_EQ(f.tops.size(), 1u);
  EXPECT_TRUE(f.tops[0] & GasForm::kEmpty);
  EXPECT_GT(f.cell, 0);
}

TEST(GasForm, HasTheBricksOfBothSamplesAsFineAsTheFiner) {
  const auto was = sample({{{0, 0, 0}, 0}, {{0, 0, 1}, 1}}), is = sample({{{0, 0, 0}, 1}, {{5, 0, 0}, 0}});
  const GasForm f = gas_form(between(.5, .5), was->sample, is->sample);
  EXPECT_EQ(level_at(f, {.4, .4, .4}), 0u);
  EXPECT_EQ(level_at(f, {1.2, .4, .4}), 1u) << "of the second's brick, which is twice as long";
  EXPECT_EQ(level_at(f, {.4, .4, 2}), 1u);
  EXPECT_EQ(level_at(f, {4.4, .4, .4}), 0u);
  EXPECT_EQ(level_at(f, {3, .4, .4}), std::nullopt);
  // At one of them, that one's alone.
  const GasForm one = gas_form(between(0, 0), was->sample, was->sample);
  EXPECT_EQ(level_at(one, {4.4, .4, .4}), std::nullopt);
  // An empty block says how far it is to one that has something, and never too far.
  for (const GasForm* g : {&f, &one}) {
    const auto each = [&](auto&& what) {
      for (U z = 0; z < g->blocks[2]; ++z)
        for (U y = 0; y < g->blocks[1]; ++y)
          for (U x = 0; x < g->blocks[0]; ++x) what(std::array<int, 3>{int(x), int(y), int(z)}, g->word(x, y, z));
    };
    each([&](const std::array<int, 3>& at, U word) {
      if (!(word & GasForm::kEmpty)) return;
      int nearest = 5, group = 5;
      each([&](const std::array<int, 3>& to, U other) {
        if (other & GasForm::kEmpty) return;
        const auto off = [&](int by) { return std::max({std::abs(to[0] / by - at[0] / by), std::abs(to[1] / by - at[1] / by), std::abs(to[2] / by - at[2] / by)}); };
        nearest = std::min(nearest, off(1)), group = std::min(group, off(4));
      });
      const U top = g->tops[std::size_t(at[0] / 4) + g->groups[0] * (std::size_t(at[1] / 4) + g->groups[1] * std::size_t(at[2] / 4))];
      if (top & GasForm::kEmpty) ASSERT_EQ(int(top & 15), group);
      else ASSERT_EQ(int(word & 15), nearest);
    });
  }
}

// Where a fine brick of a sample's holds nothing, there is none, though a coarser one lies over it; where the other sample has something, there is.
TEST(GasForm, HasNoneWhereASampleKnowsThatNothingIs) {
  std::vector<At> above;
  for (int z = 0; z < 4; ++z)
    for (int y = 0; y < 4; ++y)
      for (int x = 0; x < 4; ++x)
        if (x || y || z) above.push_back({x, y, z});
  const auto was = sample({{{0, 0, 0}, 0}, {{0, 0, 0}, 2}, {{1, 0, 0}, 2}}, {}, .1f, above), is = sample({{{2, 0, 0}, 0}, {{0, 0, 0}, 2}}, {}, .1f, {{0, 0, 0}, {1, 0, 0}, {3, 3, 3}});
  const GasForm one = gas_form(between(0, 0), was->sample, was->sample);
  EXPECT_EQ(one.bricks.size(), 2u);
  EXPECT_EQ(level_at(one, {.4, .4, .4}), 0u);
  EXPECT_FALSE(level_at(one, {1.2, .4, .4}));
  EXPECT_FALSE(level_at(one, {3, 3, 3}));
  EXPECT_EQ(level_at(one, {3.4, 1, 1}), 2u);
  const GasForm both = gas_form(between(.5, .5), was->sample, is->sample);
  EXPECT_EQ(level_at(both, {.4, .4, .4}), 0u);
  EXPECT_FALSE(level_at(both, {1.2, .4, .4}));
  EXPECT_EQ(level_at(both, {2, .4, .4}), 0u);
  EXPECT_EQ(level_at(both, {.4, 1.2, .4}), 2u) << "of the second's, which knows no better";
  EXPECT_FALSE(level_at(both, {3, 3, 3}));
}

// Its light's cells are up to eight of its own long, so its blocks come and go by twos.
TEST(GasForm, StandsOnOneLattice) {
  for (int k = 0; k < 9; ++k) {
    const auto s = sample({{{-k, 2 * k, 1}, 0}, {{3, 7, 1 + k}, 0}});
    const GasForm f = gas_form(between(0, 0), s->sample, s->sample);
    for (std::size_t a = 0; a < 3; ++a) {
      const double first = f.low[a] / (2 * GasForm::kSide * f.cell);
      EXPECT_NEAR(first, std::round(first), 1e-5);
      EXPECT_EQ(f.blocks[a] % 2, 0u);
    }
  }
}

TEST(GasForm, WhatFliesHasBricksOnItsWay) {
  // Three metres in the tenth of a second between the samples: nearly four bricks.
  const std::array<float, 3> way{30, 0, 0};
  const auto was = sample({{{0, 0, 0}, 0}}, way), is = sample({{{4, 0, 0}, 0}}, way);
  const auto halfway = gas_form(between(.5, .5), was->sample, is->sample);
  for (const double x : {.2, 1.7, 1.9, 2.2, 3.4}) EXPECT_EQ(level_at(halfway, {x, .4, .4}), 0u) << x;
  EXPECT_LE(halfway.bricks.size(), 7u);
  // Of a coarse one all that it covers there, and not its middle alone.
  const auto wide = sample({{{0, 0, 0}, 2}}, {64, 0, 0}), after = sample({{{2, 0, 0}, 2}}, {64, 0, 0});
  for (const double t : {.3, .1}) {  // and also while it has not gone far
    const auto at = gas_form(between(t, t), wide->sample, after->sample);
    for (double x = 6.4 * t + .25; x < 6.4 * t + 2.9; x += .3)
      for (const double y : {.1, 1.5, 3.1}) EXPECT_TRUE(level_at(at, {x, y, y})) << x << " " << y << " at " << t;
  }
  std::size_t told = 0;
  for (const auto& b : halfway.bricks) {
    told += (b.way[0] | b.way[1]) != 0;
    EXPECT_TRUE(!b.way[0] || (b.way[0] & 0xffff) == 0x4f80) << "30, as a half";
  }
  EXPECT_GE(told, 1u);
  // While the shutter is open it comes through all of them.
  const auto open = gas_form(between(0, 1), was->sample, is->sample);
  for (double x = .1; x < 4; x += .2) EXPECT_EQ(level_at(open, {x, .4, .4}), 0u) << x;
  // What is slow has none beside its samples'.
  const auto slow = sample({{{0, 0, 0}, 0}, {{1, 0, 0}, 0}}, {3, 0, 0});
  EXPECT_EQ(gas_form(between(0, 1), slow->sample, slow->sample).bricks.size(), 2u);
}

TEST(GasForm, IsCoarserWhereThereIsNoRoom) {
  std::vector<std::pair<At, U>> all;
  for (int z = 0; z < 8; ++z)
    for (int y = 0; y < 8; ++y)
      for (int x = 0; x < 8; ++x) all.push_back({{x, y, z}, 0});
  const auto s = sample(all);
  const GasForm fine = gas_form(between(0, 0), s->sample, s->sample, 512), coarse = gas_form(between(0, 0), s->sample, s->sample, 511);
  EXPECT_EQ(fine.bricks.size(), 512u); EXPECT_EQ(fine.finer, 1u); EXPECT_NEAR(fine.cell, .1, 1e-6);
  EXPECT_EQ(coarse.bricks.size(), 64u); EXPECT_EQ(coarse.finer, 2u); EXPECT_NEAR(coarse.cell, .2, 1e-6);
  EXPECT_NEAR(coarse.low[0], fine.low[0], 1e-6);
  // Bricks kilometres apart: the blocks between them get long, and there is still an end of them.
  const auto far = sample({{{0, 0, 0}, 0}, {{90, 90, 90}, 0}, {{-400, 700, 300}, 3}});
  const GasForm f = gas_form(between(0, 0), far->sample, far->sample);
  EXPECT_LE(f.tops.size() + f.words.size(), std::size_t(4) << 20);
  EXPECT_NEAR(f.cell / .1, std::exp2(std::round(std::log2(f.cell / .1))), 1e-6);
  EXPECT_TRUE(level_at(f, {.1, .1, .1}));
  EXPECT_TRUE(level_at(f, {72.1, 72.1, 72.1}));
  // A trail along one axis is few bricks, and many rows of the picture.
  all.clear();
  for (int y = 0; y < 30'000; ++y) all.push_back({{0, y, 0}, 0});
  const auto trail = sample(all);
  const GasForm t = gas_form(between(0, 0), trail->sample, trail->sample);
  EXPECT_LE(t.rows(0).end, kMostGasRows + 64);
  EXPECT_TRUE(level_at(t, {.1, 12'000, .1}));
}
}  // namespace
}  // namespace palladion::render::view3d
