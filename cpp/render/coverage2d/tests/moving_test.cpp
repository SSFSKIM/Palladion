#include "palladion/render/coverage2d/moving.h"

#include <gtest/gtest.h>
#include <cmath>
#include <random>

#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d {
namespace {
constexpr uint32_t kOne = t0::kFixedOne;
constexpr C4 kWhite{kOne, kOne, kOne, kOne}, kBlack{0, 0, 0, kOne};

curve::Path polygon(std::span<const curve::Point> p) {
  curve::Path out;
  out.move_to(p[0]);
  for (size_t i = 1; i < p.size(); ++i) out.line_to(p[i]);
  return out.close();
}
MovingDraw between(std::span<const curve::Point> a, std::span<const curve::Point> b, C4 color = kBlack, bool even_odd = false) {
  auto d = moving_draw(polygon(a), {}, polygon(b), {}, .05f);
  d.color = color, d.even_odd = even_odd;
  return d;
}
std::vector<MovingPiece> sweeping(const MovingDraw& d, int x, int y) {
  std::vector<MovingPiece> out;
  for (const auto& p : d.pieces)
    if (sweeps(p, x, y)) out.push_back(p);
  return out;
}
std::vector<curve::Point> box(float l, float t, float r, float b) { return {{l, t}, {r, t}, {r, b}, {l, b}}; }

// What a kernel does, against the winding by all pieces: closed forms of any shape, which fold, turn over and cross themselves,
// slow and fast, with ends that pass a pixel on every side.
TEST(Moving, AWindingComesFromTheCornerAndThePiecesThatSweepThePixel) {
  std::mt19937 rng(7);
  uint64_t counted = 0, moved = 0;
  for (const float most : {0.f, .7f, 3.f, 12.f, 60.f})
    for (int form = 0; form < 60; ++form) {
      std::uniform_real_distribution<float> at(-6, 22), by(-most, most);
      std::vector<curve::Point> a(3 + rng() % 7), b;
      const bool grid = form % 3 == 0;  // ends at pixels' corners and borders
      for (auto& p : a) {
        p = {at(rng), at(rng)};
        if (grid) p = {std::round(p.x), std::round(p.y)};
        b.push_back({p.x + by(rng), p.y + by(rng)});
        if (grid) b.back() = {std::round(b.back().x), std::round(b.back().y)};
      }
      const auto d = between(a, b);
      for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
          const auto near = sweeping(d, x, y);
          const auto all = windings(d.pieces, x, y), few = windings(corner_winding(d.pieces, x, y), near, x, y);
          ASSERT_EQ(all, few) << most << " form " << form << " at " << x << ", " << y;
          counted += near.size() < d.pieces.size(), moved += near.size();
        }
    }
  EXPECT_GT(counted, 60000u);  // it left out some piece nearly everywhere
  EXPECT_GT(moved, 60000u);
}

TEST(Moving, AStepWithoutMovementIsTheStillPicture) {
  t0::ThreadPool pool(2);
  const std::vector<curve::Point> star{{3.3f, 2.1f}, {28.7f, 14.2f}, {2.2f, 17.9f}, {22.4f, 1.3f}, {17.1f, 29.6f}};
  const std::vector<MovingDraw> draws{between(star, star, {kOne / 3, 0, 0, kOne / 2}), between(box(4.5f, 9, 21, 25.25f), box(4.5f, 9, 21, 25.25f))};
  const auto got = moving_step(32, 32, draws, kWhite, 8, pool);
  EXPECT_EQ(std::ranges::count(got.timed, 1), 0);
  EXPECT_EQ(got.light, moving_step(32, 32, draws, kWhite, 2, pool).light);
  EXPECT_EQ(got.light[0], kWhite);
  EXPECT_EQ(got.light[32 * 15 + 10], (C4{0, 0, 0, kOne}));
}

// Of two drawings that share a border as it turns and bends, each place is in one.
TEST(Moving, ABorderThatTwoShareIsPartedBetweenThem) {
  const auto side = [](float turn, float bend, bool left) {
    curve::Path p;
    const curve::Point top{16 + turn, -4}, end{15 - turn, 36}, c1{16 + turn + bend, 9}, c2{15 - turn - bend, 22};
    if (left) p.move_to({-9, -4}).line_to(top).cubic_to(c1, c2, end).line_to({-9, 36}).close();
    else p.move_to({41, 36}).line_to(end).cubic_to(c2, c1, top).line_to({41, -4}).close();
    return p;
  };
  const auto l = moving_draw(side(-7, 5, true), {}, side(8, -6, true), {}, .05f), r = moving_draw(side(-7, 5, false), {}, side(8, -6, false), {}, .05f);
  int mixed = 0;
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 32; ++x) {
      const auto a = windings(l.pieces, x, y), b = windings(r.pieces, x, y);
      int in = 0;
      for (size_t k = 0; k < 64; ++k) ASSERT_EQ((a[k] != 0) + (b[k] != 0), 1) << x << ", " << y << " place " << k;
      for (const int n : a) in += n != 0;
      mixed += in > 0 && in < 64;
    }
  EXPECT_GT(mixed, 150);
}

// A bar that crosses many pixels in a step: each shows the share of the step for which the bar was on it, as light. What is
// mixed at once is mixed as an edge is, which is darker: the fewer times, the more.
TEST(Moving, WhatPassesIsMixedAsLight) {
  t0::ThreadPool pool(1);
  const std::vector<MovingDraw> draws{between(box(-10, -2, -4, 10), box(22, -2, 28, 10))};  // 6 px wide, 32 px a step
  const auto light = [&](int mixings) {
    const auto got = moving_step(16, 8, draws, kWhite, mixings, pool);
    double mean = 0;
    for (int x = 2; x < 14; ++x) mean += double(got.light[size_t(4 * 16 + x)][0]) / kOne / 12;
    return mean;
  };
  EXPECT_NEAR(light(64), 1 - 6. / 32, .005);
  EXPECT_NEAR(light(8), 1 - 6. / 32, .06);
  EXPECT_GT(light(8), light(4));
  EXPECT_LT(light(1), .7);
}

// The middle is what a step without movement shows, and only the pixels that a border crosses fast enough have times.
TEST(Moving, WhatIsSlowIsAsAtTheMiddle) {
  t0::ThreadPool pool(1);
  const std::vector<MovingDraw> slow{between(box(4, 4, 12, 12), box(4.4f, 4, 12.4f, 12))}, middle{between(box(4.2f, 4, 12.2f, 12), box(4.2f, 4, 12.2f, 12))};
  const auto a = moving_step(16, 16, slow, kWhite, 8, pool), b = moving_step(16, 16, middle, kWhite, 8, pool);
  EXPECT_EQ(a.light, b.light);
  const std::vector<MovingDraw> fast{between(box(4, 4, 12, 12), box(5, 4, 13, 12))};
  const auto c = moving_step(16, 16, fast, kWhite, 8, pool);
  EXPECT_EQ(c.timed[16 * 8 + 4], 1);
  EXPECT_EQ(c.timed[16 * 8 + 8], 0);
  EXPECT_EQ(c.timed[16 * 3 + 8], 0);  // along itself
}

TEST(Moving, ShapesOfDifferentVerbsAreRefused) {
  curve::Path a, b;
  a.move_to({0, 0}).line_to({1, 0}).line_to({1, 1});
  b.move_to({0, 0}).line_to({1, 0}).quad_to({1, 1}, {0, 1});
  EXPECT_THROW(moving_draw(a, {}, b, {}, .05f), std::invalid_argument);
}
}  // namespace
}  // namespace palladion::render::coverage2d
