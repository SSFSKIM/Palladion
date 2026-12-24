// What a frame reads of its layers in the world (world.h), without a GPU.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <numbers>

#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/world2d/node.h"
#include "world_scenes.h"

namespace palladion::render::world2d {
namespace {

using test::Content;

TEST(Disc, ItsRowsHaveItsAreaAndSpread) {
  for (const auto& [rx, ry] : {std::pair{.4, .4}, {.5, .5}, {.7, .7}, {1.5, 1.5}, {3.3, 3.3}, {8, 5}, {9.2, 9.2}}) {
    const Disc d = disc_rows(rx, ry);
    const auto number = [&](std::size_t k) { return double(std::bit_cast<float>(d.words[k])); };
    double sum = 0, across = 0, down = 0;
    for (std::uint32_t y = 0; y <= 2 * d.reach[1]; ++y) {
      const std::size_t row = DISC_FIRST + DISC_ROW_WORDS * y;
      const int in = int(d.words[row]);
      EXPECT_LE(in + 1, int(d.reach[0]));
      for (int x = -int(d.reach[0]); x <= int(d.reach[0]); ++x) {
        // As the kernel does: the boxes of `in` and of one more, by the part.
        const auto box = [&](int k) { return k >= 0 ? double(std::abs(x) <= k) : x == 0 ? -1. : 0.; };
        const double w = (1 - number(row + 1)) * (in >= 0 ? box(in) : box(-1)) + number(row + 1) * box(in + 1), v = double(y) - d.reach[1];
        sum += w * number(row + 2), across += w * number(row + 2) * x * x, down += w * number(row + 2) * v * v;
      }
    }
    EXPECT_NEAR(sum, std::numbers::pi * rx * ry, 1e-5 * sum);
    EXPECT_NEAR(sum * number(0), 1, 1e-5);
    // The spread of the disc and of a cell.
    if (rx > 3) EXPECT_NEAR(across / sum, rx * rx / 4 + 1. / 12, 2e-2 * rx * rx);
    if (ry > 3) EXPECT_NEAR(down / sum, ry * ry / 4 + 1. / 12, 1e-2 * ry * ry);
  }
}

// Where the copies would take more than they may, the wide discs give first, and a small one as long as it can keeps its
// cells: it has none to spare.
TEST(Copies, TheWidestGetCoarserFirst) {
  const std::vector<Blurred> layers{{1, 8e6}, {40, 8e6}, {.5, 8e6}, {6, 8e6}, {60, 8e6}};
  const auto bytes = [&](const std::vector<double>& k) {
    double all = 0;
    for (std::size_t i = 0; i < layers.size(); ++i) {
      const double d = layers[i].disc, cell = k[i] * std::min(std::sqrt((.25 * d * d + 4. / 3) / (20. / 3)), std::max(1., d / 12));
      if (d > .7) all += 8 * layers[i].area / (cell * cell);
    }
    return all;
  };
  const std::vector<double> none(layers.size(), 1);
  const double whole = bytes(none);
  EXPECT_EQ(coarser(layers, std::uint64_t(whole) + 1), none);
  std::vector<double> before = none;
  for (double most = whole; most > .86 * whole; most *= .99) {
    const auto k = coarser(layers, std::uint64_t(most));
    EXPECT_LE(bytes(k), most * (1 + 1e-9));
    EXPECT_EQ(k[0], 1) << "a disc of a pixel, at " << most / whole;
    EXPECT_EQ(k[2], 1) << "it has no copy";
    for (std::size_t i = 0; i < k.size(); ++i) EXPECT_GE(k[i], before[i]);
    before = k;
  }
  EXPECT_GT(before[3] + before[1] + before[4], 3);
  EXPECT_GT(coarser(layers, 1u << 28)[0], 1) << "but where nothing else is left";
}

/// Of two colours: one of a single colour is no kept picture.
Content two_boxes() { return scene::make_picture_content({test::box(-2, -2, 2, 2, {1, 1, 1, 1}), test::box(-1, -1, 1, 1, {1, 0, 0, 1})}); }
Content two_rounds() { return scene::make_picture_content({test::round(3, 1, 1, {1, 0, 0, 1}), test::round(3, 1, .5f, {0, 1, 0, 1})}); }
const test::Affine2d kHome{1, 0, 0, 1, 0, 0};
const auto nothing = [](const ir::Hash&) -> std::span<const std::uint8_t> { throw std::runtime_error("no resource of that name"); };
std::shared_ptr<const FrameWorld> at_1080(const test::Frame& f, const std::shared_ptr<LayerCells>& cells, std::span<const ir::Hash> afresh = {}) {
  return frame_world(*f, 1920, 1080, nothing, cells, afresh);
}

// The cells that a lens's copy is made from grow finer as its layer comes nearer, up to those of the sharp picture there.
TEST(Copies, AreMadeFromFinerCellsWhereTheLayerIsLarger) {
  const auto cells = std::make_shared<LayerCells>();
  const auto c = two_boxes();
  const float px = 8.f / 1080;
  for (const double large : {.5, 1., 2., 5.}) {
    const test::Affine2d m{large, 0, 0, large, 0, 0};
    const auto sharp = at_1080(test::world({test::standing(c, {m})}), cells);
    const auto soft = at_1080(test::world({test::standing(c, {m}, 20, 1.6f * px)}), cells), wide = at_1080(test::world({test::standing(c, {m}, 20, 60 * px)}), cells);
    ASSERT_FALSE(sharp->read.empty() || soft->copies.empty() || wide->copies.empty());
    EXPECT_EQ(soft->copies[0].name.cells, sharp->read[0].cells) << large;
    EXPECT_LE(wide->copies[0].name.cells[0], std::max(270.f, sharp->read[0].cells[0] / 4)) << large << ": and a wide disc's no finer than it needs";
  }
}

// A layer that changes and holds kept pictures reads the parts of them that a frame reads which shows them alone.
TEST(Drawn, ReadsKeptPicturesOnTheCellsOfTheFrame) {
  const auto cells = std::make_shared<LayerCells>();
  const auto one = two_boxes(), two = two_rounds();
  for (const double x : {0., .37}) {
    const test::Affine2d m{1, 0, 0, 1, x, 0};
    auto both = test::standing(one, {m});
    std::vector<test::Draw2> draws{*both.content->draws[0], *test::standing(two, {m}).content->draws[0]};
    both.content = scene::own_overlay_step(std::move(draws));
    const auto drawn = at_1080(test::world({both}), cells), alone = at_1080(test::world({test::standing(one, {m})}), cells);
    ASSERT_TRUE(drawn->drawn && !drawn->drawn->names().empty());
    EXPECT_FALSE(alone->drawn);
    const auto& names = drawn->drawn->names();
    for (const LayerName& n : alone->read) EXPECT_NE(std::ranges::find(names, n), names.end()) << x;
    for (const LayerName& n : names) EXPECT_EQ(n.cells, alone->read[0].cells);
  }
}

// Where the kept pictures take more than they may, the largest is drawn for the frame, and is no kept picture there either.
TEST(Reads, AKeptPictureTooManyIsDrawnAnew) {
  const auto store = std::make_shared<coverage2d::LayerStore>();
  const auto large = test::drawing(3, 9, 6, 8.f / 1080, true, 40), small = two_rounds();
  const auto f = test::world({test::standing(large, {kHome}), test::standing(small, {kHome})});
  const auto all = read_world(*f, 1920, 1080, nothing, store);
  ASSERT_TRUE(all.world && all.data);
  EXPECT_FALSE(all.world->drawn);
  const auto less = read_world(*f, 1920, 1080, nothing, store, nullptr, nullptr, 3u << 20);
  ASSERT_TRUE(less.world->drawn);
  EXPECT_TRUE(less.world->drawn->names().empty());
  for (const LayerName& n : less.world->read) EXPECT_EQ(n.content, small->hash);
  EXPECT_FALSE(less.world->read.empty());
  EXPECT_NE(less.world->drawn->hash(), at_1080(test::world({test::changing(large, {kHome}), test::standing(small, {kHome})}), store->cells())->drawn->hash());

  // What was laid out on the way is there for the frame that makes the parts.
  const std::shared_ptr<const coverage2d::LayerData> had[] = {all.data, nullptr};
  const auto data = coverage2d::LayerData::make(all.world->contents, store, nullptr, nullptr, had);
  for (const LayerName& n : all.world->read) {
    ASSERT_TRUE(data->find(n));
    EXPECT_EQ(data->find(n), all.data->find(n));
  }
}

}  // namespace
}  // namespace palladion::render::world2d
