// What a frame reads of its layers in the world (world.h), without a GPU.
#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <numbers>

#include "palladion/render/world2d/world.h"

namespace palladion::render::world2d {
namespace {

TEST(Disc, ItsWeightsAreACellsPartsOfIt) {
  for (const auto& [rx, ry] : {std::pair{.4, .4}, {.7, .7}, {3.3, 3.3}, {8, 5}, {25.2, 25.2}}) {
    const Disc d = disc_weights(rx, ry);
    const std::uint32_t rows = 2 * d.reach[1] + 1;
    const auto weight = [&](std::uint32_t k) { return std::bit_cast<float>(d.words[DISC_ROW_WORDS * rows + k]); };
    EXPECT_NEAR(1 / double(weight(0)), std::numbers::pi * rx * ry, 2e-3 * rx * ry + 1e-3);
    double sum = 0, across = 0, down = 0;
    for (std::uint32_t y = 0; y < rows; ++y) {
      const std::uint32_t* row = &d.words[DISC_ROW_WORDS * y];
      const int in = int(row[0]);
      const auto add = [&](int x, double w) {
        const double v = double(y) - d.reach[1], both = x ? 2 * w : w;
        sum += both, across += both * x * x, down += both * v * v;
        EXPECT_LE(x, int(d.reach[0]));
      };
      for (int x = 0; x <= in; ++x) add(x, weight(0));
      for (std::uint32_t k = 0; k < row[2]; ++k) add(in + 1 + int(k), weight(1 + row[1] + k));
    }
    EXPECT_NEAR(sum, 1, 1e-5);
    // The spread of the disc and of a cell.
    if (rx > 3) EXPECT_NEAR(across, rx * rx / 4 + 1. / 12, 2e-2 * rx * rx);
    if (ry > 3) EXPECT_NEAR(down, ry * ry / 4 + 1. / 12, 2e-2 * ry * ry);
  }
}

}  // namespace
}  // namespace palladion::render::world2d
