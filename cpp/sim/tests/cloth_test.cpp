// How a cloth's and a body's points are cut into tiles, and what is refused: without a card.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <string>

#include "../src/cloth/tiles.h"
#include "flag.h"

namespace palladion::sim::cloth {
namespace {

using F3 = std::array<std::uint32_t, 3>;

// Every face and every edge is some tile's, once, and no tile has more than a group's memory holds. How many a rim has at the most.
std::uint32_t whole(const Tiles& t, std::uint32_t most, std::vector<F3> faces) {
  std::vector<F3> found;
  std::vector<std::array<std::uint32_t, 2>> edges, want;
  std::uint32_t widest = 0;
  for (const Tile& q : t.tiles) {
    EXPECT_LE(q.own, 64u);
    EXPECT_LE(q.own + q.rim, most);
    EXPECT_LE(q.otris, kMostTouching);
    EXPECT_LE(q.oedges, kMostTouching);
    widest = std::max(widest, q.rim);
    const auto at = [&](std::uint32_t k) {
      EXPECT_LT(k, q.own + q.rim);
      return k < q.own ? q.own0 + k : t.rim[q.rim0 + k - q.own];
    };
    for (std::uint32_t i = 0; i < q.otris; ++i) {
      const std::uint32_t e = t.otri[q.otri0 + i];
      found.push_back({at(e & 255), at(e >> 8 & 255), at(e >> 16 & 255)});
    }
    for (std::uint32_t i = 0; i < q.oedges; ++i) {
      const std::uint32_t e = t.oedge[q.oedge0 + i], a = at(e & 255), b = at(e >> 8);
      edges.push_back({std::min(a, b), std::max(a, b)});
    }
  }
  for (const F3& f : faces)
    for (std::size_t k = 0; k < 3; ++k) want.push_back({std::min(f[k], f[(k + 1) % 3]), std::max(f[k], f[(k + 1) % 3])});
  std::ranges::sort(want), want.erase(std::ranges::unique(want).begin(), want.end());
  std::ranges::sort(edges), std::ranges::sort(found), std::ranges::sort(faces);
  EXPECT_TRUE(found == faces);
  EXPECT_TRUE(edges == want);
  return widest;
}
std::vector<F3> placed(const ClothBody& b, const BodyTiles& t, std::uint32_t base) {
  std::vector<std::uint32_t> place(b.points.size(), ~0u);
  for (std::size_t i = 0; i < t.points.size(); ++i)
    if (t.points[i] != ~0u) place[t.points[i]] = base + std::uint32_t(i);
  std::vector<F3> out;
  for (const F3& f : b.faces) out.push_back({place[f[0]], place[f[1]], place[f[2]]});
  return out;
}

TEST(ClothTiles, ATileOfFewPointsMayHaveManyRoundIt) {
  const Cloth c = testing::fan();
  const Tiles t = tiles_of(c.mesh.points, c.mesh.faces, edges_of(c.mesh.faces));
  EXPECT_EQ(t.tiles.back().own, 1u);
  EXPECT_GT(whole(t, kMostPoints, c.mesh.faces), 192u);
}

TEST(ClothTiles, ABodysTilesHoldWhateverStandsInWhateverOrder) {
  const std::uint32_t widest = [&] {
    const ClothBody b = testing::blades();
    const BodyTiles t = body_tiles(b, 128);
    return whole(t.tiles, kMostTouching, placed(b, t, 128));
  }();
  EXPECT_GT(widest, 192u);
  std::mt19937 any(7);
  const auto number = [&](std::uint32_t n) { return std::uint32_t(any() % n); };
  for (int round = 0; round < 30; ++round) {
    ClothBody b;
    const std::uint32_t points = 40 + number(900), faces = points / 3 + number(4 * points);
    for (std::uint32_t v = 0; v < points; ++v) b.points.push_back({float(number(1000)) * .001f, float(number(1000)) * .001f, float(number(1000)) * .0002f});
    std::set<F3> had;
    for (std::uint32_t f = 0; f < faces; ++f) {
      F3 q{number(points), number(points), number(points)};  // from anywhere to anywhere, and a few points with very many
      if (round % 3 == 0 && number(4) == 0) q[0] = number(3);
      if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2]) continue;
      F3 name = q;
      std::ranges::sort(name);
      if (had.insert(name).second) b.faces.push_back(q);
    }
    const BodyTiles t = body_tiles(b, 64);
    whole(t.tiles, kMostTouching, placed(b, t, 64));
  }
}

