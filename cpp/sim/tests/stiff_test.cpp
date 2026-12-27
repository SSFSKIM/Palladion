// What a stiff body's shape is taken to be: its weight, its main axes, and the balls, rods and rings on its skin.
#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <numbers>

#include "../src/stiff/solid.h"
#include "turned.h"

namespace palladion::sim::stiff {
namespace {

using testing::turned;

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

// A stool: what its pieces share is inside, and a hollow is not.
TEST(Solid, PiecesAreOneAndHollowsAreEmpty) {
  StiffShape s = block(.2, .2, .02, 0);
  for (const double x : {-.15, .15}) {
    const StiffShape leg = turned({{0, -.4}, {.02, -.4}, {.02, 0}, {0, 0}}, 24, {3 + x, 0, 0});
    const std::uint32_t n = std::uint32_t(s.points.size());
    s.points.insert(s.points.end(), leg.points.begin(), leg.points.end());
    for (const auto& f : leg.faces) s.faces.push_back({f[0] + n, f[1] + n, f[2] + n});
  }
  const Solid q = solid_of(s);
  const auto at = [&](double x, double y, double z) {  // what the grid says at a corner of its own nearest to there
    const std::array<double, 3> d{x - q.middle[0], y - q.middle[1], z - q.middle[2]};
    std::array<std::uint32_t, 3> c{};
    for (std::size_t k = 0; k < 3; ++k) c[k] = std::uint32_t(std::lround((q.axes[k][0] * d[0] + q.axes[k][1] * d[1] + q.axes[k][2] * d[2] - q.far.low[k]) / (8 * q.far.cell)));
    const auto& n = q.far.across;
    return q.far.coarse[c[0] + (n[0] + 1) * (c[1] + (n[1] + 1) * c[2])];
  };
  EXPECT_GT(at(3, 0, -.25), 0) << "between the legs";
  for (const Part& p : q.parts) EXPECT_GT(p.r, 0);
  EXPECT_NEAR(q.middle[2], -.027, 1e-3);
  StiffShape shell = block(.1, .1, .1, 0);
  StiffShape in = block(.09, .09, .09, 0);
  for (auto& f : in.faces) std::swap(f[1], f[2]);
  for (const auto& p : in.points) shell.points.push_back(p);
  for (const auto& f : in.faces) shell.faces.push_back({f[0] + 8, f[1] + 8, f[2] + 8});
  const Solid h = solid_of(shell);
  EXPECT_NEAR(h.volume, .008 - .005832, 1e-6);
  EXPECT_LT(h.soft, .0046f) << "as its wall is thin";
}

// A hollow block a metre long whose walls are 4 mm thick: a grid sees them all the same.
TEST(Solid, AThinWallIsThere) {
  StiffShape s;
  s.kind = StiffShape::Kind::Mesh;
  const std::array<float, 3> half{.5f, .4f, .385f};
  for (int in = 0; in < 2; ++in) {
    const std::uint32_t from = std::uint32_t(s.points.size());
    for (int k = 0; k < 8; ++k) {
      std::array<float, 3> p;
      for (std::size_t a = 0; a < 3; ++a) p[a] = (k >> a & 1 ? 1.f : -1.f) * (half[a] - (in ? .004f : 0.f));
      s.points.push_back(p);
    }
    constexpr std::uint32_t kFaces[12][3]{{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4}, {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
    for (const auto& f : kFaces) s.faces.push_back({from + f[0], from + f[in ? 2 : 1], from + f[in ? 1 : 2]});
  }
  const Solid q = solid_of(s);
  // Along each of the main axes through the middle, how deep the far says the wall is at most.
  for (std::size_t a = 0; a < 3; ++a) {
    float most = 1;
    for (int i = 0; i < 4000; ++i) {
      std::array<double, 3> at{};
      at[a] = double(q.low[a]) + (double(q.high[a]) - q.low[a]) * (.98 + .02 * i / 4000);
      const auto& g = q.far;
      std::array<std::uint32_t, 3> b, c;
      std::array<double, 3> f;
      for (std::size_t k = 0; k < 3; ++k) {
        const double x = (at[k] - g.low[k]) / g.cell;
        b[k] = std::min(std::uint32_t(x) / 8, g.across[k] - 1), f[k] = x - 8. * b[k], c[k] = std::min(std::uint32_t(f[k]), 7u), f[k] -= c[k];
      }
      const std::uint32_t t = g.table[b[0] + g.across[0] * (b[1] + g.across[1] * b[2])];
      if (t == ~0u) continue;
      double d = 0;
      for (int k = 0; k < 8; ++k)
        d += g.fine[729 * t + c[0] + (k & 1) + 9 * (c[1] + (k >> 1 & 1) + 9 * (c[2] + (k >> 2 & 1)))] * (k & 1 ? f[0] : 1 - f[0]) * (k & 2 ? f[1] : 1 - f[1]) * (k & 4 ? f[2] : 1 - f[2]);
      most = std::min(most, float(d));
    }
    EXPECT_LT(most, -5e-4f) << a;
  }
}

TEST(Solid, NoEdgeOfACrookedThingReachesOutOfIt) {
  // A slab whose long sides go in waves, gently enough that no corner of them ends an edge.
  StiffShape s;
  s.kind = StiffShape::Kind::Mesh;
  constexpr std::uint32_t kAlong = 48;
  for (std::uint32_t i = 0; i <= kAlong; ++i) {
    const double x = double(i) / kAlong, y = .04 * std::sin(4 * std::numbers::pi * x);
    for (const double b : {-.12, .12})
      for (const double z : {-.08, .08}) s.points.push_back({float(x), float(y + b), float(z)});
  }
  const auto four = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) { s.faces.push_back({a, b, c}), s.faces.push_back({a, c, d}); };
  for (std::uint32_t i = 0; i < kAlong; ++i) {
    const std::uint32_t p = 4 * i, q = p + 4;
    four(p, p + 2, q + 2, q), four(p + 1, q + 1, q + 3, p + 3), four(p, q, q + 1, p + 1), four(p + 2, p + 3, q + 3, q + 2);
  }
  const std::uint32_t e = 4 * kAlong;
  four(0, 1, 3, 2), four(e, e + 2, e + 3, e + 1);
  const Solid solid = solid_of(s);
  const auto far = stiff_far(s);
  EXPECT_NEAR(solid.volume, .24 * .16, 1e-5);
  for (const Part& p : solid.parts)
    for (int k = 0; k <= 8; ++k) {
      std::array<double, 3> at{};
      for (std::size_t a = 0; a < 3; ++a)
        for (std::size_t j = 0; j < 3; ++j) at[j] += solid.axes[a][j] * (p.c[a] + p.u[a] * k / 8.);
      for (std::size_t j = 0; j < 3; ++j) at[j] += solid.middle[j];
      EXPECT_LT(far(at) + p.r, .75 * solid.soft) << at[0] << " " << at[1] << " " << at[2];
    }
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
