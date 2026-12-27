// A soft edge against the thing it stands for: the outline's inside, seen at each pixel through the kernel (1 - r^2)^2.
#include <gtest/gtest.h>

#include <cmath>

#include "paint_scenes.h"
#include "palladion/scene/rest.h"
#include "rest_scenes.h"

namespace palladion::render::coverage2d {
namespace {
using testing::bare;
using testing::H;
using testing::shoot;
using testing::W;
using Outline = std::vector<std::vector<scene::Vec2>>;

const double kX = W / 2., kY = H / 2., kR = std::min(W, H) / 2.;

std::vector<scene::Vec2> star(double out, double in, int n, double x = kX, double y = kY) {
  std::vector<scene::Vec2> p;
  for (int k = 0; k < 2 * n; ++k) {
    const double a = M_PI * k / n + .3, r = k % 2 ? in : out;
    p.push_back({float(x + r * std::cos(a)), float(y + r * std::sin(a))});
  }
  return p;
}
std::vector<scene::Vec2> reversed(std::vector<scene::Vec2> p) { return std::reverse(p.begin(), p.end()), p; }

scene::Draw2 shape(const Outline& outline, scene::EdgeUse e, schema::FillRule rule = schema::FillRule::NonZero) {
  scene::Draw2 d = bare();
  d.color = {1, 1, 1, 1};
  std::vector<uint8_t> verbs;
  std::vector<scene::Vec2> points;
  for (const auto& c : outline) {
    for (size_t i = 0; i < c.size(); ++i) verbs.push_back(i ? 1 : 0), points.push_back(c[i]);
    verbs.push_back(4);
  }
  d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(points)));
  d.fill_rule = rule;
  d.edge = scene::make_edge(std::move(e));
  return d;
}

// The share inside by sampling: the kernel's mass on a grid of `n` by `n` places of each pixel.
std::vector<double> sampled(const Outline& outline, const std::function<double(double, double)>& half, bool even_odd = false, int n = 6) {
  const int border = int(kR) + 40, wide = (W + 2 * border) * n, tall = (H + 2 * border) * n;
  std::vector<int> turn(size_t(wide) * tall);
  for (const auto& c : outline)
    for (size_t i = 0; i < c.size(); ++i) {
      const auto a = c[i], b = c[(i + 1) % c.size()];
      if (a[1] == b[1]) continue;
      for (int j = 0; j < tall; ++j) {
        const double y = (j + .5) / n - border;
        if ((a[1] > y) == (b[1] > y)) continue;
        const double x = a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
        for (int k = std::clamp(int(std::ceil((x + border) * n - .5)), 0, wide); k < wide; ++k) turn[size_t(j) * wide + k] += b[1] > a[1] ? 1 : -1;
      }
    }
  std::vector<double> out;
  for (int py = 0; py < H; ++py)
    for (int px = 0; px < W; ++px) {
      const double x = px + .5, y = py + .5, r = std::max(half(x, y), double(EDGE_LEAST)), step = std::max(1., std::floor(r * n / 40));
      double in = 0, all = 0;
      for (double j = std::floor((y - r + border) * n); j <= (y + r + border) * n; j += step)
        for (double i = std::floor((x - r + border) * n); i <= (x + r + border) * n; i += step) {
          const double dx = (i + .5) / n - border - x, dy = (j + .5) / n - border - y, q = 1 - (dx * dx + dy * dy) / (r * r);
          if (q <= 0 || i < 0 || j < 0 || i >= wide || j >= tall) continue;
          all += q * q;
          const int t = turn[size_t(j) * wide + size_t(i)];
          if (even_odd ? t & 1 : t != 0) in += q * q;
        }
      out.push_back(in / all);
    }
  return out;
}
double off(const std::vector<std::array<double, 4>>& a, const std::vector<double>& b) {
  double most = 0;
  for (size_t i = 0; i < b.size(); ++i) most = std::max(most, std::fabs(a[i][3] - b[i]));
  return most;
}

TEST(Edge, IsTheInsideThroughItsKernel) {
  const Outline shapes[] = {{star(.8 * kR, .35 * kR, 5)}, {star(.85 * kR, .8 * kR, 40), reversed(star(.4 * kR, .35 * kR, 20))},
                            {star(.3 * kR, .28 * kR, 9, .3 * W), star(.35 * kR, .1 * kR, 3, .7 * W)}};
  for (const auto& outline : shapes)
    for (const double half : {3., .2 * kR, .9 * kR}) {
      scene::EdgeUse e;
      e.softness = 2 * half;
      EXPECT_LT(off(shoot(shape(outline, e)), sampled(outline, [&](double, double) { return half; })), half < 5 ? .03 : .008) << half;
    }
  scene::EdgeUse e;
  e.softness = .4 * kR;
  const Outline twice{star(.8 * kR, .6 * kR, 5), star(.4 * kR, .3 * kR, 7)};
  EXPECT_LT(off(shoot(shape(twice, e, schema::FillRule::EvenOdd)), sampled(twice, [&](double, double) { return .2 * kR; }, true)), .008);
  // A contour inside what is filled shows nowhere, and two that lie beside each other are filled alike whichever way they turn.
  EXPECT_LT(off(shoot(shape(twice, e)), sampled(twice, [&](double, double) { return .2 * kR; })), .008);
  const Outline beside{star(.3 * kR, .28 * kR, 9, .35 * W), reversed(star(.3 * kR, .28 * kR, 9, .6 * W))};
  EXPECT_LT(off(shoot(shape(beside, e)), sampled(beside, [&](double, double) { return .2 * kR; })), .008);
}

