// Lines and points in space against the page's words, taken point by point: a curve is walked in thousands of steps in space, each
// put into the picture by itself, and a place asks which of them are nearer to it than half the width there.
#include <gtest/gtest.h>

#include <random>

#include "frame.h"
#include "lines.h"
#include "world.h"

namespace palladion::reference::scene {
namespace {

const Vec kOne{1, 1, 1};

/// Looks along -z from 10 metres above the origin and sees 10 by 10 metres in 100 by 100 pixels: a pixel is a decimetre.
Camera above() {
  Camera c;
  c.place.at = {0, 0, 10}, c.perspective = false, c.height = 10, c.pixel = 0.01, c.far = 100, c.ev100 = std::log2(1 / 1.2) + 1;  // exposure 1/2
  return c;
}
Line line(std::vector<Line::Point> points, bool shown = false) {
  Line l;
  l.name = "line", l.node = 7, l.points = std::move(points), l.display_referred = shown;
  return l;
}
/// Along x at the height z, `wide` metres across.
Line along_x(double y, double z, double wide, const Vec& color, double opacity = 1) {
  return line({{{-4, y, z}, wide, color, opacity}, {{4, y, z}, wide, color, opacity}});
}
Body sheet(double z, const Vec& middle, double half_x, double half_y) {
  auto s = std::make_shared<Shape>();
  s->points = {{-half_x, -half_y, 0}, {half_x, -half_y, 0}, {half_x, half_y, 0}, {-half_x, half_y, 0}};
  s->triangles = {{0, 1, 2}, {0, 2, 3}};
  Body b{.name = "sheet", .shape = s, .double_sided = true};
  b.place.at = middle + Vec{0, 0, z}, b.color = {}, b.metalness = 0;
  return b;
}
Stage::Seen at(const Stage& stage, double x, double y, std::vector<Stage::Layer>* layers = nullptr) {
  return stage.see(x / 10 + 0.5, 0.5 - y / 10, 1, Point(1, 0), {}, layers);
}
World world(std::vector<Line> lines) {
  World w;
  w.surfaces = Surfaces::Matte, w.camera = above(), w.lines = std::move(lines);
  return w;
}
void expect(const Vec& got, const Vec& want, const char* what) { EXPECT_LT(largest(got - want), 1e-9) << what << ": " << got.x << ", " << got.y << ", " << got.z; }

}  // namespace

TEST(ExactLines, StripsAgainstPointsOfTheCurve) {
  std::mt19937_64 random(11);
  std::uniform_real_distribution<double> u(-1, 1);
  int runs_met = 0, crossed = 0, narrow = 0;
  for (int turn = 0; turn < 24; ++turn) {
    Camera c;
    c.perspective = turn % 4 != 3, c.height = c.perspective ? 0.8 : 5, c.pixel = 0.02, c.near = 1, c.far = 9, c.focus = 3;
    const Frame f(unit({0.2, -0.1, 1}));
    c.place = {f.x, f.y, f.z, {0.3, 0.2, 5}};
    std::vector<Line> lines;
    for (int k = 0; k < 5; ++k) {
      Line l;
      l.name = "curve", l.node = std::uint32_t(k), l.in_picture = (k + turn) % 2, l.closed = k == 1, l.encoded = k == 2, l.dot = k == 4;
      const double wide = (l.in_picture ? 0.05 : 0.25) * (turn % 3 == 0 ? 0.1 : 1);
      for (int i = 0; i < (l.dot ? 1 : 6); ++i)
        l.points.push_back({{2 * u(random), 2 * u(random), 2.5 * u(random) + (turn % 5 == 4 ? 2.5 : 0)}, wide * (1.2 + u(random)), {std::fabs(u(random)), std::fabs(u(random)), 1}, 0.6 + 0.4 * u(random)});
      lines.push_back(l);
    }
    const Lines ready(lines, c);
    std::vector<Strip> met;
    for (int ask = 0; ask < 60; ++ask) {
      const double x = u(random) * 0.6, y = u(random) * 0.6, lens_x = turn % 2 && c.perspective ? 0.2 * u(random) : 0, lens_y = 0.5 * lens_x;
      ready.at(x, y, lens_x, lens_y, met);
      for (std::uint32_t k = 0; k < lines.size(); ++k) {
        const Line& l = lines[k];
        const int pieces = l.dot ? 1 : int(l.points.size()) - (l.closed ? 0 : 1), steps = l.dot ? 1 : 3000;
        struct Point {
          double share = 1e300, deep = 0, own = 0;
          Vec color;
          double opacity = 0;
        };
        std::vector<Point> way;
        for (int i = 0; i < pieces; ++i)
          for (int s = 0; s < steps; ++s) {
            const Line::Point &a = l.points[std::size_t(i)], &b = l.points[(std::size_t(i) + 1) % l.points.size()];
            const double t = l.dot ? 0 : double(s) / (steps - 1);
            const Vec p = a.at * (1 - t) + b.at * t, in{dot(p - c.place.at, c.place.x), dot(p - c.place.at, c.place.y), dot(p - c.place.at, c.place.z)};
            Point out;
            out.deep = -in.z;
            const auto put = [&](double q, double lens) { return (c.perspective ? (q - lens) / out.deep + lens / c.focus : q) / c.height; };
            const double width = a.width * (1 - t) + b.width * t, w = l.in_picture ? width : width / (c.perspective ? out.deep : 1) / c.height;
            out.own = w / c.pixel;
            out.opacity = a.opacity * (1 - t) + b.opacity * t;
            if (l.encoded) {
              const auto mix = [&](double p_, double q_) { return decode(encode(p_) * (1 - t) + encode(q_) * t); };
              out.color = {mix(a.color.x, b.color.x), mix(a.color.y, b.color.y), mix(a.color.z, b.color.z)};
            } else out.color = (a.color * a.opacity * (1 - t) + b.color * b.opacity * t) / out.opacity;
            if (out.deep >= c.near && out.deep <= c.far) out.share = std::hypot(put(in.x, lens_x) - x, put(in.y, lens_y) - y) / (std::max(w, c.pixel) / 2);
            way.push_back(out);
          }
        const auto runs = [&](double within) {
          std::vector<Point> found;
          bool on = false;
          for (const Point& p : way) {
            if (p.share < within && (!on || p.share < found.back().share)) {
              if (on) found.back() = p;
              else found.push_back(p);
            }
            on = p.share < within;
          }
          if (l.closed && found.size() > 1 && way.front().share < within && way.back().share < within) {
            if (found.back().share < found.front().share) found.front() = found.back();
            found.pop_back();
          }
          return found;
        };
        std::vector<Point> want = runs(1);
        if (runs(0.97).size() != want.size() || runs(1.03).size() != want.size()) continue;  // too near to tell by steps
        std::vector<Strip> got;
        for (const Strip& s : met)
          if (s.line == k) got.push_back(s);
        ASSERT_EQ(got.size(), want.size()) << turn << ", " << k << " at " << x << ", " << y;
        std::sort(want.begin(), want.end(), [](const Point& a, const Point& b) { return a.deep > b.deep; });
        runs_met += int(want.size()), crossed += want.size() > 1;
        for (std::size_t i = 0; i < want.size(); ++i) {
          EXPECT_NEAR(got[i].at, want[i].deep, 0.01) << turn << ", " << k;
          EXPECT_NEAR(got[i].opacity, want[i].opacity, 0.01);
          EXPECT_LT(largest(got[i].color - want[i].color), 0.01);
          const double own = std::min(want[i].own, 1.0);
          EXPECT_NEAR(got[i].thin, l.dot ? own * own : own, 0.01);
          narrow += own < 0.95;
        }
      }
    }
  }
  EXPECT_GT(runs_met, 300); EXPECT_GT(crossed, 10); EXPECT_GT(narrow, 40);
}

TEST(ExactLines, EndsAndJoints) {
  const auto has = [](const Line& l, double x, double y) {
    std::vector<Strip> met;
    Lines({l}, above()).at(x / 10, y / 10, 0, 0, met);
    return met.size();
  };
  Line l = along_x(0, 0, 1, kOne);  // from -4 to 4, half a metre to each side
  EXPECT_EQ(has(l, 4.49, 0), 1); EXPECT_EQ(has(l, 4.51, 0), 0); EXPECT_EQ(has(l, 4.4, 0.4), 0);
  l.cap = Line::Cap::Square;
  EXPECT_EQ(has(l, 4.49, 0), 1); EXPECT_EQ(has(l, 4.51, 0), 0); EXPECT_EQ(has(l, 4.4, 0.4), 1); EXPECT_EQ(has(l, -4.4, -0.49), 1); EXPECT_EQ(has(l, -4.4, -0.51), 0);
  l.cap = Line::Cap::Butt;
  EXPECT_EQ(has(l, 4.01, 0), 0); EXPECT_EQ(has(l, 3.99, 0.49), 1); EXPECT_EQ(has(l, -4.01, 0.3), 0);
  // Cut as finely as one likes it ends where it ends, with its last point there twice too; and one that is wider further back.
  for (const Line::Cap cap : {Line::Cap::Butt, Line::Cap::Square}) {
    l.cap = cap, l.points.clear();
    for (int k = 0; k <= 80; ++k) l.points.push_back({{-4 + k * 0.1, 0, 0}, 1, kOne});
    const double out = cap == Line::Cap::Butt ? 0 : 0.5;
    for (int twice = 0; twice < 2; ++twice) {
      for (const double side : {-1.0, 1.0}) {
        EXPECT_EQ(has(l, side * (4.01 + out), 0), 0) << twice;
        EXPECT_EQ(has(l, side * (4.01 + out), 0.3), 0) << twice;
        EXPECT_EQ(has(l, side * (3.99 + out), 0.49), 1) << twice;
        EXPECT_EQ(has(l, side * (3.99 + out), 0.51), 0) << twice;
      }
      EXPECT_EQ(has(l, 1.234, 0.4), 1);
      l.points.push_back(l.points.back()), l.points.insert(l.points.begin(), l.points.front());
    }
  }
  l = line({{{-3, 0, 0}, 3, kOne}, {{3, 0, 0}, 0.2, kOne}}), l.cap = Line::Cap::Butt;
  EXPECT_EQ(has(l, 2.99, 0), 1); EXPECT_EQ(has(l, 3.01, 0), 0); EXPECT_EQ(has(l, -3.01, 0), 0); EXPECT_EQ(has(l, -2.99, 1.4), 1);
  // Beyond its end but beside a stretch before it, which turned just before.
  l = line({{{-3, 0, 0}, 1, kOne}, {{0, 0, 0}, 1, kOne}, {{0, 0.1, 0}, 1, kOne}}), l.cap = Line::Cap::Butt;
  EXPECT_EQ(has(l, -0.3, 0.3), 1); EXPECT_EQ(has(l, 0.3, 0.2), 0);
  // Round a corner it is there once, and its outside is round; a closed one is there once at its seam as well.
  l.points = {{{-3, 0, 0}, 1, kOne}, {{0, 0, 0}, 1, kOne}, {{0, 3, 0}, 1, kOne}};
  EXPECT_EQ(has(l, 0.3, -0.3), 1); EXPECT_EQ(has(l, 0.4, -0.4), 0); EXPECT_EQ(has(l, -0.2, 0.2), 1); EXPECT_EQ(has(l, -3.1, 0), 0);
  l.points.push_back({{-3, 3, 0}, 1, kOne}), l.closed = true;
  EXPECT_EQ(has(l, -3.3, -0.3), 1); EXPECT_EQ(has(l, -2.8, 0.2), 1); EXPECT_EQ(has(l, -3, 1.5), 1);
  // One that goes back on itself is there once at its tip and twice further back.
  l = line({{{-3, 0, 0}, 1, kOne}, {{3, 0, 0}, 1, kOne}, {{-3, 0.1, 0}, 1, kOne}});
  EXPECT_EQ(has(l, 3.3, 0), 1); EXPECT_EQ(has(l, 0, 0.05), 2);
}

TEST(ExactLines, LightAndCoverOfThinLines) {
  // A quarter of a pixel wide and eight times white: spread over the pixel it is twice white, sent by the whole of it, and leaves
  // three quarters of what is behind it.
  World w = world({along_x(0, 1, 0.025, kOne * 16)});
  Stage::Seen s = at(Stage(w), 1, 0.04);
  expect(s.light, kOne * 2, "light"), expect(s.scene, kOne * 0.25, "cover"), expect(s.sent, kOne * s.much, "sent by all of the place");
  expect(at(Stage(w), 1, 0.051).light, {}, "beside it");
  w.lines[0].points[0].opacity = w.lines[0].points[1].opacity = 0.5;
  s = at(Stage(w), 1, 0.04);
  expect(s.light, kOne, "half as opaque"), expect(s.scene, kOne * 0.125, "its cover"), expect(s.sent, kOne * (0.5 * s.much), "sent by half");
  w.background = {1, 0.5, 0};
  expect(at(Stage(w), 1, 0.04).display, Vec{1, 0.5, 0} * 0.875, "what is behind it");
  // Before a lit wall the place is covered whole in any case.
  w.bodies = {sheet(0, {}, 5, 5)}, w.bodies[0].emission = {1, 1, 1};
  s = at(Stage(w), 1, 0.04);
  expect(s.light, kOne * (1 + 0.875 * 0.5), "before a wall"), expect(s.scene, kOne, "with the wall"), expect(s.sent, kOne * s.much, "sent by all of it");
  // A point thinner than a pixel is as much less by its area.
  w = world({line({{{1, 1, 0}, 0.05, kOne * 16}})}), w.lines[0].dot = true;
  s = at(Stage(w), 1.03, 1.03);
  expect(s.light, kOne * 2, "a point"), expect(s.scene, kOne * 0.25, "its cover"), expect(at(Stage(w), 1.04, 1.04).light, {}, "beside it");
  // Between two points its colour and how much of it there is go evenly each by itself.
  w = world({along_x(0, 1, 0.2, kOne)}), w.lines[0].points[0].color = {1, 0, 0}, w.lines[0].points[1].color = {0, 0, 1}, w.lines[0].points[1].much = 5;
  expect(at(Stage(w), 2, 0).radiance, Vec{0.25, 0, 0.75} * 4, "light and how much");
  // What is shown is mixed by its cover and takes no look.
  w = world({along_x(0, 1, 0.025, {0.4, 0.2, 0.1})}), w.lines[0].display_referred = true, w.background = kOne;
  s = at(Stage(w), 1, 0.04);
  expect(s.display, kOne * 0.75 + Vec{0.4, 0.2, 0.1} * 0.25, "shown"), expect(s.scene, {}, "no light");
}

TEST(ExactLines, WhatStandsBeforeThem) {
  // A wall's edge at x = 0 above a line across it that runs along y, a tenth of a pixel wide: its place is asked where the true
  // line is, at x = 0.02, though this place stands before the wall or behind its edge.
  const auto along_y = [](double x, double z, double wide) { return line({{{x, -4, z}, wide, kOne * 2}, {{x, 4, z}, wide, kOne * 2}}); };
  World w = world({along_y(0.02, 1, 0.01)});
  w.bodies = {sheet(2, {-2, 0, 0}, 2, 5)};  // covers x < 0
  w.bodies[0].emission = {0, 1, 0};
  Stage::Seen s = at(Stage(w), 0.06, 0.5);
  expect(s.radiance, kOne * 0.2, "open");
  s = at(Stage(w), -0.02, 0.5);  // here the wall stands, and gives way for the tenth
  expect(s.radiance, Vec{0, 1, 0} * 0.9 + kOne * 0.2, "seen over the wall's edge"), expect(s.scene, kOne, "one place still");
  w.lines[0] = along_y(-0.02, 1, 0.01);
  expect(at(Stage(w), 0.02, 0.5).radiance, {}, "hidden, where the place is open");
  expect(at(Stage(w), -0.04, 0.5).radiance, {0, 1, 0}, "hidden");
  // Panes before, between and behind.
  for (const double wide : {0.4, 0.05}) {
    const double thin = std::min(1.0, wide / 0.1);
    w = world({along_x(0, 1, wide, kOne * 2, 0.5), along_x(0, 3, wide, {3, 0, 0}, 0.25)});
    w.bodies = {sheet(2, {}, 5, 5), sheet(0, {}, 5, 5)};
    w.bodies[0].opacity = 0.5, w.bodies[0].emission = {0, 1, 0}, w.bodies[1].emission = {0, 0, 1};
    s = at(Stage(w), 1, 0.02);
    const double first = 0.25 * thin, second = 0.5 * thin;
    expect(s.radiance, Vec{3, 0, 0} * first + (Vec{0, 1, 0} * 0.5 + (kOne * (2 * second) + Vec{0, 0, 1} * (1 - second)) * 0.5) * (1 - first), "through a pane");
    expect(s.scene, kOne, "all covered");
  }
  // Of two that touch, the later in the scene is over the other, a hair deeper or not; of two that don't, the nearer.
  w = world({along_x(0, 1, 0.4, {1, 0, 0}), line({{{0, -4, 0.9999}, 0.4, {0, 1, 0}}, {{0, 4, 0.9999}, 0.4, {0, 1, 0}}})});
  w.lines[1].node = 8;
  expect(at(Stage(w), 0, 0).radiance, {0, 1, 0}, "touching");
  w.lines[1].node = 6;
  expect(at(Stage(w), 0, 0).radiance, {1, 0, 0}, "touching, the earlier");
  w.lines[1].node = 8, w.lines[1].points[0].at.z = w.lines[1].points[1].at.z = 0.9;
  expect(at(Stage(w), 0, 0).radiance, {1, 0, 0}, "the nearer");
}

TEST(ExactLines, OneBehindAnother) {
  // Behind an opaque line there is nothing of one that is thin, or that only adds; behind a half opaque one a half.
  for (const double opacity : {1.0, 0.5})
    for (const bool covers : {true, false})
      for (const bool wall : {false, true}) {
        World w = world({along_x(0, 0, 0.025, kOne * 16), along_x(0, 1, 0.4, {0, 3, 0}, opacity)});
        w.lines[0].covers = covers;
        if (wall) w.bodies = {sheet(-1, {}, 5, 5)}, w.bodies[0].emission = {1, 0, 0};
        const Stage::Seen s = at(Stage(w), 1, 0.03);
        const double left = 1 - opacity;
        expect(s.radiance, Vec{0, 3, 0} * opacity + kOne * (4 * left) + Vec{wall ? left * (covers ? 0.75 : 1) : 0, 0, 0}, "what is seen of both");
        // Each is sent by the share that it would have as wide as it is drawn; the first where it adds, in full.
        const double near = luminance({0, 3 * opacity, 0}) * s.much / luminance(s.radiance), far = s.much - near;
        if (wall) expect(s.sent, kOne * s.much, "sent by all of it");
        else {
          const double all = opacity + left * (covers ? 0.25 : 0);
          expect(s.scene, kOne * all, "cover"), expect(s.sent, kOne * (near * all + far * (covers ? all + left * 0.75 : 1)), "by how much it is sent");
        }
        // Shown, it adds as much less.
        w.lines[0].display_referred = true, w.lines[0].points[0].color = w.lines[0].points[1].color = kOne;
        if (!covers && !wall) expect(at(Stage(w), 1, 0.03).display, kOne * (0.25 * left), "shown");
      }
  // Two behind the edge of a wall, one seen past it: the other isn't, though the wall gives way for the first.
  World w = world({line({{{0.02, -4, 1}, 0.01, kOne * 2}, {{0.02, 4, 1}, 0.01, kOne * 2}}), line({{{-1, -4, 1.5}, 1.98, {0, 0, 1}}, {{-1, 4, 1.5}, 1.98, {0, 0, 1}}})});
  w.bodies = {sheet(2, {-2, 0, 0}, 2, 5)}, w.bodies[0].emission = {0, 1, 0};
  expect(at(Stage(w), -0.02, 0.5).radiance, Vec{0, 1, 0} * 0.9 + kOne * 0.2, "over the wall's edge");
}

TEST(ExactLines, AirAndLightThatIsAdded) {
  World w = world({along_x(0, 0, 0.4, kOne)});
  w.background = {0.5, 0.5, 0.5};
  w.air = {{.kind = Density::Kind::Haze, .covers = true, .color = {0, 0, 1}, .amount = 0.05}};
  const double through = std::exp(-0.05 * 10), all = std::exp(-0.05 * 100);
  Stage::Seen s = at(Stage(w), 1, 0);
  expect(s.radiance, kOne * through + Vec{0, 0, 1} * (1 - through), "in haze");
  w.lines[0].display_referred = true;
  s = at(Stage(w), 1, 0);
  expect(s.display, kOne * through, "shown, the haze lies over it"), expect(s.radiance, Vec{0, 0, 1} * (1 - through), "by its depth");
  w.lines[0].points[0].opacity = w.lines[0].points[1].opacity = 0.5;
  s = at(Stage(w), 1, 0);
  expect(s.display, kOne * (0.5 * through + 0.25 * all), "half shown"), expect(s.radiance, Vec{0, 0, 1} * (1 - 0.5 * through - 0.5 * all), "and the haze behind it by half");
  // One that adds as Screen does stands in it at its depth too: it takes from the haze behind it, and not from that before it.
  w.lines[0].covers = false, w.lines[0].points[0].color = w.lines[0].points[1].color = {0.8, 0.4, 0.4};
  s = at(Stage(w), 1, 0);
  const Vec gives{0.4, 0.2, 0.2}, past = kOne - gives;
  expect(s.display, gives * through + past * (0.5 * all), "added in the haze");
  expect(s.radiance, Vec{0, 0, 1} * (1 - through + past.z * (through - all)), "which it dims from its depth on");
  // Behind a covering one it adds by what that leaves, and before one it lies over it.
  w.air.clear(), w.lines.push_back(along_x(0, 1, 0.4, {0, 1, 0}, 0.5)), w.lines[1].display_referred = true;
  expect(at(Stage(w), 1, 0).display, Vec{0, 0.5, 0} + (gives + past * 0.5) * 0.5, "behind a half of one that covers");
  w.lines[1].points[0].at.z = w.lines[1].points[1].at.z = -1;
  expect(at(Stage(w), 1, 0).display, gives + past * (Vec{0, 0.5, 0} + kOne * 0.25), "before it");
  w.lines.pop_back(), w.air = {{.kind = Density::Kind::Haze, .covers = true, .color = {0, 0, 1}, .amount = 0.05}};
  w.lines[0].points[0].color = w.lines[0].points[1].color = kOne;
  // What adds takes nothing from what is behind it, and its light counts in full.
  w.lines[0].display_referred = false, w.lines[0].covers = false, w.lines[0].points[0].opacity = w.lines[0].points[1].opacity = 0.5;
  s = at(Stage(w), 1, 0);
  expect(s.radiance, kOne * (0.5 * through) + Vec{0, 0, 1} * (1 - all), "added light"), expect(s.display, kOne * (0.5 * all), "all of the background");
  EXPECT_TRUE(s.air);
  w.air.clear();
  s = at(Stage(w), 1, 0);
  expect(s.radiance, kOne * 0.5, "without air"), expect(s.scene, {}, "covers nothing"), expect(s.sent, kOne * s.much, "in full");
  // What is shown and adds does it as Screen does.
  w.lines[0].display_referred = true, w.lines[0].points[0].color = w.lines[0].points[1].color = {0.8, 0.4, 0};
  s = at(Stage(w), 1, 0);
  expect(s.display, Vec{1 - 0.6 * 0.5, 1 - 0.8 * 0.5, 0.5}, "screen");
  w.bodies = {sheet(-1, {}, 5, 5)}, w.bodies[0].emission = kOne;
  s = at(Stage(w), 1, 0);
  expect(s.display, {0.4, 0.2, 0}, "over light"), expect(s.radiance, Vec{0.6, 0.8, 1}, "what it leaves of that");
}

TEST(ExactLines, LightThroughTheLensAndOverTime) {
  // A star out of focus: all its light together stays what it is, whatever the lens makes of its place.
  Camera c;
  c.height = 0.5, c.pixel = 0.01, c.near = 0.1, c.far = 100, c.focus = 4, c.aperture = 0.2, c.ev100 = std::log2(1 / 1.2);
  for (const double wide : {0.004, 0.02}) {  // of the picture's height: under a pixel, and over
    World w;
    w.camera = c, w.lines = {line({{{0.1, -0.05, -9}, wide, kOne}})}, w.lines[0].dot = true, w.lines[0].in_picture = true;
    const Stage stage(w);
    double sum = 0, squares = 0;
    constexpr int n = 200000;
    for (std::uint32_t k = 0; k < n; ++k) {
      const Pair p = Point(3, k).pair(9);
      const double got = stage.see(p.a, p.b, 1, Point(3, k), {}).light.x;
      sum += got / n, squares += got * got / n;
    }
    EXPECT_NEAR(sum, kPi / 4 * wide * wide, 5 * std::sqrt(squares / n)) << wide;
    // Its disc is A K |z - s| / (z s) across, and its own width more.
    const double disc = 0.2 / 0.5 * 5 / 36, x = 0.5 + 0.1 / 9 / 0.5, y = 0.5 + 0.05 / 9 / 0.5, half = (disc + std::max(wide, 0.01)) / 2;
    const auto lit = [&](double off) {
      double got = 0;
      for (std::uint32_t k = 0; k < 4096; ++k) got += stage.see(x + off, y, 1, Point(4, k), {}).light.x;
      return got > 0;
    };
    EXPECT_TRUE(lit(half * 0.95)); EXPECT_FALSE(lit(half * 1.02));
  }
  // A line two pixels wide that stands on another row at each of two instants: each pixel is half of it, and it is even across.
  std::vector<std::unique_ptr<const Stage>> instants;
  for (const double y : {0.1, 0.3}) {
    World w = world({along_x(y, 0, 0.2, kOne)});
    w.camera.height = 1, w.camera.pixel = 0.1, w.look = "none";
    instants.push_back(std::make_unique<const Stage>(std::move(w)));
  }
  const Picture p = draw(instants, Look("none", ""), {.width = 10, .height = 10, .threads = 4});
  for (int row = 0; row < 10; ++row) {
    const double want = row < 5 && row > 0 ? 0.25 : 0;  // half the light of exposure 1/2
    EXPECT_NEAR(double(p.value[std::size_t(row * 10 + 4) * 3]) * 255, code(want), 0.02) << row;
  }
}

}  // namespace palladion::reference::scene
