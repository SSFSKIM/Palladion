// A place's depth in a body of triangles, against closed forms and against each triangle asked in turn.
#include "palladion/eval/depth.h"

#include <gtest/gtest.h>

#include <algorithm>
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
      far = std::min(far, std::abs(one.at(q))), around += one.winding(q);
    }
    ASSERT_NEAR(std::abs(said[k]), far, 1e-12);
    ASSERT_EQ(said[k] > 0, around > .5) << around;
    ASSERT_NEAR(body.winding(q), around, .05);
    inside += said[k] > 0;
  }
  EXPECT_GT(inside, 50);
}

TEST(BodyDepth, WhatOfASkinLiesInAnotherBodyIsNone) {
  // Two boxes that stand in one another: from the first's middle its side and the other's near one are covered.
  std::vector<Triangle> two = box({0, 0, 0}, {1, 1, 1});
  for (const Triangle& t : box({1.2, 0, 0}, {1, .8, .8})) two.push_back(t);
  const BodyDepth body(two);
  const std::vector<double> p = places(3000, 2.5);
  for (std::size_t k = 0; k < p.size(); k += 3) {
    const Point q{p[k], p[k + 1], p[k + 2]};
    const double one = in_box(q, {0, 0, 0}, {1, 1, 1}), other = in_box(q, {1.2, 0, 0}, {1, .8, .8}), most = std::max(one, other);
    const double d = body.at(q);
    if (most < 0) ASSERT_NEAR(d, most, .02);  // outside: the nearer of the two
    else ASSERT_GT(d, most - .02);            // inside: at least the depth in either
  }
  // The edges of the first's side round the other's, .2 along and .8 up.
  EXPECT_NEAR(body.at({.8, 0, 0}), std::hypot(.2, .8), .03);

  std::vector<Triangle> hollow = box({0, 0, 0}, {1, 1, 1});
  for (const Triangle& t : box({0, 0, 0}, {.5, .5, .5}, true)) hollow.push_back(t);
  const BodyDepth shell(hollow);
  EXPECT_NEAR(shell.at({0, 0, 0}), -.5, 1e-12);
  EXPECT_NEAR(shell.at({.7, 0, 0}), .2, 1e-12);
}

}  // namespace
}  // namespace palladion::eval
