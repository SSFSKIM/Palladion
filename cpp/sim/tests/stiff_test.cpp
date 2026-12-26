// What a stiff body's shape is taken to be: its weight, its main axes, and the balls, rods and rings on its skin.
#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <numbers>

#include "../src/stiff/solid.h"

namespace palladion::sim::stiff {
namespace {

/// A closed line in (r, z), counterclockwise, turned round z.
StiffShape turned(const std::vector<std::array<double, 2>>& line, int sides, std::array<double, 3> at = {}) {
  StiffShape s;
  s.kind = StiffShape::Kind::Mesh;
  std::vector<std::vector<std::uint32_t>> ring;
  for (const auto& [r, z] : line) {
    ring.emplace_back();
    for (int j = 0; j < sides; ++j) {
      if (r == 0 && j) {
        ring.back().push_back(ring.back()[0]);
        continue;
      }
      const double a = 2 * std::numbers::pi * j / sides;
      ring.back().push_back(std::uint32_t(s.points.size()));
      s.points.push_back({float(at[0] + r * std::cos(a)), float(at[1] + r * std::sin(a)), float(at[2] + z)});
    }
  }
  for (std::size_t k = 0; k < line.size(); ++k) {
    const auto &p = ring[k], &q = ring[(k + 1) % line.size()];
    for (int j = 0; j < sides; ++j) {
      const int i = (j + 1) % sides;
      if (p[j] != p[i]) s.faces.push_back({p[j], p[i], q[j]});
      if (q[j] != q[i]) s.faces.push_back({p[i], q[i], q[j]});
    }
  }
  return s;
}
StiffShape block(double x, double y, double z, double turn) {
  StiffShape s;
  s.kind = StiffShape::Kind::Mesh;
  for (int i = 0; i < 8; ++i) {
    const double a = i & 1 ? x : -x, b = i & 2 ? y : -y;
    s.points.push_back({float(a * std::cos(turn) - b * std::sin(turn) + 3), float(a * std::sin(turn) + b * std::cos(turn)), float(i & 4 ? z : -z)});
  }
  s.faces = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4}, {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
  return s;
}

TEST(Solid, ABlockLiesAlongItsMainAxes) {
  const Solid s = solid_of(block(.1, .05, .03, .7));
  EXPECT_NEAR(s.volume, 8 * .1 * .05 * .03, 1e-8);
  EXPECT_NEAR(s.middle[0], 3, 1e-6);
  std::array<float, 3> half{s.high[0], s.high[1], s.high[2]};
  std::ranges::sort(half);
  EXPECT_NEAR(half[0], .03, 1e-6); EXPECT_NEAR(half[1], .05, 1e-6); EXPECT_NEAR(half[2], .1, 1e-6);
  std::size_t balls = 0, rods = 0;
  for (const Part& p : s.parts) {
    p.u == V3{} ? ++balls : ++rods;
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_LE(std::abs(p.c[k]) + p.r, s.high[k] * 1.002);
      EXPECT_LE(std::abs(p.c[k] + p.u[k]) + p.r, s.high[k] * 1.002);
    }
    EXPECT_NEAR(p.r, .004, 1e-5);
  }
  EXPECT_EQ(balls, 8u);
  EXPECT_EQ(rods, 4u * (4 + 2 + 2));
  double all = 0;
  for (const Part& p : s.parts) all += p.much;
  EXPECT_NEAR(all, 6, 1e-3);
  // The box that is told by its numbers is the same.
  StiffShape b;
  b.kind = StiffShape::Kind::Box, b.size = {.1f, .05f, .03f};
  const Solid t = solid_of(b);
  EXPECT_EQ(t.parts.size(), s.parts.size());
  std::array<double, 3> i = s.inertia, j = t.inertia;
  std::ranges::sort(i), std::ranges::sort(j);
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(i[k] / j[k], 1, 1e-4);
}

TEST(Solid, WhatIsRoundTouchesByRingsAndLargeBalls) {
  const auto of = [](const Solid& s) {
    std::array<std::size_t, 3> n{};  // balls, rods, arcs
    for (const Part& p : s.parts) ++n[p.bend > 0 ? 2 : p.u == V3{} ? 0 : 1];
    return n;
  };
  // A can: two rims, and its side by balls as large as it holds.
  const Solid can = solid_of(turned({{0, -.1}, {.04, -.1}, {.04, .1}, {0, .1}}, 48));
  EXPECT_EQ(of(can)[2], 16u); EXPECT_EQ(of(can)[1], 0u);
  EXPECT_GT(of(can)[0], 2u); EXPECT_LT(of(can)[0], 130u);
  for (const Part& p : can.parts) {
    if (p.bend > 0) EXPECT_NEAR(std::hypot(p.u[0], p.u[1], p.u[2]) + p.r, .04, 4e-4);
    else EXPECT_LE(p.r + std::hypot(p.c[0], p.c[1]), .0401);
  }
  // A ball that somebody made of faces is one ball.
  std::vector<std::array<double, 2>> line;
  for (int k = 0; k <= 24; ++k) line.push_back({k % 24 ? .05 * std::sin(std::numbers::pi * k / 24) : 0, -.05 * std::cos(std::numbers::pi * k / 24)});
  const Solid ball = solid_of(turned(line, 48, {1, 2, 3}));
  EXPECT_LT(ball.parts.size(), 4u);
  EXPECT_NEAR(ball.parts[0].r, .05, 5e-4);
  EXPECT_NEAR(ball.inertia[0] / ball.volume, .4 * .05 * .05, 1e-5);
  // A cup is thin: what touches is less than half as thick as its wall, and no rod lies where its inside meets its floor.
  const Solid cup = solid_of(turned({{0, 0}, {.05, 0}, {.06, .12}, {.055, .12}, {.0455, .005}, {0, .005}}, 48));
  EXPECT_GT(cup.soft, .0012f); EXPECT_LE(cup.soft, .0024f);
  EXPECT_EQ(of(cup)[2], 24u) << "the foot's rim, and the lip's two";
}

TEST(Solid, WhatHasNoInsideHasNoWeight) {
  StiffShape s = block(.1, .1, .1, 0);
  s.faces.pop_back();
  EXPECT_THROW((void)stiff_weight(s), std::runtime_error);
  s.faces.clear();
  EXPECT_THROW((void)stiff_weight(s), std::runtime_error);
}

}  // namespace
}  // namespace palladion::sim::stiff
