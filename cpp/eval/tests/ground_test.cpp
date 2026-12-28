#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

#include "palladion/eval/ground.h"

namespace palladion::eval {
namespace {

constexpr Lattice kOn{65, 49, 1.0 / 64};
std::vector<double> bumpy() {
  std::vector<double> h(kOn.across * kOn.along);
  for (std::size_t k = 0; k < h.size(); ++k) h[k] = 0.02 * std::sin(0.9 * double(k % kOn.across)) * std::sin(0.7 * double(k / kOn.across));
  return h;
}

TEST(Ground, RiversLeaveNoHollowAndDrainAllOfTheLand) {
  std::vector<double> h = bumpy(), rise(h.size(), 0.2), sunk(h.size()), area(h.size());
  rivers(kOn, {.steps = 60, .steepest = 2.0}, rise, sunk, h, area);
  std::vector<double> low = h;
  double out = 0;
  for (std::size_t y = 0; y < kOn.along; ++y)
    for (std::size_t x = 0; x < kOn.across; ++x) {
      const std::size_t k = y * kOn.across + x;
      if (!x || !y || x + 1 == kOn.across || y + 1 == kOn.along) out += area[k];
      else EXPECT_GT(h[k], -0.03);
    }
  EXPECT_NEAR(out, double(h.size()) * kOn.cell * kOn.cell, 1e-9);
  EXPECT_GT(*std::ranges::max_element(h), 0.05);
  std::vector<double> again = bumpy(), other(h.size());
  rivers(kOn, {.steps = 60, .steepest = 2.0}, rise, sunk, again, other);
  EXPECT_EQ(h, again);
}

TEST(Ground, RainCarriesAndMakesNothing) {
  std::vector<double> h(kOn.across * kOn.along), soil(h.size());
  for (std::size_t k = 0; k < h.size(); ++k) h[k] = 0.3 - 0.2 * std::hypot(double(k % kOn.across) - 32, double(k / kOn.across) - 24) / 40;
  const double before = std::accumulate(h.begin(), h.end(), 0.0);
  rain(kOn, {.drops = 4000}, h, soil);
  EXPECT_LE(std::accumulate(h.begin(), h.end(), 0.0), before + 1e-9);  // what runs over the edge is gone
  EXPECT_GT(std::accumulate(soil.begin(), soil.end(), 0.0), 0.0);
  EXPECT_LT(*std::ranges::max_element(h), 0.32);
}

TEST(Ground, WhatIsTooSteepSlidesUntilItIsNot) {
  std::vector<double> h(kOn.across * kOn.along), soil(h.size()), steepest(h.size(), 0.6);
  for (std::size_t y = 14; y < 35; ++y)
    for (std::size_t x = 20; x < 45; ++x) h[y * kOn.across + x] = 0.1;
  const double before = std::accumulate(h.begin(), h.end(), 0.0);
  slides(kOn, steepest, 4000, h, soil);
  EXPECT_NEAR(std::accumulate(h.begin(), h.end(), 0.0), before, 1e-6);
  double most = 0;
  for (std::size_t k = 0; k + 1 < h.size(); ++k)
    if (k % kOn.across + 1 < kOn.across) most = std::max(most, std::abs(h[k + 1] - h[k]) / kOn.cell);
  EXPECT_LT(most, 0.62);
}

TEST(Ground, AllThatFallsOnTheLandLeavesIt) {
  const std::vector<double> h = bumpy();
  std::vector<double> area(h.size());
  drains(kOn, h, area);
  double out = 0;
  for (std::size_t k = 0; k < h.size(); ++k)
    if (const std::size_t x = k % kOn.across, y = k / kOn.across; !x || !y || x + 1 == kOn.across || y + 1 == kOn.along) out += area[k];
  EXPECT_NEAR(out, double(h.size()), 1e-6);
}

}  // namespace
}  // namespace palladion::eval
