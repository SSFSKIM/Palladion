// What a frame reads of its layers in the world (world.h), without a GPU.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <numbers>

#include "palladion/render/world2d/world.h"

namespace palladion::render::world2d {
namespace {

TEST(Disc, ItsRowsHaveItsAreaAndSpread) {
  for (const auto& [rx, ry] : {std::pair{.4, .4}, {.7, .7}, {3.3, 3.3}, {8, 5}, {9.2, 9.2}}) {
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

}  // namespace
}  // namespace palladion::render::world2d
