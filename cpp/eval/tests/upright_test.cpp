// Which way is up in the picture of a camera near straight above (upright.h), on ways given as numbers. How it comes out of
// a scene is python/palladion/three_d/tests/test_camera_upright.py's.
#include "palladion/eval/upright.h"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <numbers>

namespace palladion::eval {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kStep = 1. / 480;

struct Way {
  std::vector<UprightLook> looks;
  /// `seconds` of a camera that stands at `at(t)` from what it looks at, `home` being the azimuth stated last.
  Way& go(double seconds, const std::function<std::array<double, 3>(double)>& at, double home, bool smooth = true) {
    const int n = int(std::lround(seconds / kStep));
    for (int i = looks.empty() ? 0 : 1; i <= n; ++i) {
      const double t = double(i) / n;
      const auto v = at(smooth ? t * t * (3 - 2 * t) : t);
      const double level = std::hypot(v[0], v[1]);
      looks.push_back({.azimuth = level > 0 ? std::atan2(v[1], v[0]) : home, .elevation = std::atan2(v[2], level), .home = home});
      looks.back().stop = smooth && (i == 0 || i == n);
    }
    return *this;
  }
};

/// How far the picture is rolled, against an upright one.
double roll(const UprightLook& l, const UprightRow& r) {
  return r.share * (std::sin(l.elevation) < 0 ? -1 : 1) * std::remainder(l.azimuth - std::atan2(r.y, r.x), 2 * kPi);
}

/// The most that the picture turns about the way it looks while the view turns by a radian, and in a second.
std::pair<double, double> most(const std::vector<UprightLook>& looks, const std::vector<UprightRow>& rows) {
  double by = 0, second = 0;
  const auto axes = [&](std::size_t i) {
    const double a = looks[i].azimuth, e = looks[i].elevation, r = roll(looks[i], rows[i]);
    const std::array<double, 3> right{-std::sin(a), std::cos(a), 0}, up{-std::sin(e) * std::cos(a), -std::sin(e) * std::sin(a), std::cos(e)};
    std::array<double, 3> x, back{std::cos(e) * std::cos(a), std::cos(e) * std::sin(a), std::sin(e)};
    for (int k = 0; k < 3; ++k) x[k] = std::cos(r) * right[k] - std::sin(r) * up[k];
    return std::pair{x, back};
  };
  for (std::size_t i = 0; i + 1 < looks.size(); ++i) {
    const auto [x, b] = axes(i);
    const auto [y, c] = axes(i + 1);
    const auto dot = [](const auto& p, const auto& q) { return p[0] * q[0] + p[1] * q[1] + p[2] * q[2]; };
    const double view = std::acos(std::clamp(dot(b, c), -1., 1.)), turn = std::acos(std::clamp(dot(x, y), -1., 1.));
    if (view > 1e-5) by = std::max(by, turn / view);
    second = std::max(second, turn / kStep);
  }
  return {by, second};
}

TEST(Upright, OverTheTopThePictureTurnsWithTheView) {
  for (const double aside : {0., .001, .3, -1.}) {
    Way way;
    way.go(3, [&](double t) { return std::array{aside, -10 + 20 * t, 3.}; }, -kPi / 2);
    const auto rows = hold_upright(way.looks, kStep);
    EXPECT_NEAR(roll(way.looks.front(), rows.front()), 0, 1e-9) << aside;
    EXPECT_NEAR(roll(way.looks.back(), rows.back()), 0, 1e-9);
    EXPECT_LT(most(way.looks, rows).first, 6) << aside;
    for (std::size_t i = 0; i < 40; ++i) EXPECT_LT(std::abs(roll(way.looks[i], rows[i])), 1e-3) << i;
  }
}

/// A camera that wanders about straight above for `seconds` and never stands, `after` the 30th otherwise.
Way wander(double seconds, double after) {
  Way way;
  return way.go(seconds, [&](double u) {
    const double t = u * seconds, x = .5 * std::sin(.9 * t) + .3 * std::cos(2.3 * t), y = .6 * std::sin(1.3 * t + 1);
    return std::array{x + (t > 30 ? after * (t - 30) : 0), y, 8.};
  }, -kPi / 2, false);
}

TEST(Upright, WhatComesLaterThanItsReachChangesNoBit) {
  const Way one = wander(40, 0), other = wander(40, .7);
  const auto a = hold_upright(one.looks, kStep), b = hold_upright(other.looks, kStep);
  for (std::size_t i = 0; double(i) * kStep < 30 - kUprightReach; ++i) {
    ASSERT_EQ(a[i].x, b[i].x) << i;
    ASSERT_EQ(a[i].y, b[i].y) << i;
    ASSERT_EQ(a[i].share, 1) << i;
  }
  EXPECT_LT(most(one.looks, a).first, 4);
  EXPECT_LT(most(other.looks, b).first, 6);
  // Nor does it matter where the film before it began, but for that.
  const std::size_t from = std::size_t(4 / kStep);
  const auto rest = hold_upright(std::span(one.looks).subspan(from), kStep, std::int64_t(from));
  for (std::size_t i = std::size_t((kUprightReach + 1) / kStep); i < rest.size(); ++i) ASSERT_EQ(rest[i].x, a[i + from].x) << i;
}

TEST(Upright, ACutAndAStopAreBorders) {
  const auto high = [](double t) { return std::array{.2, -8 + 8.5 * t, 8.}; };
  Way one, other;
  one.go(1, high, -kPi / 2).go(1, [](double t) { return std::array{.2 + 7 * t, .5, 8.}; }, -kPi / 2);
  other.go(1, high, -kPi / 2).go(1, [](double t) { return std::array{.2, .5 + 7 * t, 8.}; }, -kPi / 2);
  const auto a = hold_upright(one.looks, kStep), b = hold_upright(other.looks, kStep);
  const std::size_t stop = std::size_t(std::lround(1 / kStep));
  for (std::size_t i = 0; i <= stop; ++i) ASSERT_EQ(a[i].x, b[i].x) << i;
  // It stands by the azimuth stated last.
  EXPECT_NEAR(std::remainder(std::atan2(a[stop].y, a[stop].x) + kPi / 2, 2 * kPi), 0, 1e-9);
  // Of a cut each side is as the shot alone would be.
  Way shot;
  shot.go(1, [](double t) { return std::array{-1 + 3 * t, .3, 8.}; }, 0, false);
  Way both;
  both.go(1, high, -kPi / 2);
  const std::size_t cut = both.looks.size();
  both.looks.insert(both.looks.end(), shot.looks.begin(), shot.looks.end());
  both.looks[cut].cut = true;
  const auto alone = hold_upright(shot.looks, kStep), of = hold_upright(both.looks, kStep);
  for (std::size_t i = 0; i < alone.size(); ++i) ASSERT_EQ(of[cut + i].x, alone[i].x) << i;
}

TEST(Upright, WhatTheAuthorTurnsByStaysTheAuthors) {
  Way way;
  way.go(2, [](double t) { return std::array{.1 * std::cos(6 * t), .1 * std::sin(6 * t), 8.}; }, 0);
  for (UprightLook& l : way.looks) l.said = true;
  for (const UprightRow& r : hold_upright(way.looks, kStep)) ASSERT_EQ(r.share, 0);
}

TEST(Upright, APassWithinAFrameIsRightAtEveryMomentOfIt) {
  Way way;
  way.go(.05, [](double t) { return std::array{.02, -5 + 10 * t, 3.}; }, -kPi / 2);
  const auto rows = hold_upright(way.looks, kStep);
  EXPECT_LT(most(way.looks, rows).first, 6);
}

}  // namespace
}  // namespace palladion::eval
