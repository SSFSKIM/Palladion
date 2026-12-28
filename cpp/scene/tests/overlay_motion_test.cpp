// What a flat drawing is between the steps of a shutter (overlay_motion.h).
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <numbers>

#include "palladion/scene/compose.h"
#include "palladion/scene/overlay_motion.h"

namespace palladion::scene {
namespace {

constexpr double kPixels = 135;
constexpr Vec2 kFrame{16, 9};
using V = std::array<double, 2>;

Draw2 draw(const std::vector<std::vector<V>>& contours, bool closed, std::uint32_t entity = 7) {
  std::vector<std::uint8_t> verbs;
  std::vector<Vec2> points;
  for (const auto& c : contours) {
    for (const V& p : c) verbs.push_back(&p == &c[0] ? 0 : 1), points.push_back({float(p[0]), float(p[1])});
    if (closed) verbs.push_back(4);
  }
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32(verbs, points));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {1, 1, 1, 1};
  d.opacity = 1;
  d.entity = entity;
  if (!closed) d.stroke = Stroke{.02f};
  return d;
}
Draw2 square(double x, double y, double size = 1, std::uint32_t entity = 7) { return draw({{{x, y}, {x + size, y}, {x + size, y + size}, {x, y + size}}}, true, entity); }

/// A frame whose step k shows f(k + 1/2).
std::vector<std::shared_ptr<const OverlayStep>> film(const std::function<std::vector<Draw2>(double)>& f, std::size_t n = 8) {
  DescriptionBuilder d;
  d.view(View{});
  for (std::size_t k = 0; k < n; ++k) d.overlay_step(f(double(k) + .5), std::nullopt);
  return d.finish()->overlay;
}
std::vector<OverlayPart> parts(const std::vector<std::shared_ptr<const OverlayStep>>& steps) {
  return overlay_parts(steps, kPixels, kFrame, [](const Hash&) { return std::optional<std::array<float, 4>>({0, 0, 1, 1}); });
}
/// A pose's points in pixels.
std::vector<V> points(const OverlayPart& p, std::size_t pose, std::size_t k = 0) {
  std::vector<V> out;
  const Draw2& d = *p.pose[pose]->draws[k];
  for (const Vec2& v : d.geometry.path->points)
    out.push_back({kPixels * (double(d.transform[0]) * v[0] + double(d.transform[2]) * v[1] + d.transform[4]), kPixels * (double(d.transform[1]) * v[0] + double(d.transform[3]) * v[1] + d.transform[5])});
  return out;
}
/// Every part's three poses hold what the film shows then, within `px`, point by point.
void expect_as_filmed(const std::vector<OverlayPart>& all, const std::function<std::vector<Draw2>(double)>& f, double px, std::size_t n = 8) {
  for (std::size_t p = 0; p < all.size(); ++p)
    for (std::size_t k = 0; k < 3; ++k) {
      const double each = double(n) / double(all.size());
      const auto is = f((double(p) + double(k) / 2) * each);
      ASSERT_EQ(all[p].pose[k]->draws.size(), is.size());
      for (std::size_t d = 0; d < is.size(); ++d) {
        const auto has = points(all[p], k, d);
        const OverlayPart want{{film([&](double) { return is; }, 1)[0]}};
        const auto wants = points(want, 0, d);
        ASSERT_EQ(has.size(), wants.size());
        for (std::size_t i = 0; i < has.size(); ++i) EXPECT_NEAR(std::hypot(has[i][0] - wants[i][0], has[i][1] - wants[i][1]), 0, px) << p << " " << k << " " << d << " " << i;
      }
    }
}
double to_line(const V& p, const std::vector<V>& line) {
  double least = HUGE_VAL;
  for (std::size_t s = 1; s < line.size(); ++s) {
    const V d{line[s][0] - line[s - 1][0], line[s][1] - line[s - 1][1]};
    const double at = std::clamp(((p[0] - line[s - 1][0]) * d[0] + (p[1] - line[s - 1][1]) * d[1]) / std::max(d[0] * d[0] + d[1] * d[1], 1e-12), 0., 1.);
    least = std::min(least, std::hypot(line[s - 1][0] + at * d[0] - p[0], line[s - 1][1] + at * d[1] - p[1]));
  }
  return least;
}

TEST(OverlayMotion, NothingThatMovesHasNoParts) {
  EXPECT_TRUE(parts(film([](double) { return std::vector{square(0, 0)}; })).empty());
}

TEST(OverlayMotion, AnEvenSlideIsOnePart) {
  const auto f = [](double t) {
    Draw2 d = square(0, 0);
    d.transform[4] = float(.1 * t);
    return std::vector{d, square(3, 3, 1, 8)};
  };
  const auto all = parts(film(f));
  ASSERT_EQ(all.size(), 1u);
  expect_as_filmed(all, f, 1e-3);
  const auto steps = film(f);
  EXPECT_EQ(parts(steps)[0].pose[0]->draws[1], steps[4]->draws[1]);  // what stands still is the film's own
}

TEST(OverlayMotion, ATurnTakesAsManyPartsAsItBends) {
  const auto turning = [](double degrees) {
    return [=](double t) {
      Draw2 d = square(2, -.1, .2);
      const double a = degrees * t * std::numbers::pi / 180;
      d.transform = {float(std::cos(a)), float(std::sin(a)), float(-std::sin(a)), float(std::cos(a)), 0, 0};
      return std::vector{d};
    };
  };
  const auto slow = parts(film(turning(.5))), fast = parts(film(turning(9)));
  EXPECT_LE(slow.size(), 2u);
  EXPECT_EQ(fast.size(), 8u);
  expect_as_filmed(slow, turning(.5), .1);
  expect_as_filmed(fast, turning(9), .4);
}

TEST(OverlayMotion, APlotThatIsCutAnewAtEveryStepGoesOnAsOneLine) {
  // y = tan x under a camera that comes nearer: what lies in view is cut in steps of the view.
  const auto zoom = [](double t) { return 2.7 + .03 * t; };
  const auto f = [&](double t) {
    std::vector<V> line;
    const double k = zoom(t), end = std::min(8 / k, 1.55);
    const int n = 150 + int(7 * t);
    for (int i = 0; i <= n; ++i) line.push_back({k * end * (2. * i / n - 1), k * std::tan(end * (2. * i / n - 1))});
    return std::vector{draw({line}, false)};
  };
  const auto all = parts(film(f));
  ASSERT_FALSE(all.empty());
  for (std::size_t p = 0; p < all.size(); ++p) {
    const double each = 8. / double(all.size());
    EXPECT_EQ(all[p].pose[0]->draws[0]->geometry.path->verbs.size(), all[p].pose[1]->draws[0]->geometry.path->verbs.size());
    EXPECT_EQ(all[p].pose[2]->draws[0]->geometry.path->verbs.size(), all[p].pose[1]->draws[0]->geometry.path->verbs.size());
    for (std::size_t k = 0; k < 3; ++k) {
      const double s = zoom((double(p) + double(k) / 2) * each);
      std::vector<V> true_line;
      for (int i = -3000; i <= 3000; ++i) true_line.push_back({kPixels * s * 1.55 * i / 3000, kPixels * s * std::tan(1.55 * i / 3000)});
      double most = 0;
      for (const V& v : points(all[p], k))
        if (std::fabs(v[0]) < 960 && std::fabs(v[1]) < 540) most = std::max(most, to_line(v, true_line));
      EXPECT_LT(most, .3) << p << " " << k;
      EXPECT_GT(most, 0);
    }
    // Near its poles the plot goes out by thousands of pixels, and by others at every step: none of that way may sweep the frame.
    const auto from = points(all[p], 0), to = points(all[p], 2);
    double way = 0;
    for (std::size_t i = 0; i < from.size(); ++i) way = std::max(way, std::hypot(to[i][0] - from[i][0], to[i][1] - from[i][1]));
    EXPECT_LT(way, 100) << p;
  }
}

TEST(OverlayMotion, LinesThatLeaveTheFrameTakeNoOthersPlace) {
  // A grid that is one path: the outermost lines are gone once they are out of the frame, and the others have other numbers then.
  const auto f = [](double t) {
    std::vector<std::vector<V>> lines;
    const double k = 2.72 + .02 * t;
    for (int i = -20; i <= 20; ++i)
      if (std::fabs(.5 * i * k) < 8.3) lines.push_back({{.5 * i * k, -4.5}, {.5 * i * k, 4.5}});
    return std::vector{draw(lines, false)};
  };
  const auto steps = film(f);
  ASSERT_NE(steps[0]->draws[0]->geometry.path->verbs.size(), steps[7]->draws[0]->geometry.path->verbs.size());
  for (const OverlayPart& p : parts(steps))
    for (std::size_t k = 0; k < 3; ++k)
      for (const V& v : points(p, k)) {
        const double line = v[0] / kPixels / .5;  // in lines of the grid at k = 1: the way of the whole shutter is .02 * 8 of these at most
        const double scale = std::fabs(line) < .1 ? 2.8 : line / std::round(line / 2.8);
        EXPECT_GT(scale, 2.7);
        EXPECT_LT(scale, 2.9);
      }
}

TEST(OverlayMotion, AFineGridInAFastZoomKeepsItsLines) {
  // What of it lies in view is cut anew at every step. Over the shutter the outer lines go farther than from one to the next, and under
  // the camera from step to step.
  for (const bool camera : {false, true}) {
    const auto zoom = [&](double t) { return 1 + (camera ? .04 : .01) * t; };
    const auto f = [&](double t) {
      std::vector<std::vector<V>> lines;
      const double k = zoom(t), by = camera ? 1 : k;
      for (int i = -40; i <= 40; ++i)
        if (std::fabs(.25 * i * k) < 8.3) lines.push_back({{.25 * i * by, -4.8 * by / k}, {.25 * i * by, 4.8 * by / k}});
      Draw2 d = draw(lines, false);
      if (camera) d.transform[0] = d.transform[3] = float(k);
      return std::vector{d};
    };
    const auto all = parts(film(f));
    ASSERT_FALSE(all.empty());
    EXPECT_LE(all.size(), 2u);
    for (std::size_t p = 0; p < all.size(); ++p)
      for (std::size_t k = 0; k < 3; ++k)
        for (const V& v : points(all[p], k)) {
          if (std::fabs(v[0]) > 960) continue;
          const double line = v[0] / kPixels / .25 / zoom((double(p) + double(k) / 2) * 8. / double(all.size()));
          EXPECT_NEAR(line, std::round(line), .01) << camera << " " << p << " " << k;
        }
  }
}

TEST(OverlayMotion, WhatJumpsIsNeverBetweenItsPlaces) {
  const auto f = [](double t) {
    Draw2 d = square(0, 0);
    d.transform[4] = t < 4 ? 0 : 3;
    return std::vector{d, square(.05 * t, 3, 1, 8)};
  };
  const auto all = parts(film(f));
  ASSERT_EQ(all.size(), 8u);
  for (std::size_t p = 0; p < 8; ++p)
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_FLOAT_EQ(all[p].pose[k]->draws[0]->transform[4], p < 4 ? 0 : 3);
      EXPECT_NEAR(points(all[p], k, 1)[0][0], kPixels * .05 * (double(p) + double(k) / 2), 1e-3);  // and the other goes on
    }
  // The same of a plot whose points jump.
  const auto g = [](double t) { return std::vector{square(t < 4 ? 0 : 3, 0)}; };
  const auto plots = parts(film(g));
  ASSERT_EQ(plots.size(), 8u);
  for (std::size_t p = 0; p < 8; ++p)
    for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(points(plots[p], k)[0][0], p < 4 ? 0 : 3 * kPixels, .1);
}

