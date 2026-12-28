// Bricks of something that fills space (field_block.h): what is written is read again as finely as it says, wherever it lies, and a
// file that isn't one is refused.
#include "palladion/ir/field_block.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace palladion::ir {
namespace {

float heap(int x, int y, int z) { return std::max(0.f, 3 - .02f * float(x * x + y * y + z * z)) ; }

FieldMoment moment() {
  FieldMoment m;
  m.cell = .05f, m.channels = 2, m.factor = {2, 300, 1, 1}, m.flows = true;
  for (int z = -2; z < 2; ++z)
    for (int y = -2; y < 2; ++y)
      for (int x = -3; x < 3; ++x) {
        FieldBrick b;
        b.at = {x, y, z};
        for (int k = 0; k < 2; ++k)
          for (int c = 0; c < 512; ++c) b.cells.push_back((k ? .1f : 1.f) * heap(8 * x + c % 8, 8 * y + c / 8 % 8, 8 * z + c / 64));
        for (int p = 0; p < 8; ++p) b.flow[std::size_t(p)] = {float(x), float(p), -1.5f};
        m.bricks.insert(m.bricks.begin(), std::move(b));
      }
  return m;
}

TEST(FieldBlock, WhatIsWrittenIsReadAgainWhereverItLies) {
  const std::vector<std::uint8_t> file = field_block(moment());
  std::string why;
  const auto h = field_head(file, file.size(), why);
  ASSERT_TRUE(h) << why;
  EXPECT_LT(h->bricks, 4u * 4 * 6);  // those without anything are left out
  EXPECT_GE(h->most[0], 3.f); EXPECT_LT(h->most[0], 3.001f);
  float off = 0;
  for (int z = -20; z < 20; ++z)
    for (int y = -20; y < 20; ++y)
      for (int x = -30; x < 30; ++x) {
        const FieldCell c = field_cell(*h, file.data(), 0, {x, y, z}).value_or(FieldCell{});
        off = std::max(off, std::abs(c.numbers[0] - 2 * heap(x, y, z)));
        EXPECT_NEAR(c.numbers[1], 30 * heap(x, y, z), .2);
        if (heap(x, y, z) > 0) {
          EXPECT_NEAR(c.speed[0], std::floor(float(x) / 8), 1e-3);
          EXPECT_NEAR(c.speed[1], (x & 4) / 4 + (y & 4) / 2 + (z & 4), 1e-3);
          EXPECT_NEAR(c.speed[2], -1.5, 1e-3);
        }
      }
  EXPECT_LT(off, 2 * 3 / 255. / 2 * 1.01);  // half a step of the widest brick
  EXPECT_EQ(field_block(moment()), file);
}

TEST(FieldBlock, ABricksHighestIsNotBelowAnyOfItsCells) {
  FieldMoment m;
  m.cell = 1;
  for (int i = 0; i < 200; ++i) {
    FieldBrick b;
    b.at = {i, 0, 0};
    for (int c = 0; c < 512; ++c) b.cells.push_back(std::sin(float(i * 512 + c)) * .1f * float(i) + 20);
    m.bricks.push_back(std::move(b));
  }
  const std::vector<std::uint8_t> file = field_block(m);
  std::string why;
  const auto h = field_head(file, file.size(), why);
  ASSERT_TRUE(h) << why;
  for (std::uint32_t i = 0; i < 200; ++i) {
    FieldRange r;
    std::memcpy(&r, file.data() + h->ranges_at + i * sizeof r, sizeof r);
    EXPECT_GE(r.low + 255 * r.step, *std::ranges::max_element(m.bricks[i].cells));
  }
}

// A slope over two levels, the finer one only where x < 0: it is the slope everywhere, across the seam too.
TEST(FieldBlock, LevelsGoOverIntoEachOther) {
  FieldMoment m;
  m.cell = .1f, m.flows = true;
  const auto slope = [](double x, double y, double z) { return 5 + x + .5 * y - .25 * z; };
  for (std::uint32_t level = 0; level < 2; ++level)
    for (int z = -2; z < 2; ++z)
      for (int y = -2; y < 2; ++y)
        for (int x = -2; x < (level ? 2 : 0); ++x) {
          FieldBrick b;
          b.at = {x, y, z}, b.level = level;
          const double cell = .1 * (1 << level);
          for (int c = 0; c < 512; ++c) b.cells.push_back(float(slope((8 * x + c % 8 + .5) * cell, (8 * y + c / 8 % 8 + .5) * cell, (8 * z + c / 64 + .5) * cell)));
          for (auto& v : b.flow) v = {1, 0, -2};
          m.bricks.push_back(std::move(b));
        }
  const std::vector<std::uint8_t> file = field_block(m);
  std::string why;
  const auto h = field_head(file, file.size(), why);
  ASSERT_TRUE(h) << why;
  EXPECT_EQ(h->levels, 2u);
  EXPECT_EQ(h->level[0].bricks, 32u); EXPECT_EQ(h->level[1].bricks, 64u);
  for (double x = -1.5; x < 1.5; x += .037)
    for (double y = -1.45; y < 1.5; y += .31) {
      const FieldCell c = field_at(*h, file.data(), {x, y, .3 * y});
      EXPECT_NEAR(c.numbers[0], slope(x, y, .3 * y), .02) << x << " " << y;
      EXPECT_NEAR(c.speed[2], -2, 1e-3);
    }
}

// A finer brick that holds nothing says so, and nothing is there; without it the coarse one's wide cells mix what lies beside it into it.
TEST(FieldBlock, WhatAFineBrickKnowsToBeEmptyIsEmpty) {
  const auto file = [](bool said) {
    FieldMoment m;
    m.cell = 1, m.flows = true;
    const auto add = [&](std::array<std::int32_t, 3> at, std::uint32_t level, auto&& much) {
      FieldBrick b;
      b.at = at, b.level = level;
      for (int c = 0; c < 512; ++c) b.cells.push_back(much(c % 8));
      for (auto& v : b.flow) v = {float(1 + level), 0, 0};
      m.bricks.push_back(std::move(b));
    };
    add({0, 0, 0}, 0, [](int) { return 1.f; });             // full up to x = 8, and nothing from there on
    add({0, 0, 0}, 2, [](int x) { return x < 2 ? 1.f : 0.f; });  // of 32 metres
    if (said) add({1, 0, 0}, 0, [](int) { return 0.f; });
    if (said) add({9, 0, 0}, 0, [](int) { return 0.f; });  // over which nothing is
    return field_block(m);
  };
  const auto at = [](const std::vector<std::uint8_t>& f, double x) {
    std::string why;
    const auto h = field_head(f, f.size(), why);
    EXPECT_TRUE(h) << why;
    return h ? field_at(*h, f.data(), {x, 4, 4}) : FieldCell{};
  };
  const auto said = file(true), unsaid = file(false);
  EXPECT_GT(at(unsaid, 8.6).numbers[0], .3f);
  EXPECT_EQ(at(said, 8.6).numbers[0], 0);
  EXPECT_NEAR(at(said, 8.1).numbers[0], .4, 1e-3) << "between the last cell and the first empty one";
  EXPECT_NEAR(at(said, 7.9).numbers[0], .6, 1e-3);
  EXPECT_NEAR(at(said, 12).speed[0], 3, 1e-3) << "as the coarse one goes";
  std::string why;
  const auto h = field_head(said, said.size(), why);
  ASSERT_TRUE(h) << why;
  EXPECT_EQ(h->bricks, 2u);
  EXPECT_EQ(h->level[0].across[0], 2u) << "and not as far as what needn't be said";
}

TEST(FieldBlock, WhatLiesTooFarApartForItsTableIsRefusedBeforeThereIsRoomForIt) {
  const std::vector<FieldPlace> near{{{0, 0, 0}, 0}, {{300, 300, 300}, 0}}, far{{{0, 0, 0}, 0}, {{1000, 1000, 1000}, 0}}, farthest{{{-2147483647, 0, 0}, 0}, {{2147483647, 0, 0}, 0}};
  EXPECT_EQ(field_frame(near, .0012f, 1, false).table.size(), 301u * 301 * 301);
  for (const auto& places : {far, farthest}) try {
      field_frame(places, .0012f, 1, false);
      ADD_FAILURE();
    } catch (const std::runtime_error& e) {
      EXPECT_NE(std::string(e.what()).find("more room than one can be kept in"), std::string::npos) << e.what();
    }
}

TEST(FieldBlock, NothingIsAFileTooAndWhatIsNoneIsRefused) {
  std::string why;
  FieldMoment empty;
  empty.cell = 1;
  const std::vector<std::uint8_t> none = field_block(empty);
  ASSERT_TRUE(field_head(none, none.size(), why)) << why;
  EXPECT_EQ(field_at(*field_head(none, none.size(), why), none.data(), {0, 0, 0}).numbers[0], 0);
  const std::vector<std::uint8_t> file = field_block(moment());
  const auto wrong = [&](auto&& change) {
    std::vector<std::uint8_t> f = file;
    FieldHead h;
    std::memcpy(&h, f.data(), sizeof h);
    change(h);
    std::memcpy(f.data(), &h, sizeof h);
    return !field_head(f, f.size(), why);
  };
  EXPECT_FALSE(wrong([](FieldHead&) {}));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.magic[0] = 'x'; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.bytes += 4; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.channels = 5; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.flow_at += 256; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.level[0].across[0] = 70000; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.cell = 0; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.table_at = h.ranges_at; }));
}

}  // namespace
}  // namespace palladion::ir
