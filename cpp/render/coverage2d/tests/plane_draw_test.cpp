// A drawing laid out through a plane's map (plane_draw.h): at places all over the picture, how often each of its paths goes
// around is what the drawing's own path does around the place that is seen there.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "palladion/render/coverage2d/plane_draw.h"

namespace palladion::render::coverage2d {
namespace {
struct P { double x, y; };
// How often a path goes around p, its curves as `pieces` lines each; and how near to p it comes.
struct Around { int times = 0; double near = INFINITY; };
Around around(const scene::Path32& path, P p, int pieces) {
  Around out;
  P from{}, start{};
  const auto line = [&](P a, P b) {
    const double dx = b.x - a.x, dy = b.y - a.y, len = dx * dx + dy * dy, t = len > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len, 0., 1.) : 0;
    out.near = std::min(out.near, std::hypot(a.x + t * dx - p.x, a.y + t * dy - p.y));
    if ((a.y <= p.y) != (b.y <= p.y) && (a.x + (p.y - a.y) / dy * dx > p.x)) out.times += b.y > a.y ? 1 : -1;
  };
  std::size_t i = 0;
  const auto next = [&] { const auto& q = path.points[i++]; return P{q[0], q[1]}; };
  for (const auto verb : path.verbs) {
    if (verb == 0 || verb == 4) {
      line(from, start), from = start;
      if (verb == 0) from = start = next();
      continue;
    }
    std::array<P, 4> c{from};
    for (int k = 1; k <= verb; ++k) c[std::size_t(k)] = next();
    P last = from;
    for (int n = 1; n <= (verb == 1 ? 1 : pieces); ++n) {
      const double t = double(n) / (verb == 1 ? 1 : pieces);
      auto d = c;
      for (int k = verb; k > 0; --k)
        for (int j = 0; j < k; ++j) d[std::size_t(j)] = {d[std::size_t(j)].x + t * (d[std::size_t(j) + 1].x - d[std::size_t(j)].x), d[std::size_t(j)].y + t * (d[std::size_t(j) + 1].y - d[std::size_t(j)].y)};
      line(last, d[0]), last = d[0];
    }
    from = c[std::size_t(verb)];
  }
  line(from, start);
  return out;
}

scene::Draw2 fill(std::vector<std::uint8_t> verbs, std::vector<scene::Vec2> points) {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32(verbs, points));
  d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 1, 1, 1}, d.opacity = 1;
  return d;
}

constexpr double kWide = 640, kHigh = 360, kNear = .1;
// A plane turned by `yaw`, then `pitch`, at a place ahead of an eye that looks along -z.
PlaneMap seen(double yaw, double pitch, P at, double away) {
  const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), f = kHigh;
  const PlaneMap::Row X{cy, sy * sp, at.x}, Y{0, cp, at.y}, Z{-sy, cy * sp, -away};
  PlaneMap m;
  for (std::size_t k = 0; k < 3; ++k) m.w[k] = -Z[k], m.x[k] = f * X[k] - .5 * kWide * Z[k], m.y[k] = -f * Y[k] - .5 * kHigh * Z[k];
  m.keep = {{m.w[0], m.w[1], m.w[2] - kNear}};
  return m;
}

TEST(PlaneDraw, APathGoesAroundAPlaceAsOftenAsInTheDrawing) {
  std::mt19937 random(11);
  std::uniform_real_distribution<double> any(-1, 1);
  int inside = 0, checked = 0, cut = 0;
  for (int round = 0; round < 300; ++round) {
    const double size = round % 3 == 0 ? 30 : 2;  // the large ones reach behind the eye
    std::vector<std::uint8_t> verbs;
    std::vector<scene::Vec2> points;
    const auto point = [&] { points.push_back({float(size * any(random)), float(size * any(random))}); };
    for (int loop = 0; loop < 2; ++loop) {
      verbs.push_back(0), point();
      for (int k = 0; k < 6; ++k) {
        const int n = 1 + (round + k) % 3;
        verbs.push_back(std::uint8_t(n));
        for (int i = 0; i < n; ++i) point();
      }
      if (loop) verbs.push_back(4);
    }
    auto draw = fill(verbs, points);
    if (round % 2) draw.transform = {.8f, .3f, -.5f, 1.1f, .4f, -.2f};
    const auto map = seen(1.4 * any(random), 1.5 * any(random), {any(random), any(random)}, 3 + 2 * any(random));
    scene::PictureContent content;
    content.draws = {draw};
    const auto drawing = plane_drawing(content, map, {0, 0, kWide, kHigh}, {});
    ASSERT_TRUE(drawing);
    if (drawing->content->draws.empty()) continue;
    const auto& path = *drawing->content->draws[0].geometry.path;
    for (const auto& p : path.points) {
      ASSERT_TRUE(p[0] > -1 && p[0] < kWide + 1 && p[1] > -1 && p[1] < kHigh + 1) << p[0] << " " << p[1];
      cut += p[0] < .01 || p[1] < .01;
    }
    for (int k = 0; k < 40; ++k) {
      const P pixel{kWide * (.5 + .5 * any(random)), kHigh * (.5 + .5 * any(random))};
      // The place there, by the map's inverse.
      const double u = pixel.x, v = pixel.y;
      const PlaneMap::Row a{map.x[0] - u * map.w[0], map.x[1] - u * map.w[1], map.x[2] - u * map.w[2]}, b{map.y[0] - v * map.w[0], map.y[1] - v * map.w[1], map.y[2] - v * map.w[2]};
      const double det = a[0] * b[1] - a[1] * b[0];
      const P place{(a[1] * b[2] - a[2] * b[1]) / det, (a[2] * b[0] - a[0] * b[2]) / det};
      const double w = map.w[0] * place.x + map.w[1] * place.y + map.w[2];
      const Around now = around(path, pixel, 64);
      if (now.near < .1) continue;
      if (w < kNear) {
        if (std::fabs(w - kNear) > 1e-3) EXPECT_EQ(now.times, 0) << round;
        continue;
      }
      const auto& t = draw.transform;
      const double det2 = double(t[0]) * t[3] - double(t[1]) * t[2], x = place.x - t[4], y = place.y - t[5];
      const P own{(t[3] * x - t[2] * y) / det2, (-t[1] * x + t[0] * y) / det2};
      const Around was = around(*draw.geometry.path, own, 600);
      EXPECT_EQ(now.times, det > 0 ? was.times : -was.times) << round << " at " << pixel.x << "," << pixel.y << ", " << now.near << " from it";
      inside += was.times != 0, ++checked;
    }
  }
  EXPECT_GT(checked, 5000); EXPECT_GT(inside, 1000); EXPECT_GT(cut, 100);
}