TEST(OverlayMotion, AMorphWhoseOutlinesBecomeMoreSmearsNoneIntoAnother) {
  // One bar that comes apart into two after the fifth step.
  const auto f = [](double t) {
    if (t < 5) return std::vector{draw({{{-2 - .05 * t, 0}, {2 + .05 * t, 0}, {2 + .05 * t, 1}, {-2 - .05 * t, 1}}}, true)};
    const double gap = .1 * (t - 5);
    return std::vector{draw({{{-2 - .05 * t, 0}, {-gap, 0}, {-gap, 1}, {-2 - .05 * t, 1}}, {{gap, 0}, {2 + .05 * t, 0}, {2 + .05 * t, 1}, {gap, 1}}}, true)};
  };
  const auto all = parts(film(f));
  ASSERT_EQ(all.size(), 8u);
  for (std::size_t p = 0; p < 8; ++p)
    for (std::size_t k = 0; k < 3; ++k)
      for (const V& v : points(all[p], k)) {
        const double x = std::fabs(v[0]) / kPixels, t = double(p) + double(k) / 2;
        EXPECT_TRUE(std::fabs(x - 2 - .05 * t) < .06 || (p >= 5 && x < .1 * 3 + .06)) << p << " " << k << " " << x;
      }
}

TEST(OverlayMotion, AFadeIsToldAndNeverPassesItsEnds) {
  const auto f = [](double t) {
    Draw2 d = square(0, 0);
    d.opacity = float(std::min(t / 4, 1.));
    return std::vector{d};
  };
  const auto all = parts(film(f));
  ASSERT_FALSE(all.empty());
  for (std::size_t p = 0; p < all.size(); ++p)
    for (std::size_t k = 0; k < 3; ++k) {
      const float o = all[p].pose[k]->draws[0]->opacity;
      EXPECT_GT(o, 0);
      EXPECT_LE(o, 1);
      EXPECT_NEAR(o, std::min((double(p) + double(k) / 2) * 8 / double(all.size()) / 4, 1.), .06);
    }
}

TEST(OverlayMotion, UnderACameraTheHeaderGoesOnACurveToo) {
  DescriptionBuilder d;
  d.view(View{});
  for (int k = 0; k < 8; ++k) {
    Draw2 s = square(0, 0);
    s.place = Place::InView, s.transform = {}, s.placement = {1, 0, 0, 1, 2, 0};
    const double z = std::exp(.02 * (k + .5));
    d.overlay_step({s}, OverlayHeader{{z, 0, 0, z, 0, 0}, z});
  }
  const auto all = parts(d.finish()->overlay);
  ASSERT_FALSE(all.empty());
  EXPECT_LE(all.size(), 2u);
  EXPECT_NEAR(all.front().pose[0]->header->transform[0], 1, 1e-5);
  EXPECT_NEAR(all.back().pose[2]->header->transform[0], std::exp(.16), 1e-5);
  EXPECT_EQ(all[0].pose[0]->draws[0], all[0].pose[1]->draws[0]);
}

}  // namespace
}  // namespace palladion::scene
