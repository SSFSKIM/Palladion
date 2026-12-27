// Cards at any angle, over, through and in rings about one another: the order that their pieces are put in, against the depths
// at the pixels themselves, in both of the shutter's views and between them.
#include "../src/card_order.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>

namespace palladion::render::view3d::card_order {
namespace {
constexpr U W = 640, H = 360;
double of(const std::array<double, 3>& d, double x, double y) { return d[0] * x + d[1] * y + d[2]; }

struct Lying {
  Depth depth;
  Outline at;
};
struct Scene {
  std::vector<std::array<Lying, 2>> lying;
  std::vector<U> upright, leaning;
  // Some cards go forward and back between the two views.
  double bow = 0;
  double extra(U c, double t) const { return c % 2 ? bow * std::min(.4375, .5 - std::fabs(t - .5)) : 0; }
  // Each rectangle slides from where the views at .25 and .75 have it. The unit square is its drawing.
  std::vector<Sweep> sweeps() const {
    std::vector<Sweep> out;
    for (const auto& [a, b] : lying) {
      auto& s = out.emplace_back();
      std::array<Back, 8> maps{};
      for (std::size_t k = 0; k < 8; ++k) {
        auto& m = maps[k];
        const double f = (double(k) + .5) / 4 - .5;
        for (std::size_t i = 0; i < 3; ++i) s.depth[k + 1][i] = std::lerp(a.depth[i], b.depth[i], f);
        s.depth[k + 1][2] += extra(U(out.size() - 1), (double(k) + .5) / 8);
        const double x = std::lerp(a.at[0][0], b.at[0][0], f), y = std::lerp(a.at[0][1], b.at[0][1], f);
        for (std::size_t axis = 0; axis < 2; ++axis) {
          const auto& p = a.at[axis ? 3 : 1];
          const double u = p[0] - a.at[0][0], v = p[1] - a.at[0][1], s2 = u * u + v * v;
          m[axis] = u / s2, m[3 + axis] = v / s2, m[6 + axis] = -(x * u + y * v) / s2;
        }
        m[8] = 1;
      }
      s.extend();
      s.at = swept({0, 0, 1, 1}, maps, W, H);
    }
    return out;
  }
};
Outline turned(double x, double y, double a, double b, double angle) {
  Outline out;
  for (const auto& [u, v] : {std::pair{-a, -b}, {a, -b}, {a, b}, {-a, b}}) out.push_back({x + u * std::cos(angle) - v * std::sin(angle), y + u * std::sin(angle) + v * std::cos(angle)});
  return out;
}
bool inside(const Outline& o, double x, double y) {
  if (o.empty()) return false;
  for (std::size_t i = 0; i < 4; ++i) {
    const auto &p = o[i], &q = o[(i + 1) % 4];
    if ((q[0] - p[0]) * (y - p[1]) - (q[1] - p[1]) * (x - p[0]) < 0) return false;
  }
  return true;
}
// Throughout the shutter, a pixel's cards by depth, and by the order of the pieces that are there.
void check(const Scene& s, const std::vector<Piece>& pieces, std::mt19937& rng, bool cut) {
  std::uniform_real_distribution<double> at(0, 1);
  std::size_t shared = 0, off = 0;
  for (int k = 0; k < 20000; ++k) {
    const double t = (k % 64 + .5) / 64, f = 2 * t - .5;
    const double x = at(rng) * W, y = at(rng) * H;
    std::vector<U> want, got;
    for (U c = 0; c < s.lying.size(); ++c) {
      const auto& [a, b] = s.lying[c];
      if (inside(a.at, x - f * (b.at[0][0] - a.at[0][0]), y - f * (b.at[0][1] - a.at[0][1]))) want.push_back(c);
    }
    const auto depth = [&](U c) { return std::lerp(of(s.lying[c][0].depth, x, y), of(s.lying[c][1].depth, x, y), f) + s.extra(c, t); };
    std::ranges::stable_sort(want, [&](U a, U b) { return depth(a) > depth(b); });
    bool near = false;  // so near one another that the two differ
    for (std::size_t i = 1; i < want.size(); ++i) near = near || depth(want[i - 1]) - depth(want[i]) < 1e-3;
    if (near || want.empty()) continue;
    for (const Piece& p : pieces) {
      bool there = std::ranges::find(want, p.card) != want.end();
      for (const auto& c : p.cuts) {
        double by = std::lerp(of(c.first, x, y), of(c.last, x, y), t);
        if (!c.moments.empty()) {
          const double step = t * 8 - .5;
          const auto j = std::size_t(std::clamp(step, 0., 6.));
          by = std::lerp(of(c.moments[j], x, y), of(c.moments[j + 1], x, y), step - double(j));
        }
        there = there && (by >= 0) == c.nearer;
      }
      if (there) got.push_back(p.card);
    }
    shared += want.size() > 1;
    ASSERT_EQ(got.size(), want.size()) << "a card is there once";
    off += got != want;
  }
  EXPECT_GT(shared, 300u);
  EXPECT_LE(off, cut ? shared / 500 : shared) << "slivers alone";
}

TEST(CardOrder, OverlapOnlyBetweenViews) {
  Scene s;
  s.lying.resize(2);
  for (std::size_t v = 0; v < 2; ++v) {
    s.lying[0][v] = Lying{{0, 0, .6}, turned(220, 180, 20, 180, 0)};
    s.lying[1][v] = Lying{{.0001, 0, .4}, turned(170 + 100 * double(v), 180, 20, 180, 0)};
  }
  const auto pieces = arrange(s.sweeps(), {0}, {1}, W, H, 32);
  ASSERT_EQ(pieces.size(), 2u);
  EXPECT_EQ(pieces.front().card, 0u);
}

TEST(CardOrder, TheLaterCardOwnsTheLineWhereTheyMeet) {
  std::vector<Sweep> pair(2);
  for (auto& card : pair) card.at = turned(320, 180, 320, 180, 0);
  pair[0].depth.fill({.001, 0, .5});
  pair[1].depth.fill({0, 0, .75});
  std::vector<U> here;
  for (const auto& p : arrange(pair, {1}, {0}, W, H, 32))
    if (std::ranges::all_of(p.cuts, [](const auto& cut) { return (of(cut.first, 250, 160) >= 0) == cut.nearer; })) here.push_back(p.card);
  EXPECT_EQ(here, (std::vector<U>{1, 0}));
}

TEST(CardOrder, CutsExchangePlacesBeforeTheFirstView) {
  Scene s;
  s.lying.resize(3);
  const auto all = turned(320, 180, 320, 180, 0);
  for (std::size_t v = 0; v < 2; ++v) {
    s.lying[0][v] = Lying{{0, 0, .5}, all};
    s.lying[1][v] = Lying{{-.001, 0, .65}, all};
    s.lying[2][v] = Lying{{-.002, 0, .81 + .1 * double(v)}, all};
  }
  std::mt19937 rng(17);
  check(s, arrange(s.sweeps(), {0}, {1, 2}, W, H, 32), rng, true);
}

// Which cards show at a moment of the sweep, where all lie over one another: the first of those that are there.
std::vector<U> shown(const std::vector<Piece>& pieces) {
  std::vector<U> out;
  for (std::size_t v = 1; v <= 8; ++v)
    for (const Piece& p : pieces)
      if (std::ranges::all_of(p.cuts, [&](const auto& c) {
            const double t = (double(v) - .5) / 8, by = c.moments.empty() ? std::lerp(of(c.first, 320, 180), of(c.last, 320, 180), t) : of(c.moments[v - 1], 320, 180);
            return (by >= 0) == c.nearer;
          })) {
        out.push_back(p.card);
        break;
      }
  return out;
}
std::vector<Sweep> stacked(const std::vector<std::function<double(std::size_t)>>& depths) {
  std::vector<Sweep> out;
  for (const auto& depth : depths) {
    auto& s = out.emplace_back();
    s.at = turned(320, 180, 320, 180, 0);
    for (std::size_t v = 0; v < 8; ++v) s.depth[v + 1] = {0, 0, depth(v)};
    s.extend();
  }
  return out;
}

// One that comes to lie on another is before it while it does if it is the later one, and else behind it.
TEST(CardOrder, ACardLandsOnAnother) {
  const auto rests = [](std::size_t) { return .5; };
  const auto lands = [](std::size_t v) { return .5 - .1 * double(4 - std::min<std::size_t>(v, 4)); };
  const auto leaves = [](std::size_t v) { return .5 + .1 * double(v < 4 ? 0 : v - 3); };
  using Is = std::vector<U>;
  EXPECT_EQ(shown(arrange(stacked({rests, lands}), {}, {1, 0}, W, H, 32)), (Is{0, 0, 0, 0, 1, 1, 1, 1})) << "from behind, onto an earlier one";
  EXPECT_EQ(shown(arrange(stacked({rests, lands}), {0}, {1}, W, H, 32)), (Is{0, 0, 0, 0, 1, 1, 1, 1})) << "one of them in the chain";
  EXPECT_EQ(shown(arrange(stacked({lands, rests}), {}, {1, 0}, W, H, 32)), (Is{1, 1, 1, 1, 1, 1, 1, 1})) << "from behind, onto a later one";
  EXPECT_EQ(shown(arrange(stacked({leaves, rests}), {}, {1, 0}, W, H, 32)), (Is{1, 1, 1, 1, 0, 0, 0, 0})) << "off a later one";
  EXPECT_EQ(shown(arrange(stacked({rests, leaves}), {}, {1, 0}, W, H, 32)), (Is{1, 1, 1, 1, 1, 1, 1, 1})) << "off an earlier one";
}

// One that goes through another so slowly that they are about one plane at the moments beside it changes places with it when it is there.
TEST(CardOrder, OneThatGoesThroughAnotherChangesPlacesWhereItIsThere) {
  const auto rests = [](std::size_t) { return 1.; };
  const auto comes = [](std::size_t v) { return 1 + 5e-5 * (double(v) - 3.5); };
  EXPECT_EQ(shown(arrange(stacked({rests, comes}), {}, {1, 0}, W, H, 32)), (std::vector<U>{0, 0, 0, 0, 1, 1, 1, 1}));
  EXPECT_EQ(shown(arrange(stacked({comes, rests}), {}, {1, 0}, W, H, 32)), (std::vector<U>{1, 1, 1, 1, 0, 0, 0, 0}));
}

// Many that turn their order round at once are cut there once each, and not again within each half.
TEST(CardOrder, ManyChangePlacesAtOnce) {
  std::vector<std::function<double(std::size_t)>> depths;
  std::vector<U> all;
  for (U c = 0; c < 10; ++c) depths.push_back([c](std::size_t v) { return .5 + .01 * (double(c) - 4.5) * (double(v) - 3.5); }), all.push_back(9 - c);
  const auto pieces = arrange(stacked(depths), {}, all, W, H, 1024);
  EXPECT_LE(pieces.size(), 20u);
  EXPECT_EQ(shown(pieces), (std::vector<U>{0, 0, 0, 0, 9, 9, 9, 9}));
}

TEST(CardOrder, IsThatOfTheDepthsWhereverCardsLie) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> u(-1, 1);
  for (int scene = 0; scene < 60; ++scene) {
    Scene s;
    const U n = 3 + U(scene % 20);
    if (scene % 8 == 4) s.bow = .55;
    for (U c = 0; c < n; ++c) {
      const bool leans = c % 3 || scene % 4 == 0;
      const double x = W * (.5 + .4 * u(rng)), y = H * (.5 + .4 * u(rng)), a = 60 + 100 * std::fabs(u(rng)), b = 40 + 80 * std::fabs(u(rng)), z = 2 + u(rng);
      const double gx = leans ? 4e-3 * u(rng) : 0, gy = leans ? 4e-3 * u(rng) : 0, turn = u(rng), goes = scene % 2 ? 20 * u(rng) : 0, nearer = scene % 2 && leans ? .3 * u(rng) : 0;
      for (std::size_t v = 0; v < 2; ++v) {
        const double cx = x + goes * double(v);
        s.lying.resize(n);
        s.lying[c][v] = Lying{{gx, gy, z + nearer * double(v) - gx * cx - gy * y}, turned(cx, y, a, b, turn)};
      }
      (leans ? s.leaning : s.upright).push_back(c);
    }
    std::ranges::sort(s.upright, [&](U a, U b) { return s.lying[a][0].depth[2] > s.lying[b][0].depth[2]; });
    const auto pieces = arrange(s.sweeps(), s.upright, s.leaning, W, H, 4096);
    SCOPED_TRACE(scene);
    ASSERT_NO_FATAL_FAILURE(check(s, pieces, rng, true));
    std::vector<U> up;
    for (const Piece& p : pieces) {
      EXPECT_LE(p.cuts.size(), 8u);
      if (p.leans) continue;
      up.push_back(p.card);
      EXPECT_TRUE(p.cuts.empty());
    }
    EXPECT_EQ(up, s.upright);
    ASSERT_NO_FATAL_FAILURE(check(s, arrange(s.sweeps(), s.upright, s.leaning, W, H, n), rng, false));  // whole, and none lost
  }
}

// A floor and what stands on it: the floor is cut by those that are parallel to the picture and cuts none of the others,
// which are before it.
TEST(CardOrder, WhatStandsOnAFloorIsNotCut) {
  Scene s;
  s.lying.resize(6);
  const Outline all{{-100, 150}, {W + 100., 150}, {W + 100., H + 50.}, {-100, H + 50.}};
  const std::array<double, 3> floor{0, .01, -1.};
  for (std::size_t v = 0; v < 2; ++v) s.lying[0][v] = Lying{floor, all};
  s.leaning.push_back(0);
  for (U c = 1; c < 6; ++c) {
    const double x = 100. * c, foot = 160 + 30. * c, z = of(floor, x, foot), gx = c % 2 ? 0 : 1e-4;
    for (std::size_t v = 0; v < 2; ++v) s.lying[c][v] = Lying{{gx, 0, z - gx * x}, {{x - 40, foot - 100}, {x + 40, foot - 100}, {x + 40, foot + .01}, {x - 40, foot + .01}}};
    (c % 2 ? s.upright : s.leaning).push_back(c);
  }
  std::ranges::reverse(s.upright);
  const auto pieces = arrange(s.sweeps(), s.upright, s.leaning, W, H, 1024);
  EXPECT_LE(pieces.size(), 6u + 3);
  for (const Piece& p : pieces) EXPECT_TRUE(p.card == 0 || p.cuts.empty()) << p.card;
}

// One that goes through a row of upright ones is cut at each, and each piece keeps the few cuts that bound it.
TEST(CardOrder, ASheetGoesThroughARowOfUprightCards) {
  Scene s;
  constexpr U kRow = 30;
  s.lying.resize(kRow + 1);
  const std::array<double, 3> sheet{1e-3, 2e-3, 0};
  std::mt19937 rng(3);
  for (std::size_t v = 0; v < 2; ++v) {
    s.lying[0][v] = Lying{sheet, turned(.5 * W, .5 * H, .5 * W, .5 * H, 0)};
    for (U c = 1; c <= kRow; ++c) {
      const double x = W * (c - .5) / kRow, y = .5 * H;
      s.lying[c][v] = Lying{{0, 0, of(sheet, x, y)}, turned(x, y, 30, 120, 0)};
    }
  }
  s.leaning.push_back(0);
  for (U c = kRow; c > 0; --c) s.upright.push_back(c);
  const auto pieces = arrange(s.sweeps(), s.upright, s.leaning, W, H, 1024);
  EXPECT_EQ(pieces.size(), 2 * kRow + 1);
  for (const Piece& p : pieces) EXPECT_LE(p.cuts.size(), 3u);
  ASSERT_NO_FATAL_FAILURE(check(s, pieces, rng, true));
}
}  // namespace
}  // namespace palladion::render::view3d::card_order