std::string refused(Cloth c) {
  try {
    cloth_plan(std::move(c), [](std::uint32_t n) { return testing::windy(n); });
  } catch (const std::runtime_error& e) {
    return e.what();
  }
  return "";
}
TEST(ClothPlan, WhatWouldTakeStepsWithoutEndIsRefused) {
  Cloth c = testing::flag(2, 2, .04, 1);
  EXPECT_EQ(refused(c), "");
  c.fabric.stretch_warp = 1e12;
  EXPECT_NE(refused(c).find("very stiff to stretch (1e+12 N/m)"), std::string::npos) << refused(c);
  c = testing::flag(2, 2, .04, 1), c.fabric.bend_weft = 1e6;
  EXPECT_NE(refused(c).find("very stiff to bend (1e+06 N m)"), std::string::npos) << refused(c);
  c = testing::flag(2, 2, .04, 1), c.fabric.weight = 1e-30;
  EXPECT_NE(refused(c).find("100000 are the most"), std::string::npos) << refused(c);
  c = testing::flag(2, 2, .04, 1), c.fabric.shear = std::nan("");
  EXPECT_NE(refused(c), "");
}

// A named fabric's step is what its stretch asks for and not its bend, hems and all, at the spacing that a piece of a quarter of a
// metre or larger gets when nobody says: python/palladion/three_d/cloth.py.
TEST(ClothPlan, ANamedFabricsStepIsNotItsBends) {
  const std::map<std::string, Fabric> named{{"silk", {.055, 1200, 1200, 30, 3e-6, 3e-6}},     {"chiffon", {.035, 800, 800, 15, 1.2e-6, 1.2e-6}}, {"nylon", {.065, 2500, 2500, 120, 5e-6, 5e-6}},
                                            {"cotton", {.12, 1500, 1200, 60, 8e-6, 6e-6}},     {"linen", {.17, 2000, 1800, 90, 2.2e-5, 1.8e-5}},  {"wool", {.25, 1200, 1000, 60, 1.6e-5, 1.2e-5}},
                                            {"denim", {.4, 3000, 2500, 250, 9e-5, 6e-5}},      {"canvas", {.42, 4000, 3500, 400, 2.5e-4, 2e-4}},  {"leather", {.7, 5000, 5000, 1500, 6e-4, 6e-4}},
                                            {"rubber", {.9, 2000, 2000, 700, 2.2e-4, 2.2e-4}}, {"paper", {.08, 20000, 20000, 7000, 4e-4, 3e-4}}};
  for (const auto& [name, f] : named)
    for (const double spacing : {.0052, .01, .02})
      for (const float stiff : {1.f, 8.f}) {
        ClothMesh m = testing::sheet(3, 3, spacing);
        const float layers = stiff == 1 ? 1.f : 3.f;
        m.layers.assign(m.faces.size(), {layers, stiff});
        std::vector<double> mass(m.points, 0);
        for (std::size_t k = 0; k < m.faces.size(); ++k)
          for (const std::uint32_t v : m.faces[k]) mass[v] += f.weight * layers * area_of(m, k) / 3;
        const Edges e = edges_of(m.faces);
        const Wobble w = fastest_of(m, e, folds_of(m, e, f.bend_warp, f.bend_weft), mass, {.25 * f.stretch_warp, .25 * f.stretch_weft, .25 * f.shear});
        EXPECT_LT(w.across, w.along) << name << ", points " << spacing << " m apart, " << layers << " layers";
      }
}

// Two triangles have one hinge, which doesn't tell a bend along the warp from one along the weft.
TEST(ClothPlan, ASquareOfTwoTrianglesBends) {
  for (const double turn : {0., .3, .7854}) {
    ClothMesh m;
    m.points = 4, m.start = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}}, m.faces = {{0, 1, 2}, {0, 2, 3}};
    for (const F3& f : m.faces)
      for (const std::uint32_t v : f) m.pattern.push_back({std::cos(turn) * m.start[v][0] - std::sin(turn) * m.start[v][1], std::sin(turn) * m.start[v][0] + std::cos(turn) * m.start[v][1]});
    const auto folds = folds_of(m, edges_of(m.faces), 8e-6, 6e-6);
    ASSERT_EQ(folds.size(), 1u);
    for (const double w : folds[0]) EXPECT_TRUE(std::isfinite(w) && std::abs(w) < .1) << turn << " " << w;
    EXPECT_GT(std::abs(folds[0][0]), 1e-4);
  }
}

}  // namespace
}  // namespace palladion::sim::cloth