TEST(Edge, IsSoftByPlace) {
  const Outline outline{star(.8 * kR, .5 * kR, 4)};
  scene::EdgeUse e;
  e.softness = kR;
  e.places = {{{0, kY}, 0}, {{double(W), kY}, 1}, {{kX, 0}, .3}};
  const auto half = [&](double x, double y) {
    double sum = 0, all = 0;
    for (const auto& p : e.places) {
      const double k = 1 / ((x - p.at[0]) * (x - p.at[0]) + (y - p.at[1]) * (y - p.at[1]) + 1e-6);
      sum += k * p.softness * .5 * kR, all += k;
    }
    return sum / all;
  };
  EXPECT_LT(off(shoot(shape(outline, e)), sampled(outline, half, false, 10)), .03);
}

// A hard edge is as wide as a pixel: what lies a pixel inside is full, and a border half way through a pixel gives a half.
TEST(Edge, HardOneIsSharp) {
  const Outline box{{{10, 10}, {40.5f, 10}, {40.5f, 30}, {10, 30}}};
  const auto a = shoot(shape(box, {}));
  const auto at = [&](int x, int y) { return a[size_t(y) * W + x][3]; };
  EXPECT_NEAR(at(20, 20), 1, 1e-6); EXPECT_NEAR(at(40, 20), .5, .005); EXPECT_EQ(at(42, 20), 0); EXPECT_NEAR(at(38, 20), 1, 1e-6); EXPECT_EQ(at(9 - 1, 20), 0);
}

// Colours by the depth: -1/2 where the edge begins inside, 0 on the outline; and grain that is even leaves the edge's middle.
TEST(Edge, ColoursLieByDepth) {
  const Outline half_plane{{{-900, -900}, {float(kX), -900}, {float(kX), 900}, {-900, 900}}};
  scene::EdgeUse e;
  e.softness = 40;
  e.stops = scene::make_stop_list({{0, {0, 0, 0, 1}}, {1, {1, 0, 0, 1}}}, schema::Interpolation::Encoded, false);
  const auto a = shoot(shape(half_plane, e));
  for (int x = int(kX) - 30; x < int(kX) + 30; ++x) {
    const double t = std::clamp((x + .5 - kX) / 40, -.5, .5);
    EXPECT_NEAR(a[size_t(H / 2) * W + x][0], t < .5 ? t + .5 : 0, .01) << x;  // it ends there, though its last colour is not clear
  }
}

TEST(Edge, ALongPixelCountsTheRimOnlyWhereItMeetsIt) {
  scene::EdgeUse e;
  e.softness = 8;
  e.stops = scene::make_stop_list({{0, {0, 0, 0, 1}}, {1, {1, 0, 0, 1}}}, schema::Interpolation::Encoded, false);
  auto d = shape({{{0, 0}, {512, 0}, {512, 512}, {0, 512}}}, e);
  Placed placed;
  SoftStore store;
  paint_draw(d, {1, 0, 0, 1, 0, 0}, 600, 600, {}, store, placed);
  ASSERT_EQ(placed.edges.size(), 1u);
  const auto at = [&](float x, float width = 256) {
    PixelPlace p{};
    p.leans = true, p.on = p.at = {x - .5f, 255.5f, {width, 0, 0, std::min(width, 4.f)}};
    return edge_at(placed.edges[0], {}, 4, p);
  };
  // Inside it, as much of the rim as a pixel sees that is as wide as it is high; half inside and half outside, half of that.
  const double own = at(256, 4)[0] * 0x1p-24;
  EXPECT_LT(own, .1);
  EXPECT_NEAR(at(256)[0] * 0x1p-24, own, .001);
  EXPECT_NEAR(at(256)[3] * 0x1p-24, 1, .001);
  EXPECT_NEAR(at(512)[0] * 0x1p-24, .5 * own, .001);
  EXPECT_NEAR(at(512)[3] * 0x1p-24, .5, .002);
  // One tap on the rim, four inside, three clear.
  EXPECT_NEAR(at(496)[3] * 0x1p-24, .625, .002);
  EXPECT_GT(at(496)[0] * 0x1p-24, .625 * own + .02);
}

