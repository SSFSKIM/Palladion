// The cells that what gives off light is summed up in, as the oracle makes them (testing/cells.h): that nothing is lost or
// counted twice on the way, that they stay with the body, and what their maps say of light that gets out.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <random>

#include "cells.h"
#include "palladion/ir/glow.h"

namespace palladion::render::glow::testing {
namespace {

using U = std::uint32_t;
using D3 = std::array<double, 3>;

double area(const std::array<V, 3>& t) {
  const auto d = [&](std::size_t k, std::size_t c) { return double(t[k][c]) - t[0][c]; };
  return std::hypot(d(1, 1) * d(2, 2) - d(1, 2) * d(2, 1), d(1, 2) * d(2, 0) - d(1, 0) * d(2, 2), d(1, 0) * d(2, 1) - d(1, 1) * d(2, 0)) / 2;
}
std::array<V, 3> corners(const abi::Piece& p) {
  std::array<V, 3> out;
  for (std::size_t k = 0; k < 3; ++k) std::copy_n(p.corner[k], 3, out[k].begin());
  return out;
}

/// A ball of triangles.
std::vector<Triangle> ball(V at, float radius, int rings, V light = {1, 1, 1}, U body = 0) {
  std::vector<Triangle> out;
  const auto place = [&](int i, int j) {
    const float a = std::numbers::pi_v<float> * float(i) / float(rings), b = std::numbers::pi_v<float> * float(j) / float(rings);
    return V{at[0] + radius * std::sin(a) * std::cos(b), at[1] + radius * std::sin(a) * std::sin(b), at[2] + radius * std::cos(a)};
  };
  for (int i = 0; i < rings; ++i)
    for (int j = 0; j < 2 * rings; ++j) {
      if (i > 0) out.push_back({{place(i, j), place(i + 1, j), place(i, j + 1)}, light, body});
      if (i + 1 < rings) out.push_back({{place(i, j + 1), place(i + 1, j), place(i + 1, j + 1)}, light, body});
    }
  return out;
}
/// A sheet that faces up, of two triangles.
std::vector<Triangle> sheet(float x0, float y0, float x1, float y1, float z, bool both = false) {
  const V a{x0, y0, z}, b{x1, y0, z}, c{x1, y1, z}, d{x0, y1, z};
  return {{{a, b, c}, {1, 1, 1}, 0, both}, {{a, c, d}, {1, 1, 1}, 0, both}};
}

TEST(GlowCut, ThePiecesAreTheTriangle) {
  std::mt19937 random(3);
  std::uniform_real_distribution<float> any(-1, 1);
  for (int turn = 0; turn < 200; ++turn) {
    const float thin = turn % 3 ? 1.f : .01f;
    std::array<V, 3> t;
    for (V& p : t) p = {any(random), any(random) * thin, any(random) * thin};
    const float side = turn % 2 ? .125f : .5f;
    const ir::GlowCut cut(t[0], t[1], t[2], side);
    double sum = 0;
    U many = 0;
    V whole{};
    for (U row = 0; row < cut.rows; ++row)
      for (U k = 0; k < cut.pieces(row); ++k, ++many) {
        const auto p = cut.piece(row, k);
        sum += area(p);
        for (std::size_t c = 0; c < 3; ++c) EXPECT_LE(ir::GlowCut::length(p[c], p[(c + 1) % 3]), 2.001f * side);
        // As the triangle, seen from its front.
        for (std::size_t c = 0; c < 3; ++c) {
          const std::size_t i = (c + 1) % 3, j = (c + 2) % 3;
          whole[c] += (p[1][i] - p[0][i]) * (p[2][j] - p[0][j]) - (p[1][j] - p[0][j]) * (p[2][i] - p[0][i]);
        }
      }
    EXPECT_EQ(many, cut.pieces());
    EXPECT_NEAR(sum, area(t), 2e-5 * std::max(area(t), 1e-3));
    for (std::size_t c = 0; c < 3; ++c) {
      const std::size_t i = (c + 1) % 3, j = (c + 2) % 3;
      EXPECT_NEAR(whole[c], (t[1][i] - t[0][i]) * (t[2][j] - t[0][j]) - (t[1][j] - t[0][j]) * (t[2][i] - t[0][i]), 1e-4);
    }
  }
  // A long thin one is cut along alone.
  EXPECT_LE(ir::GlowCut({0, 0, 0}, {10, 0, 0}, {10, .01f, 0}, .1f).pieces(), 200u);
  // What is a whole number of sides long is cut into that many, whatever rounding makes of it.
  EXPECT_EQ(ir::GlowCut({0, 0, 0}, {.50000001f, 0, 0}, {.5f, .1f, 0}, .125f).rows, ir::GlowCut({0, 0, 0}, {.49999f, 0, 0}, {.5f, .1f, 0}, .125f).rows);
}

/// All that a number of the tree holds, found by walking down to its pieces.
void walk(const Glowing& g, U number, std::vector<U>& pieces) {
  const auto& h = g.tree.head;
  if (number < h.room) return walk(g, g.tree.pairs[number].left, pieces), walk(g, g.tree.pairs[number].right, pieces);
  if (number < 2 * h.room) {
    const auto& c = g.tree.cells[number - h.room];
    for (U k = 0; k < c.count; ++k) walk(g, g.tree.number_of_leaf(c.first + k), pieces);
    return;
  }
  const auto& l = g.tree.leaves[number - 2 * h.room];
  for (U k = 0; k < l.count; ++k) pieces.push_back(l.first + k);
}

void expect_whole(const Glowing& g) {
  const auto& h = g.tree.head;
  std::vector<U> all;
  walk(g, h.root, all);
  ASSERT_EQ(all.size(), h.items);
  for (U k = 0; k < h.items; ++k) ASSERT_EQ(all[k], k) << "in the order of their keys, each once";
  std::vector<U> numbers;
  for (U k = 0; k < h.pairs; ++k) numbers.push_back(k);
  for (U k = 0; k < h.cells; ++k) numbers.push_back(g.tree.number_of_cell(k));
  for (U k = 0; k < h.leaves; ++k) numbers.push_back(g.tree.number_of_leaf(k));
  for (const U n : numbers) {
    std::vector<U> of;
    walk(g, n, of);
    double weight = 0;
    D3 light{}, mid{};
    V low{1e30f, 1e30f, 1e30f}, high{-1e30f, -1e30f, -1e30f};
    for (const U k : of) {
      const abi::Piece& p = g.pieces[g.tree.order[k]];
      const auto c = corners(p);
      const double w = weight_of({p.light[0], p.light[1], p.light[2]}) * area(c);
      weight += w;
      for (std::size_t x = 0; x < 3; ++x) {
        light[x] += p.light[x] * area(c), mid[x] += w * (double(c[0][x]) + c[1][x] + c[2][x]) / 3;
        for (const V& q : c) low[x] = std::min(low[x], q[x]), high[x] = std::max(high[x], q[x]);
      }
    }
    const abi::Sum& s = g.sums[n];
    ASSERT_NEAR(s.weight, weight, 1e-4 * weight);
    for (std::size_t x = 0; x < 3; ++x) {
      ASSERT_NEAR(s.light[x], light[x], 1e-4 * weight * 3);
      ASSERT_NEAR(s.mid[x], mid[x] / weight, 1e-4);
      ASSERT_EQ(s.low[x], low[x]);
      ASSERT_EQ(s.high[x], high[x]);
    }
  }
}

TEST(GlowCells, EveryCellHoldsTheSumOfItsPieces) {
  std::vector<Triangle> t = ball({1, 1, 1}, .4f, 24);
  for (Triangle x : ball({3, 2, 1}, .1f, 12, {5, 1, 0}, 1)) t.push_back(x);
  const std::vector<abi::Body> bodies{resting(.0625f, 7, {0, 0, 0}), resting(.03125f, 9, {0, 0, 0}, 4)};
  const Glowing g = glowing(t, bodies, {}, {}, 1);
  EXPECT_GT(g.tree.head.pairs, 100u);
  EXPECT_EQ(g.tree.head.growth, 0u);
  expect_whole(g);
  // No cell is of two bodies, and of one no cell is wider than its side.
  for (U k = 0; k < g.tree.head.cells; ++k) {
    const auto& c = g.tree.cells[k];
    const abi::Sum& s = g.sums[g.tree.number_of_cell(k)];
    for (std::size_t x = 0; x < 3; ++x) EXPECT_LE(s.high[x] - s.low[x], 3 * bodies[c.body].side);
  }
}

TEST(GlowCells, WhereThereIsNoRoomTheCellsAreLargerAndHoldAll) {
  const std::vector<Triangle> t = ball({1, 1, 1}, .8f, 40);
  const std::vector<abi::Body> bodies{resting(.03125f, 8, {0, 0, 0})};
  const Glowing g = glowing(t, bodies, {}, {.cells = 200, .leaves = 1000}, 1);
  EXPECT_GT(g.tree.head.growth, 1u);
  EXPECT_LE(g.tree.head.cells, 200u);
  expect_whole(g);
  const Glowing one = glowing(std::span(t).first(1), std::vector{resting(4, 2, {0, 0, 0})}, {}, {}, 1);
  EXPECT_EQ(one.tree.head.root, one.tree.number_of_cell(0)) << "a cell alone is the root";
  EXPECT_EQ(glowing({}, bodies, {}).tree.head.root, ~0u);
}

TEST(GlowCells, ABodyThatMovesKeepsItsCells) {
  const std::vector<Triangle> t = ball({1, 1, 1}, .4f, 24);
  const abi::Body still = resting(.0625f, 6, {0, 0, 0});
  abi::Body moved = still;
  const float c = std::cos(.7f), s = std::sin(.7f);
  const std::array<float, 12> place{c, -s, 0, 5, s, c, 0, -3, 0, 0, 1, .25f};
  std::ranges::copy(place, moved.place);
  const Glowing a = glowing(t, std::vector{still}, {}, {}, 1), b = glowing(t, std::vector{moved}, {}, {}, 1);
  EXPECT_EQ(a.tree.order, b.tree.order);
  ASSERT_EQ(a.tree.head.cells, b.tree.head.cells);
  for (U k = 0; k < a.tree.head.cells; ++k) {
    EXPECT_EQ(a.tree.cells[k].name, b.tree.cells[k].name);
    const U n = a.tree.number_of_cell(k);
    EXPECT_NEAR(a.sums[n].weight, b.sums[n].weight, 1e-5 * a.sums[n].weight + 1e-9);
    EXPECT_NEAR(a.sums[n].mid[2] + .25f, b.sums[n].mid[2], 1e-5);
  }
}

TEST(GlowMaps, ASheetSendsByTheCosineAndOnlyForwards) {
  const std::vector<abi::Body> bodies{resting(.25f, 4, {0, 0, 0})};
  const Glowing g = glowing(sheet(0, 0, 1, 1, .1f), bodies, {});
  const U root = g.tree.head.root, map = root < g.tree.head.room ? g.tree.head.cells + root : 0;
  for (U d = 0; d < kDirections; ++d) {
    const V way = way_of(d);
    EXPECT_NEAR(g.maps.sends[map * kDirections + d][0], std::max(way[2], 0.f), 1e-4) << d;
    EXPECT_EQ(g.maps.sends[map * kDirections + d][3], 0) << "a flat sheet hides nothing of itself";
  }
  const Glowing two = glowing(sheet(0, 0, 1, 1, .1f, true), bodies, {});
  const U of = two.tree.head.root < two.tree.head.room ? two.tree.head.cells + two.tree.head.root : 0;
  for (U d = 0; d < kDirections; ++d) EXPECT_NEAR(two.maps.sends[of * kDirections + d][0], std::fabs(way_of(d)[2]), 1e-4) << "from both sides";
}

TEST(GlowMaps, WhatLiesAgainstItTakesLightAndWhatItHidesOfItselfIsToldApart) {
  const std::vector<abi::Body> bodies{resting(.25f, 4, {0, 0, 0})};
  const auto up = [](const Glowing& g) {  // of all of it, straight up
    const U map = g.tree.head.root < g.tree.head.room ? g.tree.head.cells + g.tree.head.root : 0;
    U best = 0;
    for (U d = 0; d < kDirections; ++d)
      if (way_of(d)[2] > way_of(best)[2]) best = d;
    return std::pair{g.maps.sends[map * kDirections + best], g.maps.hidden[map * kDirections + best]};
  };
  const auto lamp = sheet(0, 0, 1, 1, .1f);
  const std::array<V, 3> a{V{-1, -1, .15f}, V{3, -1, .15f}, V{-1, 3, .15f}};
  EXPECT_EQ(up(glowing(lamp, bodies, std::vector{a})).first[0], 0) << "a lid 5 cm over it: nothing gets out";
  std::array<V, 3> high = a;
  for (V& p : high) p[2] = 1;
  EXPECT_GT(up(glowing(lamp, bodies, std::vector{high})).first[0], .9f) << "one further off is the picture's to ask about";
  // Its own upper sheet hides the lower one, which is told with how far off it is.
  auto both = lamp;
  for (const Triangle& t : sheet(-1, -1, 2, 2, .6f)) both.push_back(t);
  for (Triangle& t : both)
    if (t.corner[0][2] > .5f) t.light = {0, 0, 0}, t.light[2] = 1e-6f;
  const auto [sends, hidden] = up(glowing(both, std::vector{resting(.25f, 5, {-1, -1, 0})}, {}));
  EXPECT_LT(sends[0], .01f);
  EXPECT_GT(sends[3], .85f);
  EXPECT_NEAR(hidden / sends[3], .5f, .06f);
  // Further off than four of its cells' sides the rays of the picture find it.
  EXPECT_GT(up(glowing(both, std::vector{resting(.0625f, 7, {-1, -1, 0})}, {})).first[0], .9f);
}

TEST(GlowMaps, TheRunningSumsLeadToPlacesOnTheBody) {
  const std::vector<abi::Body> bodies{resting(.0625f, 6, {0, 0, 0})};
  const Glowing g = glowing(ball({1, 1, 1}, .4f, 24), bodies, {});
  for (U d = 0; d < kDirections; ++d) {
    const std::size_t row = std::size_t(d) * (g.tree.head.cells + 1);
    for (U c = 0; c < g.tree.head.cells; ++c) ASSERT_LE(g.maps.running[row + c], g.maps.running[row + c + 1]);
    EXPECT_GT(g.maps.running[row + g.tree.head.cells], 0);
  }
  for (std::size_t k = 0; k < g.maps.kept.size(); ++k)
    for (U j = 0; j < g.maps.many[k]; ++j) {
      const V& p = g.maps.kept[k][j];
      EXPECT_NEAR(std::hypot(p[0] - 1, p[1] - 1, p[2] - 1), .4, .006);
    }
}

}  // namespace
}  // namespace palladion::render::glow::testing
