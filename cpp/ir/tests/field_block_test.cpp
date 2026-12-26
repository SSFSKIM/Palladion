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
        const FieldCell c = field_cell(*h, file.data(), {x, y, z});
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

TEST(FieldBlock, NothingIsAFileTooAndWhatIsNoneIsRefused) {
  std::string why;
  FieldMoment empty;
  empty.cell = 1;
  const std::vector<std::uint8_t> none = field_block(empty);
  ASSERT_TRUE(field_head(none, none.size(), why)) << why;
  EXPECT_EQ(field_cell(*field_head(none, none.size(), why), none.data(), {0, 0, 0}).numbers[0], 0);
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
  EXPECT_TRUE(wrong([](FieldHead& h) { h.across[0] = 70000; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.cell = 0; }));
  EXPECT_TRUE(wrong([](FieldHead& h) { h.table_at = h.ranges_at; }));
}

}  // namespace
}  // namespace palladion::ir