// Colours that change within few pixels of a wide edge go round a disc evenly, not along the sides of a polygon.
TEST(Edge, ANarrowRimIsRound) {
  constexpr double kFar = 200, kSoft = 120, kAt = .45;
  std::vector<scene::Vec2> disc;
  for (int k = 0; k < 720; ++k) disc.push_back({float(W / 2 + kFar * std::cos(k * M_PI / 360)), float(H / 2 + kFar * std::sin(k * M_PI / 360))});
  scene::EdgeUse e;
  e.softness = kSoft;
  e.stops = scene::make_stop_list({{0, {0, 0, 0, 1}}, {kAt - .02f, {0, 0, 0, 1}}, {kAt + .02f, {1, 1, 1, 1}}, {1, {1, 1, 1, 1}}}, schema::Interpolation::Encoded, false);
  std::vector<std::pair<double, double>> rim;
  for (int part = 0; part < 36; ++part) {  // the disc turned past the frame: each time another piece of its rim
    Outline turned{disc};
    const double a = part * .021, c = std::cos(a), s = std::sin(a);
    for (auto& p : turned[0]) {
      const double x = p[0] - W / 2., y = p[1] - H / 2.;
      p = {float(W / 2. + c * x - s * y - kFar), float(H / 2. + s * x + c * y)};
    }
    const auto out = shoot(shape(turned, e));
    for (int x = 0; x < W; ++x) rim.push_back({W / 2. - (x + .5), out[size_t(H / 2) * W + x][0]});
  }
  for (const auto& [x, v] : rim) {
    double lo = v, hi = v;
    for (const auto& [y, u] : rim)
      if (y == x) lo = std::min(lo, u), hi = std::max(hi, u);
    EXPECT_LT(hi - lo, .03) << x;
  }
}

// Grain turns a soft edge into one of grains: harder, with the same mean along it.
TEST(Edge, GrainKeepsTheMean) {
  const Outline half_plane{{{-900, -900}, {float(kX), -900}, {float(kX), 900}, {-900, 900}}};
  scene::EdgeUse e;
  e.softness = 40;
  const auto plain = shoot(shape(half_plane, e), testing::scene_images);
  e.grain = scene::make_grain({testing::scene_image(6), {1, 0, 0, 1, 0, 0}, schema::Spread::Repeat, schema::Spread::Repeat, 1, {}});
  const auto grained = shoot(shape(half_plane, e), testing::scene_images);
  double change = 0;
  for (size_t i = 0; i < plain.size(); ++i) change = std::max(change, std::fabs(plain[i][3] - grained[i][3]));
  EXPECT_GT(change, .2);
  for (int y = 0; y < H; ++y) { EXPECT_NEAR(grained[size_t(y) * W + int(kX) - 25][3], 1, 1e-3); EXPECT_NEAR(grained[size_t(y) * W + int(kX) + 25][3], 0, 1e-3); }
}

// Grain between a gradient's colours: at the stops as it was, and at strength 1 of the two colours alone about a pixel.
TEST(Gradient, GrainLeavesTheStops) {
  scene::Draw2 d = shape({{{-9, -9}, {W + 9.f, -9}, {W + 9.f, H + 9.f}, {-9, H + 9.f}}}, {});
  d.edge = nullptr, d.color = {0, 0, 0, 1}, d.paint = scene::PaintKind::Linear;
  scene::Gradient g;
  g.stops = scene::make_stop_list({{0, {1, 0, 0, 1}}, {.5, {0, 1, 0, 1}}, {.5, {0, 0, 1, 1}}, {1, {1, 1, 1, 1}}}, schema::Interpolation::Encoded, false);
  g.to = {double(W), 0};
  const auto painted = [&](double strength) {
    g.grain = scene::make_grain({testing::scene_image(6), {1, 0, 0, 1, 0, 0}, schema::Spread::Repeat, schema::Spread::Repeat, strength, {}});
    d.gradient = std::make_shared<scene::Gradient>(g);
    return shoot(d, testing::scene_images);
  };
  const auto plain = painted(0), some = painted(.5), all = painted(1);
  double change = 0, between = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      change = std::max(change, std::fabs(double(plain[i][1]) - some[i][1]));
      const auto& c = all[i];
      if (x < W / 2) {
        EXPECT_NEAR(c[0] + c[1], 1, 1e-4);
        EXPECT_EQ(c[2], 0);
        between += c[0] > .05 && c[0] < .95;
      } else {
        EXPECT_NEAR(c[2], 1, 1e-4);
        EXPECT_NEAR(c[0], c[1], 1e-6);
      }
    }
  EXPECT_GT(change, .1);
  EXPECT_LT(between, .25 * W / 2 * H);
}
}  // namespace
}  // namespace palladion::render::coverage2d
