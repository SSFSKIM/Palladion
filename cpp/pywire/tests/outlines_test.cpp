// An outline's points, corners and sides, for the sanitizer builds. That they are the SDK's own is
// python/palladion/three_d/tests/test_from_outlines.py, where both are at hand.
#include "palladion/pywire/outlines.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <stdexcept>

namespace palladion::pywire {
namespace {

TEST(Outlines, AStarIsFilledByItsEars) {
  std::vector<double> star;
  for (int i = 0; i < 40; ++i) {
    const double r = i % 2 ? 1 : 3, a = i * std::acos(-1.0) / 20;
    star.insert(star.end(), {r * std::cos(a), r * std::sin(a)});
  }
  const auto found = ears(star, 1e-12);
  ASSERT_EQ(found.size(), 3u * 38);
  double area = 0, whole = 0;
  const auto twice = [&](std::size_t a, std::size_t b) { return star[2 * a] * star[2 * b + 1] - star[2 * b] * star[2 * a + 1]; };
  for (std::size_t t = 0; t < found.size(); t += 3)
    for (int k = 0; k < 3; ++k) area += twice(std::size_t(found[t + k]), std::size_t(found[t + (k + 1) % 3]));
  for (std::size_t i = 0; i < 40; ++i) whole += twice(i, (i + 1) % 40);
  EXPECT_NEAR(area, whole, 1e-9);
}

TEST(Outlines, ItEndsOnWhatHasNoEars) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_LE(ears(std::vector<double>{0, 0, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0}, 1e-12).size(), 12u);  // a line there and back
  EXPECT_LE(ears(std::vector<double>{0, 0, nan, 0, 2, 0, 3, 1, 4, nan, 5, 0}, nan).size(), 12u);
  EXPECT_TRUE(ears(std::vector<double>{0, 0, 1, 0}, 0).empty());
  EXPECT_THROW(ears(std::vector<double>{0, 0, 1}, 0), std::invalid_argument);
}

TEST(Outlines, OnlyTheBendsOfALineAreKept) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto length = [](double x, double y) { return std::hypot(x, y); };
  std::vector<double> line{0, 0, 1, 0, 2, 0, 3, 2, 4, 0, 5, 0};
  std::vector<std::uint8_t> keep{1, 0, 0, 0, 0, 1};
  needed(line, keep, 1e-3, length);
  EXPECT_EQ(keep, (std::vector<std::uint8_t>{1, 0, 1, 1, 1, 1}));
  line[4] = nan, keep = {1, 0, 0, 0, 0, 1};
  needed(line, keep, 1e-3, length);
  EXPECT_EQ(keep, (std::vector<std::uint8_t>{1, 0, 0, 0, 0, 1}));
  keep.pop_back();
  EXPECT_THROW(needed(line, keep, 1e-3, length), std::invalid_argument);
}

TEST(Outlines, SidesThatShareAnEndDoNotCross) {
  const std::vector<double> square{0, 0, 1, 0, 1, 1, 0, 1}, next{1, 0, 1, 1, 0, 1, 0, 0}, bow{0, 0, 1, 1, 1, 0, 0, 1}, bow_next{1, 1, 1, 0, 0, 1, 0, 0};
  EXPECT_FALSE(crossing(square, next, 1e-12));
  EXPECT_TRUE(crossing(bow, bow_next, 1e-12));
}

}  // namespace
}  // namespace palladion::pywire