TEST(PlaneDraw, ALineNarrowsAsItGoesAway) {
  scene::Draw2 line = fill({0, 1}, {{0, -50}, {0, 50}});  // from behind the eye to far off, on a floor 1.5 below it
  line.stroke = scene::Stroke{.1f};
  scene::PictureContent content;
  content.draws = {line};
  const auto map = seen(0, -1.5707963267948966, {0, -1.5}, 0);
  const auto drawing = plane_drawing(content, map, {0, 0, kWide, kHigh}, {});
  ASSERT_TRUE(drawing);
  ASSERT_EQ(drawing->content->draws.size(), 1u);
  EXPECT_FALSE(drawing->content->draws[0].stroke);
  const auto& path = *drawing->content->draws[0].geometry.path;
  for (const double y : {200., 250., 350.}) {
    const double away = 1.5 * kHigh / (y - .5 * kHigh), half = .05 * kHigh / away;
    EXPECT_NE(around(path, {.5 * kWide + .95 * half, y}, 8).times, 0) << y;
    EXPECT_EQ(around(path, {.5 * kWide + 1.05 * half, y}, 8).times, 0) << y;
  }
  EXPECT_NEAR(drawing->box[1], .5 * kHigh + 1.5 * kHigh / 50, .01);
}

// A floor of thin stones, seen level and from a camera that looks down: rows that the picture doesn't have are not drawn.
TEST(PlaneDraw, StripsAreOfTheRowsThatThePictureHas) {
  scene::PictureContent content;
  for (int y = -40; y < 40; ++y) {
    const float from = float(y) + .02f, to = float(y) + .98f;
    content.draws.push_back(fill({0, 1, 1, 1}, {{-40, from}, {40, from}, {40, to}, {-40, to}}));
  }
  const std::array<double, 4> window{0, 0, kWide, kHigh};
  const auto level = plane_strips(content, seen(0, -1.5707963267948966, {0, -1.5}, 0), window, {});
  ASSERT_FALSE(level.all.empty());
  EXPECT_EQ(level.all.back().from, 0);
  const auto map = seen(0, -1.5707963267948966, {0, -1.5}, 0);
  const auto below = [&](double px) {  // the same floor, of which the picture begins so far under the horizon
    auto m = map;
    for (size_t k = 0; k < 3; ++k) m.y[k] -= (px + .5 * kHigh) * m.w[k];
    return plane_strips(content, m, window, {});
  };
  EXPECT_TRUE(below(2000).all.empty());
  const auto some = below(6);
  ASSERT_FALSE(some.all.empty());
  EXPECT_LT(some.all[0].cells, kMostCells);
  EXPECT_GE(some.all.back().from, 5);
}

TEST(PlaneDraw, WhatHasAnotherPaintIsRefusedAndWhatIsOutOfSightLeftOut) {
  scene::PictureContent content;
  content.draws = {fill({0, 1, 1}, {{0, 0}, {1, 0}, {0, 1}}), fill({0, 1, 1}, {{900, 0}, {901, 0}, {900, 1}})};
  const auto map = seen(.3, .2, {0, 0}, 4);
  const auto drawing = plane_drawing(content, map, {0, 0, kWide, kHigh}, {});
  ASSERT_TRUE(drawing);
  EXPECT_EQ(drawing->content->draws.size(), 1u);
  content.draws[0].paint = scene::PaintKind::Linear;
  EXPECT_FALSE(plane_drawing(content, map, {0, 0, kWide, kHigh}, {}));
}
}  // namespace
}  // namespace palladion::render::coverage2d
