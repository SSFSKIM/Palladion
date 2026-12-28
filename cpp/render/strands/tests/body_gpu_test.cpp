// engine.strands.body against the strands that it was made of, on the processor: how much of them there is, what is near their points, that light is neither
// lost nor made in it, and that the same strands give the same bytes.
#include <gtest/gtest.h>

#include <random>

#include "made.h"

namespace palladion::render::strands::testing {
namespace {
using D3 = std::array<double, 3>;
D3 sub(const D3& a, const D3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
D3 along(const D3& a, const D3& d, double s) { return {a[0] + d[0] * s, a[1] + d[1] * s, a[2] + d[2] * s}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
template <class F>
void each_cell(U level, F f) {
  const U side = abi::kGrid >> level;
  for (U n = 0; n < side * side * side; ++n) f(std::array<U, 3>{n % side, n / side % side, n / (side * side)});
}

/// A patch of fur a metre across, that leans this way and that, over ground that is as deep as `deep`; of a white that takes no light or of colours.
Strands tuft(U strands, U each, double deep, bool white) {
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> u(0, 1);
  std::normal_distribution<double> n(0, 1);
  Strands s;
  s.each = each;
  for (U i = 0; i < strands; ++i) {
    const double a = 2 * M_PI * u(rng), r = .5 * std::sqrt(u(rng)), tall = .16 + .08 * u(rng), x = .35 * n(rng), y = .35 * n(rng), shade = u(rng);
    for (U k = 0; k < each; ++k) {
      const double t = double(k) / (each - 1);
      for (const double v : {r * std::cos(a) + tall * x * t * t, r * std::sin(a) + tall * y * t * t, tall * t * (1 - .2 * t * (x * x + y * y))}) s.places.push_back(float(v));
      s.widths.push_back(float(.0016 * std::max(1 - t * t, .1)));
      for (const double v : {.7, .4 + .3 * shade, .2 + .2 * shade}) s.colors.push_back(white ? 1.f : float(v));
      for (const double v : {0., 0., k ? 0. : deep}) s.ground.push_back(float(v));
    }
  }
  return s;
}

class BodyOnTheGpu : public ::testing::Test {
 protected:
  static World& world() {
    static World* w = new World;  // its kernels are made once
    return *w;
  }
  void SetUp() override {
    std::string why;
    if (!world().dev && !world().open(&why)) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (world().dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "strands are drawn by Vulkan alone as yet";
  }
  void TearDown() override {
    if (world().dev) EXPECT_TRUE(tk::noErrors(*world().dev)) << world().said();
  }
};

TEST_F(BodyOnTheGpu, HasAsMuchAsItsStrandsAre) {
  const Strands s = tuft(20000, 6, .4, false);
  Body b;
  ASSERT_NO_FATAL_FAILURE(world().make(s, b));
  double area = 0, wide = 0;
  std::array<double, 3> colour{}, way{};
  for (U i = 0; i < s.rows(); ++i) {
    wide += s.widths[i];
    if ((i + 1) % s.each == 0) continue;
    D3 u;
    for (std::size_t c = 0; c < 3; ++c) u[c] = double(s.places[3 * (i + 1) + c]) - s.places[3 * i + c];
    const double size = std::sqrt(dot(u, u)), a = .5 * (double(s.widths[i]) + s.widths[i + 1]) * size;
    area += a;
    for (std::size_t c = 0; c < 3; ++c) way[c] += a * u[c] / size, colour[c] += a * s.colors[3 * i + c];
  }
  EXPECT_NEAR(b.head.width, wide / s.rows(), 1e-4 * wide / s.rows());
  EXPECT_EQ(b.head.strands, 20000u);
  EXPECT_EQ(b.head.each, 6u);
  EXPECT_EQ(b.head.active, b.list.size());
  EXPECT_EQ(b.head.groups[0], (b.list.size() + 63) / 64);
  const double face = double(b.head.cell) * b.head.cell / (double(b.head.per[0]) * b.head.per[1]);  // of a cell, across z
  U deep = 0;
  for (U level = 0; level < abi::kLevels; ++level) {
    double all = 0, tips = 0;
    each_cell(level, [&](std::array<U, 3> at) {
      for (int c = 0; c < 3; ++c) all += cell_at(b, 0, level, at, c);
      tips += cell_at(b, 3, level, at, 2);
      if (level == 0) deep += cell_at(b, 0, 0, at, 3) > 3;
    });
    const double each = std::pow(8., level) * face / b.head.per[2];
    EXPECT_NEAR(all * each, area, .004 * area) << "level " << level;
    EXPECT_NEAR(tips * each, way[2], .006 * std::abs(way[2])) << "level " << level;
  }
  // What is solid is a disc a metre across, from half a cell under its face to three and a half: two or three cells deep.
  const double disc = M_PI * .25 / face;
  EXPECT_GT(deep, 1.7 * disc);
  EXPECT_LT(deep, 3.2 * disc);
  // The list has what has strands in it or beside it, each cell once.
  std::vector<bool> asked(abi::kGrid * abi::kGrid * abi::kGrid);
  for (const U w : b.list) {
    const U at = (w & 255) + abi::kGrid * ((w >> 8 & 255) + abi::kGrid * (w >> 16 & 255));
    EXPECT_FALSE(asked[at]);
    asked[at] = true;
  }
  U missed = 0;
  each_cell(0, [&](std::array<U, 3> at) { missed += cell_at(b, 0, 0, at, 0) + cell_at(b, 0, 0, at, 1) + cell_at(b, 0, 0, at, 2) > 1e-3f && !asked[at[0] + abi::kGrid * (at[1] + abi::kGrid * at[2])]; });
  EXPECT_EQ(missed, 0u);
}

TEST_F(BodyOnTheGpu, WhatIsNearAPointIsWhatRaysMeetThere) {
  const Strands s = tuft(20000, 6, .4, false);
  Body b;
  ASSERT_NO_FATAL_FAILURE(world().make(s, b));
  const auto point = [&](U i) { return D3{s.places[3 * i], s.places[3 * i + 1], s.places[3 * i + 2]}; };
  const double most = 2. * b.head.cell;  // where cells are flat, less
  std::mt19937 rng(2);
  double off = 0, square = 0;
  U ways = 0, other = 0, asked = 0;
  for (int n = 0; n < 200; ++n) {
    const U i = U(rng() % s.rows()), k = i % s.each, root = i - k, own = root + std::min(k, s.each - 2);
    const D3 at = along(point(i), sub(point(k + 1 < s.each ? i + 1 : i - 1), point(i)), .02);
    std::vector<U> about;  // pieces that may be met
    for (U p = 0; p < s.rows(); ++p) {
      if ((p + 1) % s.each == 0 || (p + 1 >= own && p <= own + 1)) continue;
      const D3 a = sub(point(p), at), u = sub(point(p + 1), point(p));
      const double t = std::clamp(-dot(a, u) / dot(u, u), 0., 1.);
      const D3 c = along(a, u, t);
      if (dot(c, c) < (most + .002) * (most + .002)) about.push_back(p);
    }
    const auto open = [&](const D3& d) {
      const D3 cells{d[0] * b.head.per[0], d[1] * b.head.per[1], d[2] * b.head.per[2]};
      const double reach = most / std::sqrt(dot(cells, cells));
      if (d[2] < 0 && at[2] - reach * -d[2] < 0) return false;  // the ground is flat
      return std::ranges::none_of(about, [&](U p) {
        const D3 a = sub(point(p), at), u = sub(point(p + 1), point(p));
        const double uu = dot(u, u), ud = dot(u, d), au = dot(a, u), ad = dot(a, d), det = uu - ud * ud;
        if (det <= 1e-9 * uu) return false;
        const double t = (ud * ad - au) / det, r = t * ud + ad;
        if (t < 0 || t >= 1 || r <= 0 || r >= reach) return false;
        const D3 x = along(along(a, u, t), d, -r);
        const double w = .5 * (s.widths[p] + (double(s.widths[p + 1]) - s.widths[p]) * t);
        return dot(x, x) < w * w;
      });
    };
    for (U j = 0; j < 64; ++j) other += open(way_of(j, 64)) != bool(b.near[i].open[j >> 5] >> (j & 31) & 1), ++asked;
    // The smooth form, over a cone of ways about each of twelve.
    const auto byte = [&](int q) { return double(std::int8_t(b.near[i].lets >> (8 * q))) * 8 / 127; };
    for (U j = 0; j < 12; ++j) {
      const D3 to = way_of(j, 12);
      double real = 0, said = 0;
      for (int q = 0; q < 24; ++q) {
        std::normal_distribution<double> g(0, .35);
        D3 d{to[0] + g(rng), to[1] + g(rng), to[2] + g(rng)};
        const double size = std::sqrt(dot(d, d));
        for (double& v : d) v /= size;
        real += open(d) / 24., said += std::exp(-std::exp(byte(3) - byte(0) * d[0] - byte(1) * d[1] - byte(2) * d[2])) / 24.;
      }
      off += said - real, square += (said - real) * (said - real), ++ways;
    }
  }
  RecordProperty("other", std::to_string(double(other) / asked)), RecordProperty("off", std::to_string(off / ways)), RecordProperty("rms", std::to_string(std::sqrt(square / ways)));
  EXPECT_LT(double(other) / asked, .003);
  EXPECT_LT(std::abs(off / ways), .02);
  EXPECT_LT(std::sqrt(square / ways), .16);
}

TEST_F(BodyOnTheGpu, NoLightIsLostOrMade) {
  // White strands on white ground, and a light of 1 over 4 pi from all round: wherever it is asked for, all that comes there is 1.
  const Strands s = tuft(20000, 6, .4, true);
  Body b;
  ASSERT_NO_FATAL_FAILURE(world().make(s, b));
  ASSERT_EQ(b.answers.size(), b.list.size() * abi::kWays);
  double sum = 0, square = 0, round = 0;
  for (std::size_t i = 0; i < b.list.size(); ++i) {
    double all = 0;
    for (U k = 0; k < abi::kWays; ++k) {
      const Answer& x = b.answers[i * abi::kWays + k];
      const double come = half(std::uint16_t(x.a)) * (x.c >> 16 & 255) / 255;
      round += come / abi::kWays, all += (come + (x.c & 255) / 255.) / abi::kWays;
    }
    sum += all, square += all * all;
  }
  const double n = double(b.list.size()), mean = sum / n, rms = std::sqrt(std::max(square / n - mean * mean, 0.));
  RecordProperty("mean", std::to_string(mean)), RecordProperty("rms", std::to_string(rms)), RecordProperty("round", std::to_string(round / n));
  EXPECT_NEAR(mean, 1, .04);
  EXPECT_LT(rms, .08);
  EXPECT_GT(round / n, .3) << "most of it comes from strand to strand";
}

TEST_F(BodyOnTheGpu, TheSameStrandsGiveTheSameBytes) {
  if (world().dev->facts().executor != gpu::Executor::Hardware) GTEST_SKIP() << "two bodies: a quarter of an hour on a processor";
  const Strands s = tuft(6000, 5, .002, false);  // thin ground
  Body a, b;
  ASSERT_NO_FATAL_FAILURE(world().make(s, a));
  ASSERT_NO_FATAL_FAILURE(world().make(s, b));
  EXPECT_EQ(std::memcmp(&a.head, &b.head, sizeof a.head), 0);
  EXPECT_EQ(a.list, b.list);
  EXPECT_EQ(a.look, b.look);
  ASSERT_EQ(a.near.size(), b.near.size());
  ASSERT_EQ(a.answers.size(), b.answers.size());
  EXPECT_EQ(std::memcmp(a.near.data(), b.near.data(), a.near.size() * sizeof a.near[0]), 0);
  EXPECT_EQ(std::memcmp(a.answers.data(), b.answers.data(), a.answers.size() * sizeof a.answers[0]), 0);
  U other = 0;
  each_cell(0, [&](std::array<U, 3> at) { other += cell_at(a, 0, 0, at, 3) != cell_at(b, 0, 0, at, 3); });
  EXPECT_EQ(other, 0u);
}

TEST_F(BodyOnTheGpu, StrandsThatGrowFromNothingHaveNothingSolid) {
  Strands s = tuft(3000, 4, .4, true);
  s.ground.clear(), s.colors.clear(), s.base = {.8f, .5f, .3f};
  Body b;
  ASSERT_NO_FATAL_FAILURE(world().make(s, b));
  EXPECT_GT(b.head.active, 0u);
  U solid = 0;
  each_cell(0, [&](std::array<U, 3> at) { solid += cell_at(b, 0, 0, at, 3) != 0; });
  EXPECT_EQ(solid, 0u);
  for (const Answer& x : b.answers) ASSERT_LT(half(std::uint16_t(x.a)), 10.f);
}
}  // namespace
}  // namespace palladion::render::strands::testing
