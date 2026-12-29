// What a decoded frame's numbers mean, by hand, and by the numbers that their owner's tests have.
#include <gtest/gtest.h>

#include <cmath>

#include "clips.h"

namespace palladion::reference::scene {
namespace {

ClipFrame even(int bits, unsigned y, unsigned cb, unsigned cr) {
  return {.width = 2, .height = 2, .bits = bits, .y = std::vector<std::uint16_t>(4, std::uint16_t(y)), .cb = {std::uint16_t(cb)}, .cr = {std::uint16_t(cr)}};
}
double linear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }

TEST(ExactClips, NumbersAreWhatTheTagsSay) {
  EXPECT_NEAR(colours(even(8, 235, 128, 128), {})[0], 1, 1e-12);
  EXPECT_NEAR(colours(even(8, 16, 128, 128), {})[1], 0, 1e-12);
  EXPECT_NEAR(colours(even(10, 64 + 438, 512, 512), {})[2], 0.5, 1e-12);
  EXPECT_NEAR(colours(even(8, 51, 128, 128), {.full = true})[2], 0.2, 1e-12);
  EXPECT_THROW(colours(even(8, 235, 128, 128), {.chroma_at = 3}), Refused);
  // Y 1/2, Cb 1/8, Cr -1/16 by BT.709.
  const auto v = colours(even(10, 64 + 438, 512 + 112, 512 - 56), {.matrix = 1});
  const double r = 0.5 - 2 * 0.7874 / 16, b = 0.5 + 2 * 0.9278 / 8;
  EXPECT_NEAR(v[0], r, 1e-12);
  EXPECT_NEAR(v[2], b, 1e-12);
  EXPECT_NEAR(v[1], (0.5 - 0.2126 * r - 0.0722 * b) / 0.7152, 1e-12);
  EXPECT_ANY_THROW(colours(even(8, 51, 128, 128), {.transfer = 17}));
}

TEST(ExactClips, RedGreenAndBlueAsTheyAre) {
  // H.273's matrix of 0: green, blue and red in the three planes.
  const ClipFrame f{.width = 1, .height = 1, .bits = 12, .half_across = false, .half_down = false, .y = {4095}, .cb = {819}, .cr = {0}, .alpha = {}};
  const auto v = colours(f, {.matrix = 0, .full = true});
  EXPECT_NEAR(v[0], 0, 1e-12); EXPECT_NEAR(v[1], 1, 1e-12); EXPECT_NEAR(v[2], 0.2, 1e-12);
  EXPECT_NEAR(brightness(f, {.matrix = 0, .full = true})[0], 0.7152 + 0.0722 * 0.2, 1e-12);
  const ClipFrame grey{.width = 1, .height = 1, .half_across = false, .half_down = false, .y = {51}, .cb = {}, .cr = {}, .alpha = {}};
  for (const double x : colours(grey, {.matrix = 0, .full = true})) EXPECT_NEAR(x, 0.2, 1e-12);
  EXPECT_THROW(colours(even(8, 51, 128, 128), {.matrix = 0}), Refused);
}

TEST(ExactClips, WhatIsMultipliedByItsAlphaIsDivided) {
  const auto v = colours(even(8, 51, 128, 128), {.full = true}, {0.5, 1, 0, 0.1});
  EXPECT_NEAR(v[0], 0.4, 1e-12); EXPECT_NEAR(v[3], 0.2, 1e-12); EXPECT_EQ(v[6], 0); EXPECT_EQ(v[9], 1);  // held to white
  // A matte's brightness goes by its own range, whatever its curve and its colours are.
  EXPECT_NEAR(brightness(even(10, 64 + 219, 700, 300), {.transfer = 16, .matrix = 9})[0], 0.25, 1e-12);
  EXPECT_EQ(brightness(even(8, 8, 128, 128), {})[0], 0);
}

TEST(ExactClips, ChromaLiesWhereItsSamplesSit) {
  ClipFrame f{.width = 4, .height = 4, .y = std::vector<std::uint16_t>(16, 126), .cb = std::vector<std::uint16_t>(4, 128), .cr = {128, 156, 128, 156}};
  const auto red = [&](unsigned at, std::size_t x, std::size_t y) { return (colours(f, {.matrix = 1, .chroma_at = at})[(y * 4 + x) * 3] - 110 / 219.0) / (2 * 0.7874 * 28 / 224); };
  for (std::size_t y = 0; y < 4; ++y) {
    EXPECT_NEAR(red(0, 0, y), 0, 1e-12); EXPECT_NEAR(red(0, 1, y), 0.5, 1e-12); EXPECT_NEAR(red(0, 2, y), 1, 1e-12); EXPECT_NEAR(red(0, 3, y), 1, 1e-12);
    EXPECT_NEAR(red(1, 0, y), 0, 1e-12); EXPECT_NEAR(red(1, 1, y), 0.25, 1e-12); EXPECT_NEAR(red(1, 2, y), 0.75, 1e-12); EXPECT_NEAR(red(1, 3, y), 1, 1e-12);
  }
  f.cr = {128, 128, 156, 156};
  EXPECT_NEAR(red(0, 0, 1), 0.25, 1e-12); EXPECT_NEAR(red(2, 0, 1), 0.5, 1e-12); EXPECT_NEAR(red(2, 0, 2), 1, 1e-12);
}

TEST(ExactClips, BrightLightEndsAtWhite) {
  const auto light = [](unsigned code, unsigned transfer) { return linear(colours(even(10, code, 512, 512), {.primaries = 9, .transfer = transfer, .matrix = 9, .full = true})[0]); };
  EXPECT_NEAR(light(767, 18), 0.79, 0.01);  // paper
  EXPECT_NEAR(light(594, 16), 0.79, 0.01);
  EXPECT_NEAR(light(1023, 18), 1, 1e-3);
  EXPECT_NEAR(light(1023, 16), 1, 1e-3);  // 10,000 cd/m2
  EXPECT_NEAR(light(512, 18), std::pow(1 / 12.0, 1.2) * 1000 / 203, 3e-3);  // HLG's middle, 50 cd/m2
  EXPECT_NEAR(light(450, 16), 50 / 203.0, 3e-3);
}

TEST(ExactClips, OtherPrimariesGoThroughLight) {
  // BT.2020's red has more red than BT.709 can show and less than no green; its grey is the same grey.
  const auto grey = colours(even(10, 64 + 438, 512, 512), {.primaries = 9, .matrix = 9});
  for (std::size_t q = 0; q < 3; ++q) EXPECT_NEAR(grey[q], 0.5, 1e-4);
  // R 0.8, G 0.2, B 0.2: of the light, BT.2087's matrix.
  const double y = 0.2627 * 0.8 + 0.7373 * 0.2, cb = (0.2 - y) / (2 * (1 - 0.0593)), cr = (0.8 - y) / (2 * (1 - 0.2627));
  ClipFrame f = even(10, 0, 0, 0);
  f.y.assign(4, std::uint16_t(std::lround(64 + 876 * y))), f.cb = {std::uint16_t(std::lround(512 + 896 * cb))}, f.cr = {std::uint16_t(std::lround(512 + 896 * cr))};
  const auto v = colours(f, {.primaries = 9, .matrix = 9});
  const double r = linear(0.8), g = linear(0.2);
  EXPECT_NEAR(linear(v[0]), 1.6605 * r - 0.5876 * g - 0.0728 * g, 0.005);
  EXPECT_NEAR(linear(v[1]), std::max(0.0, -0.1246 * r + 1.1329 * g - 0.0083 * g), 0.005);
  EXPECT_NEAR(linear(v[2]), std::max(0.0, -0.0182 * r - 0.1006 * g + 1.1187 * g), 0.005);
}

TEST(ExactClips, TheMatchIsNearestToTheIdentity) {
  std::vector<double> got, wanted;
  for (int k = 0; k < 1000; ++k)
    for (int q = 0; q < 3; ++q) got.push_back(0.1 + 0.8 * ((k * (7 + 4 * q)) % 1000) / 1000.0);
  EXPECT_EQ(match(got, got), (std::array<double, 12>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}));
  for (std::size_t k = 0; k < got.size(); ++k) wanted.push_back(got[k] + 0.1);
  // The shift alone would cost 0.01 of its square: what is left is that share of the way, or less.
  const auto m = match(got, wanted);
  for (std::size_t q = 0; q < 3; ++q) EXPECT_NEAR(m[4 * q] * 0.5 + m[4 * q + 1] * 0.5 + m[4 * q + 2] * 0.5 + m[4 * q + 3], 0.6, 0.002);
}

}  // namespace
}  // namespace palladion::reference::scene
