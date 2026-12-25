#include "palladion/names/solids.h"

#include <gtest/gtest.h>

#include <cmath>
#include <random>

namespace palladion::names {
namespace {

/// A ball of `n` by 2n quads.
Solid ball(int n, double radius) {
  std::vector<float> p;
  std::vector<std::uint32_t> t;
  for (int i = 0; i <= n; ++i)
    for (int j = 0; j <= 2 * n; ++j) {
      const double a = M_PI * i / n, b = M_PI * j / n;
      for (const double x : {std::sin(a) * std::cos(b), std::sin(a) * std::sin(b), std::cos(a)}) p.push_back(float(radius * x));
    }
  const auto at = [&](int i, int j) { return std::uint32_t(i * (2 * n + 1) + j); };
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < 2 * n; ++j)
      for (const std::uint32_t k : {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j), at(i + 1, j + 1), at(i, j + 1)}) t.push_back(k);
  return Solid(p, t);
}

TEST(Solid, ABallHidesWhatIsBehindIt) {
  const Solid s = ball(24, 1);
  EXPECT_TRUE(s.meets({0, -5, 0}, {0, 5, 0}));
  EXPECT_FALSE(s.meets({0, -5, 0}, {0, -1.1, 0})) << "ends before it";
  EXPECT_TRUE(s.meets({0, 0, 0}, {.3, 3, .2})) << "from within";
  EXPECT_FALSE(s.meets({1.1, -5, 0}, {1.1, 5, 0}));
  EXPECT_FALSE(Solid().meets({0, -5, 0}, {0, 5, 0}));
}

TEST(Solid, TheTreeAnswersAsAllItsTriangles) {
  std::mt19937 random(7);
  const auto number = [&](double low, double high) { return low + (high - low) * double(random() % 100000) / 1e5; };
  std::vector<float> p;
  std::vector<std::uint32_t> t;
  std::vector<Solid> each;
  for (std::uint32_t k = 0; k < 400; ++k) {
    const double x = number(-2, 2), y = number(-2, 2), z = number(-2, 2);
    std::vector<float> one;
    for (int v = 0; v < 3; ++v)
      for (const double c : {x, y, z}) one.push_back(float(c + number(-.3, .3)));
    p.insert(p.end(), one.begin(), one.end());
    for (std::uint32_t v = 0; v < 3; ++v) t.push_back(3 * k + v);
    each.push_back(Solid(one, std::vector<std::uint32_t>{0, 1, 2}));
  }
  const Solid all(p, t);
  int met = 0;
  for (int n = 0; n < 2000; ++n) {
    const Vec3 a{number(-3, 3), number(-3, 3), number(-3, 3)}, b{number(-3, 3), number(-3, 3), number(-3, 3)};
    bool any = false;
    double first = 1;
    for (const Solid& s : each) any = any || s.meets(a, b), first = std::min(first, s.first(a, b));
    EXPECT_EQ(all.meets(a, b), any);
    EXPECT_EQ(all.first(a, b), first);
    met += any;
  }
  EXPECT_GT(met, 200);
  EXPECT_LT(met, 1800);
}

TEST(Solid, WhatWasTakenAwayHidesNothing) {
  const Solid s = ball(24, 1);
  const std::function<bool(const Vec3&)> near_half_gone = [](const Vec3& p) { return p[1] > 0; };
  EXPECT_FALSE(s.meets({0, -5, 0}, {0, .5, 0}, &near_half_gone));
  EXPECT_TRUE(s.meets({0, -5, 0}, {0, 5, 0}, &near_half_gone));
}

TEST(Solid, ATriangleThatIsNoneIsLeftOut) {
  const std::vector<float> p{0, 0, 0, 1, 0, 0, 0, 1, 0, NAN, 0, 0};
  EXPECT_TRUE(Solid(p, std::vector<std::uint32_t>{0, 1, 1, 0, 1, 3, 0, 1, 9}).empty());
  EXPECT_FALSE(Solid(p, std::vector<std::uint32_t>{0, 1, 2}).empty());
}

TEST(Solid, StrewnPointsLieOnItEvenly) {
  const Solid s = ball(24, 2);
  int upper = 0, left = 0;
  const auto points = s.strewn(1000);
  ASSERT_EQ(points.size(), 1000u);
  for (const Vec3& p : points) {
    EXPECT_NEAR(std::hypot(p[0], p[1], p[2]), 2, .03);
    upper += p[2] > 0, left += p[0] < 0;
  }
  EXPECT_NEAR(upper, 500, 25);
  EXPECT_NEAR(left, 500, 25);
  double high = 0;
  for (const Vec3& p : s.farthest()) high = std::max(high, p[2]);
  EXPECT_FLOAT_EQ(float(high), 2.f);
}

}  // namespace
}  // namespace palladion::names
