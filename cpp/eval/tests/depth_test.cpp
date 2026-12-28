// A place's depth in a body of triangles, against closed forms and against each triangle asked in turn.
#include "palladion/eval/depth.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <random>

namespace palladion::eval {
namespace {

using Point = BodyDepth::Point;
using Triangle = BodyDepth::Triangle;

std::vector<Triangle> box(Point at, Point half, bool inwards = false) {
  std::vector<Triangle> out;
  for (int axis = 0; axis < 3; ++axis)
    for (int sign : {-1, 1}) {
      const auto corner = [&](int a, int b) {
        Point p;
        p[std::size_t(axis)] = sign, p[std::size_t((axis + 1) % 3)] = a, p[std::size_t((axis + 2) % 3)] = b;
        for (std::size_t c = 0; c < 3; ++c) p[c] = at[c] + p[c] * half[c];
        return p;
      };
      const Point a = corner(-1, -1), b = corner(1, -1), c = corner(1, 1), d = corner(-1, 1);
      const bool turned = (sign < 0) != inwards;
      out.push_back(turned ? Triangle{a, c, b} : Triangle{a, b, c});
      out.push_back(turned ? Triangle{a, d, c} : Triangle{a, c, d});
    }
  return out;
}

double in_box(Point p, Point at, Point half) {
  double most = -HUGE_VAL, out = 0;
  for (std::size_t c = 0; c < 3; ++c) {
    const double over = std::abs(p[c] - at[c]) - half[c];
    most = std::max(most, over), out += std::pow(std::max(over, 0.0), 2);
  }
  return -(std::sqrt(out) + std::min(most, 0.0));
}

/// A ball whose corners are drawn in and out by chance: closed, and not convex.
std::vector<Triangle> blob(int n) {
  std::mt19937 random(5);
  std::uniform_real_distribution<double> far(.5, 1.5);
  std::vector<Point> p{{0, 0, -1}, {0, 0, 1}};
  for (int i = 1; i < n; ++i)
    for (int j = 0; j < 2 * n; ++j) {
      const double a = std::numbers::pi * i / n, b = std::numbers::pi * j / n;
      const double r = far(random);
      p.push_back({r * std::sin(a) * std::cos(b), r * std::sin(a) * std::sin(b), -r * std::cos(a)});
    }
  const auto at = [&](int i, int j) { return p[i == 0 ? 0 : i == n ? 1 : std::size_t(2 + (i - 1) * 2 * n + j % (2 * n))]; };
  std::vector<Triangle> out;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < 2 * n; ++j) {
      if (i > 0) out.push_back({at(i, j), at(i, j + 1), at(i + 1, j + 1)});
      if (i + 1 < n) out.push_back({at(i, j), at(i + 1, j + 1), at(i + 1, j)});
    }
  return out;
}

std::vector<double> places(std::size_t count, double size) {
  std::mt19937 random(7);
  std::uniform_real_distribution<double> at(-size, size);
  std::vector<double> out(3 * count);
  for (double& v : out) v = at(random);
  return out;
}

TEST(BodyDepth, OfABoxIsItsClosedFormAndRisesInwards) {
  const Point at{.2, -.1, .3}, half{1, .6, .4};
  const BodyDepth body(box(at, half));
  const std::vector<double> p = places(2000, 1.8);
  for (std::size_t k = 0; k < p.size(); k += 3) {
    const Point q{p[k], p[k + 1], p[k + 2]};
    Point slope;
    const double d = body.at(q, &slope), step = 1e-6;
    ASSERT_NEAR(d, in_box(q, at, half), 1e-12);
    const double moved = body.at({q[0] + step * slope[0], q[1] + step * slope[1], q[2] + step * slope[2]});
    ASSERT_NEAR(std::hypot(slope[0], slope[1], slope[2]), 1, 1e-9);
    if (std::abs(d) > 1e-3) EXPECT_NEAR(moved - d, step, 2e-8) << k;
  }
  Point slope;
  EXPECT_NEAR(body.at({.2, -.1, .7}, &slope), 0, 1e-15);
  EXPECT_NEAR(slope[2], -1, 1e-12);
  EXPECT_TRUE(std::isnan(body.at({NAN, 0, 0})));
  EXPECT_EQ(BodyDepth({}).at({0, 0, 0}), -HUGE_VAL);
}

/// From a triangle: the nearest of its places where the plane is, and of its sides'.
double from_triangle(const Point& p, const Triangle& t) {
  const auto less = [](const Point& a, const Point& b) { return Point{a[0] - b[0], a[1] - b[1], a[2] - b[2]}; };
  const auto dot = [](const Point& a, const Point& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  double far = HUGE_VAL;
  for (std::size_t e = 0; e < 3; ++e) {
    const Point side = less(t[(e + 1) % 3], t[e]), to = less(p, t[e]);
    const double s = std::clamp(dot(to, side) / dot(side, side), 0.0, 1.0);
    far = std::min(far, std::hypot(to[0] - s * side[0], to[1] - s * side[1], to[2] - s * side[2]));
  }
  const Point a = less(t[1], t[0]), b = less(t[2], t[0]), q = less(p, t[0]);
  const double aa = dot(a, a), ab = dot(a, b), bb = dot(b, b), qa = dot(q, a), qb = dot(q, b), d = aa * bb - ab * ab;
  const double u = (bb * qa - ab * qb) / d, v = (aa * qb - ab * qa) / d;
  if (u >= 0 && v >= 0 && u + v <= 1) far = std::min(far, std::hypot(q[0] - u * a[0] - v * b[0], q[1] - u * a[1] - v * b[1], q[2] - u * a[2] - v * b[2]));
  return far;
}

TEST(BodyDepth, FindsWhatEachTriangleInTurnDoes) {
  const std::vector<Triangle> all = blob(12);
  const BodyDepth body(all);
  const std::vector<double> p = places(600, 1.6);
  std::vector<double> said(p.size() / 3);
  body.at(p, said);
  int inside = 0;
  for (std::size_t k = 0; k < said.size(); ++k) {
    const Point q{p[3 * k], p[3 * k + 1], p[3 * k + 2]};
    double far = HUGE_VAL, around = 0;
    for (const Triangle& t : all) {
      const BodyDepth one({t});
      far = std::min(far, from_triangle(q, t)), around += one.winding(q);
    }
    ASSERT_NEAR(std::abs(said[k]), far, 1e-5);
    ASSERT_EQ(said[k] > 0, around > .5) << around;
    ASSERT_NEAR(body.winding(q), around, .05);
    inside += said[k] > 0;
  }
  EXPECT_GT(inside, 50);
}

void join(std::vector<Triangle>& to, const std::vector<Triangle>& more) { to.insert(to.end(), more.begin(), more.end()); }

TEST(BodyDepth, WhatOfASkinLiesInAnotherBodyIsNone) {
  // Two boxes that stand in one another.
  std::vector<Triangle> two = box({0, 0, 0}, {1, 1, 1});
  join(two, box({1.2, 0, 0}, {1, .8, .8}));
  const BodyDepth body(two);
  const std::vector<double> p = places(3000, 2.5);
  for (std::size_t k = 0; k < p.size(); k += 3) {
    const Point q{p[k], p[k + 1], p[k + 2]};
    const double most = std::max(in_box(q, {0, 0, 0}, {1, 1, 1}), in_box(q, {1.2, 0, 0}, {1, .8, .8}));
    if (most < 0) ASSERT_NEAR(body.at(q), most, 1e-5);  // outside: the nearer of the two
    else ASSERT_GT(body.at(q), most - 1e-5);            // inside: at least the depth in either
  }
  EXPECT_NEAR(body.at({.8, 0, 0}), std::hypot(.2, .8), 1e-5);  // the first's side goes on round the other's, .2 along and .8 up

  // A peg in the midst of a plate's two triangles, whose corners are far from it.
  std::vector<Triangle> peg = box({0, 0, 0}, {5, 5, .5});
  join(peg, box({2, 1, .8}, {1, 1, 1}));
  const BodyDepth stands(peg);
  EXPECT_NEAR(stands.at({2, 1, .45}), .95, 1e-9);
  EXPECT_NEAR(stands.at({2, 1, .7}), 1, 1e-5);
  EXPECT_NEAR(stands.at({2, 1, 1.5}), .3, 1e-9);

  std::vector<Triangle> hollow = box({0, 0, 0}, {1, 1, 1});
  for (const Triangle& t : box({0, 0, 0}, {.5, .5, .5}, true)) hollow.push_back(t);
  const BodyDepth shell(hollow);
  EXPECT_NEAR(shell.at({0, 0, 0}), -.5, 1e-12);
  EXPECT_NEAR(shell.at({.7, 0, 0}), .2, 1e-12);
}

/// Two stacks of a fan: a cylinder of `sides` from one height to another, turned.
std::vector<Triangle> can(int sides, double low, double high, double turned) {
  std::vector<Triangle> out;
  const auto at = [&](int k, double z) { const double a = turned + 2 * std::numbers::pi * k / sides; return Point{std::cos(a), std::sin(a), z}; };
  for (int k = 0; k < sides; ++k) {
    out.push_back({at(k, low), at(k + 1, low), at(k + 1, high)}), out.push_back({at(k, low), at(k + 1, high), at(k, high)});
    out.push_back({Point{0, 0, high}, at(k, high), at(k + 1, high)}), out.push_back({Point{0, 0, low}, at(k + 1, low), at(k, low)});
  }
  return out;
}

TEST(BodyDepth, HoldsForWhatModelsBring) {
  // Posts that stand over the middles of a plate's triangles, a little above it: the plate is bare round them.
  for (const double gap : {0., 5e-6, 2e-5, 6e-5, 2e-4}) {
    std::vector<Triangle> plate = box({0, 0, 0}, {5, 5, .5});
    for (const double at : {-5. / 3, 5. / 3}) join(plate, box({at, -at, 1.5 + gap}, {1, 1, 1}));
    const BodyDepth body(plate);
    for (const Point p : {Point{4, -4, .4}, Point{4, -4, .6}, Point{-4, 4, .4}, Point{4, 4, .6}}) EXPECT_NEAR(body.at(p), .5 - p[2], 1e-9) << gap;
  }
  // Two caps, each a fan, one on the other and turned against it; and many posts through one plate.
  std::vector<Triangle> cans = can(128, 0, 1, 0);
  join(cans, can(128, 1, 2, .01));
  EXPECT_NEAR(BodyDepth(cans).at({.1, .05, 1.0001}), 1 - std::hypot(.1, .05), 1e-3);
  std::vector<Triangle> posts = box({0, 0, 0}, {5, 5, .5});
  for (int k = 0; k < 900; ++k) join(posts, box({-4.5 + .3 * (k % 30), -4.5 + .3 * (k / 30), 0}, {.05, .05, 1}));
  const BodyDepth many(posts);
  EXPECT_NEAR(many.at({-4.35, -4.35, .4}), .1, 1e-9);
  EXPECT_NEAR(many.at({-4.5, -4.5, .5}), .05, 1e-4);
  // A sheet far thinner than it is wide, beside a thing as large; and walls in float32 whose middle is a narrow strip.
  std::vector<Triangle> foil = box({0, 0, 0}, {5, 5, 5e-6});
  join(foil, box({11, 0, 0}, {5, 5, 5}));
  EXPECT_NEAR(BodyDepth(foil).at({1, 2, 1}), -1 + 5e-6, 1e-9);
  for (const double wide : {1e-5, 1e-6})
    for (int turn = 0; turn < 10; ++turn) {
      std::vector<Triangle> two = box({0, 0, -1}, {1, 1, 1}), top = box({0, 0, 1}, {1, 1, 1});
      std::erase_if(two, [](const Triangle& t) { return t[0][2] == 0 && t[1][2] == 0 && t[2][2] == 0; });
      const std::array<double, 4> x{-1, -wide / 2, wide / 2, 1};
      for (std::size_t k = 0; k < 3; ++k)
        two.push_back({Point{x[k], -1, 0}, Point{x[k + 1], -1, 0}, Point{x[k + 1], 1, 0}}), two.push_back({Point{x[k], -1, 0}, Point{x[k + 1], 1, 0}, Point{x[k], 1, 0}});
      join(two, top);
      const double a = .37 * turn + .1, b = .9 * turn;
      const auto turned = [&](Point p) -> Point {
        p = {p[0] * std::cos(a) - p[1] * std::sin(a), p[0] * std::sin(a) + p[1] * std::cos(a), p[2]};
        return {p[0], p[1] * std::cos(b) - p[2] * std::sin(b), p[1] * std::sin(b) + p[2] * std::cos(b)};
      };
      for (Triangle& t : two)
        for (Point& p : t)
          for (Point q = turned(p); double& c : q) p[std::size_t(&c - q.data())] = double(float(c));
      EXPECT_NEAR(BodyDepth(two).at(turned({.05, .1, .02})), .9, 1e-5) << wide << ", " << turn;
    }
}

TEST(BodyDepth, AWallWhereTwoStandFlushIsNoSkin) {
  // Turned any way, so that the walls are one but for rounding; and the same with walls of two sizes.
  for (int turn = 0; turn < 8; ++turn)
    for (const double other : {.5, .3}) {
      const double a = .7 * turn, b = 1.1 * turn;
      const auto turned = [&](Point p) -> Point {
        p = {p[0] * std::cos(a) - p[1] * std::sin(a), p[0] * std::sin(a) + p[1] * std::cos(a), p[2]};
        return {p[0], p[1] * std::cos(b) - p[2] * std::sin(b), p[1] * std::sin(b) + p[2] * std::cos(b)};
      };
      std::vector<Triangle> two = box({-.5, 0, 0}, {.5, .5, .5});
      join(two, box({.5, .5 - other, 0}, {.5, other, other}));
      for (Triangle& t : two)
        for (Point& p : t) p = turned(p);
      const BodyDepth body(two);
      EXPECT_NEAR(body.at(turned({-.05, .1, 0})), other == .5 ? .4 : std::hypot(.05, .2), 1e-5) << turn;
      EXPECT_NEAR(body.at(turned({.05, .1, .1})), other - .1, 1e-5) << turn;
    }
}

TEST(BodyDepth, ItsWordsHoldTheSkinInATree) {
  EXPECT_EQ(BodyDepth({}).words(), (std::vector<std::uint32_t>{0, 0, 0, 0}));
  std::vector<Triangle> all = blob(14);
  const std::size_t skin = all.size();
  for (const Triangle& t : box({0, 0, 0}, {.1, .1, .1})) all.push_back(t);  // which lies inside, and is none
  const std::vector<std::uint32_t> w = BodyDepth(std::move(all)).words();
  ASSERT_GE(w[1], skin);
  ASSERT_EQ(w.size(), 4 + 8 * w[0] + 9 * w[1]);
  const auto number = [&](std::size_t k) { return std::bit_cast<float>(w[k]); };
  std::vector<int> met(w[1]);
  const auto look = [&](auto&& self, std::uint32_t at, std::array<float, 6> in, int deep) -> void {
    ASSERT_LT(at, w[0]);
    ASSERT_LT(deep, 32);
    const std::size_t n = 4 + 8 * at;
    std::array<float, 6> own;
    for (std::size_t c = 0; c < 3; ++c) {
      own[c] = number(n + c), own[3 + c] = number(n + 4 + c);
      EXPECT_TRUE(own[c] >= in[c] && own[3 + c] <= in[3 + c]);
    }
    const std::uint32_t first = w[n + 3], count = w[n + 7];
    if (!count) return self(self, first, own, deep + 1), self(self, first + 1, own, deep + 1);
    for (std::uint32_t t = first; t < first + count; ++t) {
      ASSERT_LT(t, w[1]);
      ++met[t];
      float far = 0;
      for (std::size_t c = 0; c < 9; ++c) {
        const float v = number(4 + 8 * w[0] + 9 * t + c);
        far = std::max(far, std::abs(v));
        EXPECT_TRUE(v >= own[c % 3] && v <= own[3 + c % 3]);
      }
      EXPECT_GT(far, .15f);  // none of the box's
    }
  };
  look(look, 0, {-HUGE_VALF, -HUGE_VALF, -HUGE_VALF, HUGE_VALF, HUGE_VALF, HUGE_VALF}, 0);
  EXPECT_TRUE(std::ranges::all_of(met, [](int n) { return n == 1; }));
}

}  // namespace
}  // namespace palladion::eval
