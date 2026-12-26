// The paint function against closed forms in binary64: the coordinate solved from its equation, the colours by their
// definition, and at hard stops the mean over the pixel's extent, integrated finely.
#include "palladion/render/coverage2d/paint.h"
#include "tiles_told.h"
#include "palladion/render/coverage2d/transfer.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <tuple>

#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d {
namespace {

using scene::GradientStop;
using D4 = std::array<double, 4>;
constexpr double kQuarter = .25 / 1023;

double lin(double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
double enc(double v) { return v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055; }

std::shared_ptr<const scene::StopList> stops(std::vector<GradientStop> s, schema::Interpolation space = schema::Interpolation::Encoded,
                                             bool premultiplied = false) {
  return scene::make_stop_list(std::move(s), space, premultiplied);
}

D4 premultiplied(const scene::Vec4& c) { return {double(c[0]) * c[3], double(c[1]) * c[3], double(c[2]) * c[3], c[3]}; }

// The colour at t in [0, 1] of a list in encoded or linear values.
D4 colour(const scene::StopList& l, double t) {
  const auto& s = l.stops;
  if (t < s.front().place) return premultiplied(s.front().color);
  size_t i = s.size() - 1;
  while (i > 0 && s[i].place > t) --i;
  if (i + 1 == s.size()) return premultiplied(s.back().color);
  const double u = (t - s[i].place) / (double(s[i + 1].place) - s[i].place);
  const auto &a = s[i].color, &b = s[i + 1].color;
  const double alpha = a[3] + (double(b[3]) - a[3]) * u;
  D4 r{0, 0, 0, alpha};
  for (size_t k = 0; k < 3; ++k) {
    const bool linear = l.interpolation == schema::Interpolation::Linear;
    double x = linear ? lin(a[k]) : a[k], y = linear ? lin(b[k]) : b[k];
    if (l.premultiplied) x *= a[3], y *= b[3];
    double v = x + (y - x) * u;
    if (l.premultiplied) v = alpha > 0 ? v / alpha : 0;
    r[k] = (linear ? enc(v) : v) * alpha;
  }
  return r;
}
D4 spread(const scene::Gradient& g, double t) {
  if (g.spread == schema::Spread::Pad) t = std::clamp(t, -1., 2.);
  else if (g.spread == schema::Spread::Repeat) t -= std::floor(t);
  else {
    t = std::fmod(std::fabs(t), 2);
    if (t > 1) t = 2 - t;
  }
  return colour(*g.stops, t);
}

// t at a point in the gradient's own coordinates, by its equation; none where nothing is painted.
std::optional<double> coordinate(const scene::Gradient& g, bool radial, double x, double y) {
  const double dx = g.to[0] - g.from[0], dy = g.to[1] - g.from[1], px = x - g.from[0], py = y - g.from[1];
  if (!radial) return (px * dx + py * dy) / (dx * dx + dy * dy);
  const double dr = g.to_radius - g.from_radius, a = dx * dx + dy * dy - dr * dr, b = px * dx + py * dy + g.from_radius * dr,
               c = px * px + py * py - g.from_radius * g.from_radius, root = b * b - a * c;
  if (root < 0) return std::nullopt;
  std::optional<double> best;
  for (const double t : {(b + std::sqrt(root)) / a, (b - std::sqrt(root)) / a})
    if (g.from_radius + t * dr >= 0 && (!best || t > *best)) best = t;
  return best;
}

struct Case {
  scene::Gradient g;
  bool radial;
  scene::Affine2d px;  // its geometry to pixels
};
struct Expected {
  D4 mean;
  D4 centre;
};
std::optional<double> at(const Case& c, double x, double y) {
  const auto& m = c.px;
  const double det = m[0] * m[3] - m[1] * m[2], u = x - m[4], v = y - m[5];
  return coordinate(c.g, c.radial, (m[3] * u - m[2] * v) / det, (m[0] * v - m[1] * u) / det);
}
std::optional<Expected> expected(const Case& c, int x, int y, const C4& got) {
  const auto t = at(c, x + .5, y + .5);
  if (!t) return std::nullopt;
  const auto across = [&](double dx, double dy) {
    const auto a = at(c, x + .5 + dx, y + .5 + dy), b = at(c, x + .5 - dx, y + .5 - dy);
    return a && b ? *a - *b : a ? 2 * (*a - *t) : b ? 2 * (*t - *b) : 0;
  };
  const double w = std::hypot(across(.5, 0), across(0, .5));
  Expected e{{}, spread(c.g, *t)};
  double off = 0;
  for (size_t k = 0; k < 4; ++k) off = std::max(off, std::fabs(got[k] * 0x1p-24 - e.centre[k]));
  if (off < kQuarter) return e.mean = e.centre, e;  // the integral takes long
  constexpr int kSteps = 4000;
  for (int i = 0; i < kSteps; ++i) {
    const D4 v = spread(c.g, *t + w * ((i + .5) / kSteps - .5));
    for (size_t k = 0; k < 4; ++k) e.mean[k] += v[k] / kSteps;
  }
  return e;
}

scene::Draw2 draw_of(const Case& c, float opacity = 1) {
  scene::Draw2 d;
  d.paint = c.radial ? scene::PaintKind::Radial : scene::PaintKind::Linear;
  d.gradient = std::make_shared<scene::Gradient>(c.g);
  d.color = {0, 0, 0, 1};
  d.opacity = opacity;
  return d;
}

struct Worst {
  double off = 0;
  int x = 0, y = 0;
};
// The most a pixel is from what is expected: the centre's colour, or the mean, whichever is nearer.
Worst worst(const Case& c, int width, int height, int step = 1, std::optional<double> but = {}) {  // but beside that place
  std::vector<PlacedGradient> placed;
  const Paint p = paint_of(draw_of(c), c.px, width, height, placed);
  Worst w;
  for (int y = 0; y < height; y += step)
    for (int x = 0; x < width; x += step) {
      if (but && std::fabs(at(c, x + .5, y + .5).value_or(9) - *but) < 1. / 64) continue;
      const C4 got = colour_at(p, placed, x, y);
      const auto e = expected(c, x, y, got);
      double mean = 0, centre = 0;
      for (size_t k = 0; k < 4; ++k) {
        mean = std::max(mean, std::fabs(got[k] * 0x1p-24 - (e ? e->mean[k] : 0)));
        centre = std::max(centre, std::fabs(got[k] * 0x1p-24 - (e ? e->centre[k] : 0)));
      }
      if (std::min(mean, centre) > w.off) w = {std::min(mean, centre), x, y};
    }
  return w;
}

const std::vector<GradientStop> kSky{{0, {.05f, .1f, .4f, 1}}, {.4f, {.7f, .3f, .5f, 1}}, {1, {1, .9f, .5f, 1}}};
const std::vector<GradientStop> kBands{{0, {1, 0, 0, 1}}, {.3f, {1, 0, 0, 1}}, {.3f, {0, .5f, 1, 1}}, {.7f, {0, .5f, 1, 1}}, {.7f, {1, 1, 1, .5f}}, {1, {0, 0, 0, 0}}};

scene::Gradient linear(std::shared_ptr<const scene::StopList> s, double x0, double y0, double x1, double y1,
                       schema::Spread spread = schema::Spread::Pad) {
  scene::Gradient g;
  g.stops = std::move(s), g.spread = spread, g.from = {x0, y0}, g.to = {x1, y1};
  return g;
}
scene::Gradient radial(std::shared_ptr<const scene::StopList> s, double fx, double fy, double fr, double cx, double cy, double r,
                       schema::Spread spread = schema::Spread::Pad) {
  auto g = linear(std::move(s), fx, fy, cx, cy, spread);
  g.from_radius = fr, g.to_radius = r;
  return g;
}

TEST(CoveragePaint, ASmoothLinearGradientIsItsColoursAtThePixelsCentre) {
  for (const auto space : {schema::Interpolation::Encoded, schema::Interpolation::Linear})
    for (const bool premultiplied : {false, true}) {
      auto list = kSky;
      list.back().color[3] = .3f;
      const Case c{linear(stops(list, space, premultiplied), 10, 20, 300, 160), false, {1, 0, 0, 1, 0, 0}};
      const auto w = worst(c, 320, 180, 1, .4);
      EXPECT_LT(w.off, kQuarter) << w.x << " " << w.y;
      const auto corner = worst(c, 320, 180);  // which the cell of a stop cuts
      EXPECT_LT(corner.off, 1. / 1023) << corner.x << " " << corner.y;
    }
}

TEST(CoveragePaint, AReflectedCornerIsItsCentresColourUntilTheEyeSeesIt) {
  // Black to white and back: a pixel's mean at the corner is under a code off from 64 pixels a stretch on.
  for (const auto& [length, rare] : {std::pair{50., true}, {70., false}, {400., false}}) {
    const Case c{linear(stops({{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}}), 10, 0, 10 + length, 0, schema::Spread::Reflect), false, {1, 0, 0, 1, 0, 0}};
    std::vector<PlacedGradient> placed;
    EXPECT_EQ((paint_of(draw_of(c), c.px, 640, 8, placed).what & PAINT_RARE) != 0, rare) << length;
    EXPECT_LT(worst(c, 640, 8).off, 1. / 255) << length;
  }
}

TEST(CoveragePaint, AHardStopIsAveragedOverThePixel) {
  // Under a turn, a stretch and a shear, in every spread, and squeezed to a few pixels a period.
  for (const auto s : {schema::Spread::Pad, schema::Spread::Reflect, schema::Spread::Repeat})
    for (const double size : {1., .1, .02, .004}) {
      const Case c{linear(stops(kBands), 40, 0, 240, 30, s), false, {.9 * size, .3 * size, -.5 * size, 1.1 * size, 61.3, 20.7}};
      const auto w = worst(c, 200, 120);
      EXPECT_LT(w.off, .3 / 255) << "spread " << int(s) << " size " << size << " at " << w.x << " " << w.y;
    }
}

TEST(CoveragePaint, RadialGradients) {
  struct Circles {
    const char* name;
    double fx, fy, fr, cx, cy, r;
  };
  for (const auto& k : {Circles{"concentric", 100, 60, 0, 100, 60, 50}, Circles{"a ring", 100, 60, 20, 100, 60, 50}, Circles{"inwards", 100, 60, 50, 100, 60, 20},
                        Circles{"focal", 120, 70, 0, 100, 60, 50}, Circles{"focal ring", 110, 65, 10, 100, 60, 50}, Circles{"focal inwards", 100, 60, 50, 110, 65, 10},
                        Circles{"outside", 180, 60, 0, 100, 60, 40}, Circles{"outside, both", 40, 40, 10, 140, 80, 30}, Circles{"outside, shrinking", 40, 40, 30, 140, 80, 10},
                        Circles{"equal", 60, 40, 20, 140, 80, 20}})
    for (const auto s : {schema::Spread::Pad, schema::Spread::Reflect, schema::Spread::Repeat})
      for (const auto& list : {kSky, kBands}) {
        const Case c{radial(stops(list), k.fx, k.fy, k.fr, k.cx, k.cy, k.r, s), true, {1.2, .2, -.3, .8, 12.4, 3.1}};
        std::vector<PlacedGradient> placed;
        const Paint p = paint_of(draw_of(c), c.px, 200, 120, placed);
        ASSERT_EQ(p.kind(), PAINT_RADIAL) << k.name;
        // Near the edge of what is painted, and near a focal point, t bends within a pixel and the extent is an
        // estimate of its own: leave those pixels out, and count that they are few.
        size_t off = 0, seen = 0;
        double most = 0;
        for (int y = 0; y < 120; ++y)
          for (int x = 0; x < 200; ++x) {
            const C4 got = colour_at(p, placed, x, y);
            const auto e = expected(c, x, y, got);
            double mean = 0, centre = 0;
            for (size_t i = 0; i < 4; ++i) {
              mean = std::max(mean, std::fabs(got[i] * 0x1p-24 - (e ? e->mean[i] : 0)));
              centre = std::max(centre, std::fabs(got[i] * 0x1p-24 - (e ? e->centre[i] : 0)));
            }
            ++seen;
            if (std::min(mean, centre) > .5 / 255) ++off, most = std::max(most, std::min(mean, centre));
          }
        EXPECT_LE(off, seen / 500) << k.name << " spread " << int(s) << " bands " << (list.size() == kBands.size()) << " most " << most;
      }
}

TEST(CoveragePaint, CirclesNearlyAlike) {
  const auto at = [](const Case& c, int x, int y) {
    std::vector<PlacedGradient> placed;
    const Paint p = paint_of(draw_of(c), c.px, 200, 200, placed);
    return colour_at(p, placed, x, y);
  };
  const scene::Affine2d one{1, 0, 0, 1, 0, 0};
  const auto list = stops({{0, {1, 0, 0, 1}}, {1, {0, 0, 1, 1}}});
  // A ring far narrower than a pixel is an edge between the two ends' colours, whichever circle is the larger.
  for (const double width : {1e-3, 1e-5, -1e-3, -1e-5}) {
    const Case c{radial(list, 100, 100, 50, 100, 100, 50 + width), true, one};
    const C4 inner = at(c, 100, 100), outer = at(c, 10, 100);
    EXPECT_EQ(inner, width > 0 ? (C4{1 << 24, 0, 0, 1 << 24}) : (C4{0, 0, 1 << 24, 1 << 24})) << width;
    EXPECT_EQ(outer, width > 0 ? (C4{0, 0, 1 << 24, 1 << 24}) : (C4{1 << 24, 0, 0, 1 << 24})) << width;
  }
  // Two circles beside one another whose radii differ by a hair show what equal ones do.
  const Case same{radial(list, 40, 100, 20, 140, 100, 20), true, one};
  for (const double more : {1e-9, 3e-7, 1e-5}) {
    const Case c{radial(list, 40, 100, 20, 140, 100, 20 + more), true, one};
    for (const auto& [x, y] : {std::pair{60, 100}, {90, 85}, {120, 118}, {90, 130}})
      for (size_t k = 0; k < 4; ++k) EXPECT_NEAR(at(c, x, y)[k] * 0x1p-24, at(same, x, y)[k] * 0x1p-24, 1e-4) << more << " at " << x << " " << y;
  }
}

// Pools of light, and shades that begin somewhere: the tiles where they show nothing are told.
TEST(CoveragePaint, TilesAreToldWhereAGradientShowsNothing) {
  std::mt19937 rng(3);
  const auto within = [&](double a, double b) { return a + (b - a) * double(rng()) / 4294967296.; };
  const std::vector<std::vector<GradientStop>> lists{
      {{0, {1, 1, 1, 1}}, {.6f, {1, .8f, .2f, .3f}}, {1, {1, .8f, .2f, 0}}},
      {{0, {0, 0, 0, 0}}, {.5f, {0, 0, 0, 0}}, {1, {0, 0, .1f, .4f}}},
      {{0, {1, 0, 0, 0}}, {.3f, {1, 0, 0, 0}}, {.3f, {0, 1, 0, 1}}, {.6f, {0, 1, 0, 1}}, {.6f, {0, 0, 1, 0}}},
      {{0, {1, 1, 1, 1}}, {.7f, {1, 1, 1, 1e-6f}}, {1, {1, 1, 1, 0}}}};
  Told all;
  for (int k = 0; k < 160; ++k) {
    const auto list = stops(lists[size_t(k) % lists.size()]);
    const double r = std::exp2(within(-2, 8)), x = within(-50, 370), y = within(-50, 290), turn = within(0, 7);
    Case c{k % 3 ? radial(list, k % 2 ? 0 : .3 * r, 0, k % 5 ? 0 : .2 * r, 0, 0, r, k % 13 ? schema::Spread::Pad : schema::Spread::Repeat) : linear(list, 0, 0, r, .3 * r), k % 3 != 0,
           {std::cos(turn), std::sin(turn), -.4 * std::sin(turn), .4 * std::cos(turn), x, y}};
    std::vector<PlacedGradient> placed;
    const Paint p = paint_of(draw_of(c), c.px, 320, 240, placed);
    all.look(p, Paints({}, placed), 320, 240);
    if (HasFailure()) FAIL() << "at gradient " << k;
  }
  EXPECT_GT(all.told[1], .7 * all.are[1]);
  EXPECT_GT(all.told[1], 5000);
}

TEST(CoveragePaint, ATileOfAGradientIsEvenWhereNoPixelNeedsItsStops) {
  size_t even = 0, other = 0;
  for (const auto s : {schema::Spread::Pad, schema::Spread::Reflect, schema::Spread::Repeat})
    for (const bool round : {false, true})
      for (const double size : {1., .4, 3.}) {
        const auto g = round ? radial(stops(kBands), 100, 60, 10, 100, 60, 120, s) : linear(stops(kBands), 40, 0, 240, 30, s);
        const Case c{g, round, {.9 * size, .3 * size, -.5 * size, 1.1 * size, 61.3, 20.7}};
        std::vector<PlacedGradient> placed;
        const Paint p = paint_of(draw_of(c), c.px, 640, 480, placed);
        if (p.kind() != PAINT_LINEAR && p.kind() != PAINT_RADIAL) continue;
        ASSERT_TRUE(p.what & PAINT_RARE);
        // The same with stops of no colour: a pixel that is not its centre's cell shows it.
        std::vector<PlacedGradient> without = placed;
        auto list = std::make_shared<ColourList>(*placed[p.gradient].list);
        const size_t from = LIST_HEADER + (size_t(4) << list->bits);
        for (uint32_t i = 0; i < list->entries(); ++i)
          for (size_t k = ENTRY_COLOR; k < ENTRY_WORDS; ++k) list->words[from + i * ENTRY_WORDS + k] = 0;
        for (size_t k = 0; k < 4; ++k) list->words[LIST_MEAN + k] = 0;
        without[p.gradient].list = list;
        for (uint32_t ty = 0; ty < 30; ++ty)
          for (uint32_t tx = 0; tx < 40; ++tx) {
            const bool is = even_gradient(p.what, placed[p.gradient], tx, ty);
            ++(is ? even : other);
            for (uint32_t q = 0; is && q < 256; ++q)
              ASSERT_EQ(colour_at(p, placed, int(16 * tx + q % 16), int(16 * ty + q / 16)), colour_at(p, without, int(16 * tx + q % 16), int(16 * ty + q / 16))) << tx << " " << ty;
          }
      }
  EXPECT_GT(even, 2000u);
  EXPECT_GT(other, 2000u);
}

TEST(CoveragePaint, AListIsMadeOnceHoweverManyThereAre) {
  std::vector<std::shared_ptr<const scene::StopList>> many;
  std::vector<std::shared_ptr<const ColourList>> made;
  for (int i = 0; i < 1000; ++i) many.push_back(stops({{0, {float(i) / 1000, 0, 0, 1}}, {1, {0, 0, 1, 1}}}));
  for (const auto& l : many) made.push_back(colour_list(*l, schema::Spread::Pad));
  for (size_t i = 0; i < many.size(); ++i) EXPECT_EQ(colour_list(*many[i], schema::Spread::Pad), made[i]);
  EXPECT_NE(colour_list(*many[3], schema::Spread::Repeat), made[3]);
}

TEST(CoveragePaint, ExactEdges) {
  // A vertical edge a quarter into a pixel.
  const Case c{linear(stops({{.5f, {0, 0, 0, 1}}, {.5f, {1, 1, 1, 1}}}), 0, 0, 200.5, 0), false, {1, 0, 0, 1, 0, 0}};
  std::vector<PlacedGradient> placed;
  const Paint p = paint_of(draw_of(c), c.px, 200, 100, placed);
  EXPECT_TRUE(p.opaque());
  EXPECT_EQ(colour_at(p, placed, 99, 7), (C4{0, 0, 0, 1 << 24}));
  EXPECT_NEAR(colour_at(p, placed, 100, 7)[0] * 0x1p-24, .75, 1e-4);
  EXPECT_EQ(colour_at(p, placed, 101, 7), (C4{1 << 24, 1 << 24, 1 << 24, 1 << 24}));
}

TEST(CoveragePaint, AtOnceFarAndNear) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<double> u(-1, 1);
  // Any size and place: nothing overflows, an opaque list stays opaque, and no colour exceeds its alpha.
  for (int i = 0; i < 3000; ++i) {
    const bool round = i % 2;
    const auto s = schema::Spread(i % 3);
    const double size = std::exp2(u(rng) * 40), far = std::exp2(u(rng) * 30);
    const auto list = i % 5 ? stops(kSky) : stops(kBands);
    Case c{round ? radial(list, u(rng), u(rng), i % 7 ? 0 : .1, u(rng), u(rng), .5 + u(rng) * .4, s) : linear(list, u(rng), u(rng), u(rng), u(rng), s), round,
           {size * u(rng), size * u(rng), size * u(rng), size * u(rng), far * u(rng), far * u(rng)}};
    std::vector<PlacedGradient> placed;
    const Paint p = paint_of(draw_of(c), c.px, 3840, 2160, placed);
    for (int k = 0; k < 40; ++k) {
      const C4 got = colour_at(p, placed, int(rng() % 3856), int(rng() % 2176));
      std::string words;
      if (!placed.empty()) for (const float f : placed[0].form) words += std::to_string(f) + " ";
      if (!placed.empty()) for (const uint32_t w : placed[0].place) words += std::to_string(w) + " ";
      ASSERT_LE(std::max({got[0], got[1], got[2]}), got[3]) << i << " kind " << p.kind() << " place " << words << " size " << size << " far " << far;
      ASSERT_LE(got[3], 1u << 24) << i;
      if (p.opaque()) { ASSERT_EQ(got[3], 1u << 24) << i; }
    }
  }
}

TEST(CoveragePaint, WhatShowsOneColourIsSolid) {
  const scene::Affine2d one{1, 0, 0, 1, 0, 0};
  const auto kind = [&](const Case& c) {
    std::vector<PlacedGradient> placed;
    const Paint p = paint_of(draw_of(c), c.px, 100, 100, placed);
    EXPECT_EQ(placed.empty(), p.kind() == PAINT_SOLID);
    return p;
  };
  const auto last = kSky.back().color;
  const Paint none = kind({linear(stops(kSky), 5, 5, 5, 5), false, one});
  EXPECT_EQ(none.kind(), PAINT_SOLID);
  EXPECT_NEAR(none.color[1], last[1], 1e-6);
  EXPECT_NEAR(kind({radial(stops(kSky), 5, 5, 0, 5, 5, 0), true, one}).color[2], last[2], 1e-6);
  EXPECT_EQ(kind({radial(stops(kSky), 5, 5, 3, 5, 5, 3), true, one}).color[3], 0);  // the start circle is the end circle
  EXPECT_NEAR(kind({linear(stops(kSky), -500, 0, -400, 0), false, one}).color[2], last[2], 1e-6);
  EXPECT_NEAR(kind({linear(stops(kSky), 500, 0, 700, 0), false, one}).color[2], kSky[0].color[2], 1e-6);
  EXPECT_EQ(kind({linear(stops(kSky), 0, 0, 100, 0), false, one}).kind(), PAINT_LINEAR);
}

// The W3C document's formulas on straight colours, over any alpha.
double straight_blend(uint32_t mode, double b, double s) {
  switch (mode) {
    case BLEND_SCREEN: return b + s - b * s;
    case BLEND_MULTIPLY: return b * s;
    case BLEND_DARKEN: return std::min(b, s);
    case BLEND_LIGHTEN: return std::max(b, s);
    case BLEND_OVERLAY: return b <= .5 ? 2 * b * s : 1 - 2 * (1 - b) * (1 - s);
    case BLEND_SOFT_LIGHT: {
      if (s <= .5) return b - (1 - 2 * s) * b * (1 - b);
      const double d = b <= .25 ? ((16 * b - 12) * b + 4) * b : std::sqrt(b);
      return b + (2 * s - 1) * (d - b);
    }
    case BLEND_COLOR_DODGE: return b == 0 ? 0 : s >= 1 ? 1 : std::min(1., b / (1 - s));
    case BLEND_COLOR_BURN: return b >= 1 ? 1 : s == 0 ? 0 : 1 - std::min(1., (1 - b) / s);
    case BLEND_HARD_LIGHT: return s <= .5 ? 2 * b * s : 1 - 2 * (1 - b) * (1 - s);
    case BLEND_DIFFERENCE: return std::abs(b - s);
    case BLEND_EXCLUSION: return b + s - 2 * b * s;
    default: return s;
  }
}
using D3 = std::array<double, 3>;
D3 straight_blend(uint32_t mode, const D3& b, const D3& s) {
  const auto lum = [](const D3& c) { return .3 * c[0] + .59 * c[1] + .11 * c[2]; };
  const auto sat = [](const D3& c) { return std::ranges::max(c) - std::ranges::min(c); };
  const auto set_lum = [&](D3 c, double l) {
    const double d = l - lum(c);
    for (double& v : c) v += d;
    const double n = std::ranges::min(c), x = std::ranges::max(c), at = lum(c);
    if (n < 0) for (double& v : c) v = at + (v - at) * at / (at - n);
    if (x > 1) for (double& v : c) v = at + (v - at) * (1 - at) / (x - at);
    return c;
  };
  const auto set_sat = [&](D3 c, double by) {
    const double n = std::ranges::min(c), of = sat(c);
    for (double& v : c) v = of > 0 ? (v - n) * by / of : 0;
    return c;
  };
  switch (mode) {
    case BLEND_HUE: return set_lum(set_sat(s, sat(b)), lum(b));
    case BLEND_SATURATION: return set_lum(set_sat(b, sat(s)), lum(b));
    case BLEND_COLOR: return set_lum(s, lum(b));
    case BLEND_LUMINOSITY: return set_lum(b, lum(s));
    default: return {straight_blend(mode, b[0], s[0]), straight_blend(mode, b[1], s[1]), straight_blend(mode, b[2], s[2])};
  }
}
TEST(CoveragePaint, Blends) {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> u(0, 1);
  const auto pick = [&](int i) { return i % 4 == 0 ? 1. : i % 4 == 1 ? 0. : u(rng); };
  for (int i = 0; i < 20000; ++i)
    for (uint32_t mode = BLEND_NORMAL; mode < BLEND_MODES; ++mode) {
      const double ab = pick(int(rng())), as = pick(int(rng()));
      C4 below{0, 0, 0, tier0::to_fixed(float(ab))}, top{0, 0, 0, tier0::to_fixed(float(as))};
      std::array<double, 3> cb, cs;
      for (size_t k = 0; k < 3; ++k) {
        cb[k] = pick(int(rng())), cs[k] = pick(int(rng()));
        below[k] = std::min(tier0::to_fixed(float(cb[k] * ab)), below[3]), top[k] = std::min(tier0::to_fixed(float(cs[k] * as)), top[3]);
      }
      if (mode > BLEND_ATOP)  // the colours as they are held: a dodge turns their last bit into much
        for (size_t k = 0; k < 3; ++k) cb[k] = below[3] ? double(below[k]) / below[3] : 0, cs[k] = top[3] ? double(top[k]) / top[3] : 0;
      const C4 got = blend(mode, below, top);
      const D3 mixed = straight_blend(mode, cb, cs);
      const double tight = mode == BLEND_SOFT_LIGHT && ab < .01 ? 1e-4 : 2e-6;
      for (size_t k = 0; k < 3; ++k) {
        const double want = mode == BLEND_PLUS || mode == BLEND_PLUS_LIGHTER ? std::min(1., cb[k] * ab + cs[k] * as)
                            : mode == BLEND_ATOP ? cs[k] * as * ab + cb[k] * ab * (1 - as)
                                               : cs[k] * as * (1 - ab) + cb[k] * ab * (1 - as) + as * ab * mixed[k];
        ASSERT_NEAR(got[k] * 0x1p-24, want, tight) << "mode " << mode << " below " << cb[k] << "," << ab << " top " << cs[k] << "," << as;
      }
      ASSERT_NEAR(got[3] * 0x1p-24, BLEND_KEEPS(mode) ? ab : mode == BLEND_PLUS_LIGHTER ? std::min(1., as + ab) : as + ab - as * ab, 1e-6);
    }
}

// Colours that pass white, in units of kAboveWhite: up to white what a flat step blends, and past it C4's rule. A formula
// takes what of each colour lies up to white, and the rest is added; of the colour below, under overlay and soft light, as
// far as what lies above lets it through or is itself.
TEST(CoveragePaint, BlendsAboveWhite) {
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> u(0, 1);
  const auto unit = [&](double c) { return tier0::to_fixed(float(c / kAboveWhite)); };
  for (int i = 0; i < 20000; ++i)
    for (uint32_t mode = BLEND_NORMAL; mode < BLEND_MODES; ++mode) {
      const bool bright = i % 2;
      const double ab = i % 3 ? u(rng) : 1, as = i % 5 ? u(rng) : 1, most = bright ? 4 : 1;
      C4 below{0, 0, 0, tier0::to_fixed(float(ab))}, top{0, 0, 0, tier0::to_fixed(float(as))}, flat_below = below, flat_top = top;
      std::array<double, 3> cb, cs;  // premultiplied
      for (size_t k = 0; k < 3; ++k) {
        cb[k] = most * u(rng) * ab, cs[k] = most * u(rng) * as;
        below[k] = unit(cb[k]), top[k] = unit(cs[k]);
        flat_below[k] = std::min(tier0::to_fixed(float(std::min(cb[k], 1.))), flat_below[3]), flat_top[k] = std::min(tier0::to_fixed(float(std::min(cs[k], 1.))), flat_top[3]);
      }
      const C4 got = blend(BLEND_ABOVE(mode), below, top), flat = blend(mode, flat_below, flat_top);
      ASSERT_EQ(got[3], flat[3]);
      ASSERT_EQ(blend(BLEND_ABOVE(mode), below, C4{}), below) << "mode " << mode;  // the kernels leave out what paints nothing
      // Of a colour held 64 times lower: so many of its steps, which a dodge or a short way between channels makes larger.
      const double tight = mode == BLEND_SOFT_LIGHT && ab < .01 ? 2e-2 : mode == BLEND_SOFT_LIGHT ? 1e-3 : 4e-5;
      D3 held_b, held_s;
      const auto cut = [](uint32_t c, uint32_t a) { return (c << ABOVE_BITS) + 64 >= a ? 1. : double(c << ABOVE_BITS) / a; };
      for (size_t k = 0; k < 3; ++k) {
        held_b[k] = mode > BLEND_ATOP && mode != BLEND_DIFFERENCE ? cut(below[k], below[3]) : std::min(cb[k], ab) / ab;
        held_s[k] = mode > BLEND_ATOP && mode != BLEND_DIFFERENCE ? cut(top[k], top[3]) : std::min(cs[k], as) / as;
      }
      const D3 mixed = straight_blend(mode, held_b, held_s);
      for (size_t k = 0; k < 3; ++k) {
        const double have = got[k] * 0x1p-24 * kAboveWhite;
        if (!bright && mode != BLEND_PLUS && !BLEND_FURTHER(mode)) ASSERT_NEAR(have, flat[k] * 0x1p-24, tight) << "mode " << mode;
        const double b0 = std::min(cb[k], ab), s0 = std::min(cs[k], as), rb = cb[k] - b0, rs = cs[k] - s0;
        double want = 0;
        switch (mode) {
          case BLEND_NORMAL: want = cs[k] + cb[k] * (1 - as); break;
          case BLEND_PLUS: want = cs[k] + cb[k]; break;
          case BLEND_PLUS_LIGHTER: want = std::min(s0 + b0, 1.) + rs + rb; break;
          case BLEND_ATOP: want = cs[k] * ab + cb[k] * (1 - as); break;
          case BLEND_MULTIPLY: want = cs[k] * (1 - ab) + cb[k] * (1 - as) + cs[k] * cb[k]; break;
          case BLEND_DARKEN: want = cs[k] * (1 - ab) + cb[k] * (1 - as) + std::min(cs[k] * ab, cb[k] * as); break;
          case BLEND_LIGHTEN: want = cs[k] * (1 - ab) + cb[k] * (1 - as) + std::max(cs[k] * ab, cb[k] * as); break;
          case BLEND_DIFFERENCE: want = cs[k] * (1 - ab) + cb[k] * (1 - as) + std::abs(cs[k] * ab - cb[k] * as); break;
          default:
            want = cs[k] * (1 - ab) + cb[k] * (1 - as) + as * ab * mixed[k] + rs * ab + rb * (mode == BLEND_SCREEN ? as : s0);
        }
        ASSERT_NEAR(have, want, tight) << "mode " << mode << " below " << cb[k] << "," << ab << " top " << cs[k] << "," << as;
      }
    }
}

// White is white at every alpha, though a colour held 64 times lower can't say it to the alpha's last bit, and after a
// group's opacity has rounded both: burnt by a channel of none it stays white, and a dodge by it gives white.
TEST(CoveragePaint, WhiteAboveWhiteIsWhiteAtEveryAlpha) {
  std::mt19937 rng(7);
  std::uniform_real_distribution<float> u(0, 1);
  for (int i = 0; i < 20000; ++i) {
    const float alpha = i ? .001f + .999f * u(rng) : .6f;
    const uint32_t opacity = i % 2 ? tier0::to_fixed(u(rng)) : 1u << 24;
    const auto lit = [&](float c, float a) {
      C4 r{};
      for (size_t k = 0; k < 3; ++k) r[k] = tier0::mul_fixed(tier0::to_fixed(c * a / kAboveWhite), opacity);
      r[3] = tier0::mul_fixed(tier0::to_fixed(a), opacity);
      return r;
    };
    const auto flat = [&](float c, float a) {
      const uint32_t all = tier0::mul_fixed(tier0::to_fixed(a), opacity);
      return C4{tier0::mul_fixed(tier0::to_fixed(c * a), opacity), 0, 0, all};
    };
    for (const auto& [mode, below, above] : {std::tuple{BLEND_COLOR_BURN, 1.f, 0.f}, {BLEND_COLOR_BURN, 1.f, .01f}, {BLEND_COLOR_DODGE, .5f, 1.f}, {BLEND_COLOR_DODGE, 0.f, 1.f}}) {
      const float as = i % 3 ? u(rng) : 1;
      const C4 got = blend(BLEND_ABOVE(mode), lit(below, alpha), lit(above, as)), want = blend(mode, flat(below, alpha), flat(above, as));
      ASSERT_NEAR(got[0] * 0x1p-24 * kAboveWhite, want[0] * 0x1p-24, 4e-5) << "mode " << mode << " of " << below << "," << alpha << " by " << above << "," << as << " at " << opacity;
    }
  }
}

// A brightness is a factor on the encoded colour, sRGB's curve taken at it, and leaves the alpha; it reaches a gradient by its
// place, and stops at white in a flat step alone.
TEST(CoveragePaint, ABrightnessIsAFactorOnTheColour) {
  std::vector<PlacedGradient> gradients;
  Paint solid{{.5f, .25f, 0, .5f}, 7, PAINT_SOLID}, dim = solid, flat = solid;
  light_paint(flat, gradients, 1, false);
  EXPECT_EQ(flat.color, solid.color);
  light_paint(dim, gradients, .2f, false);
  EXPECT_FLOAT_EQ(dim.color[0], .5f * encode(.2f));
  EXPECT_EQ(dim.color[3], .5f);
  EXPECT_THROW(light_paint(flat, gradients, 2, false), std::invalid_argument);
  EXPECT_THROW(light_paint(flat, gradients, -1, true), std::invalid_argument);
  Paint lit = solid;
  lit.what |= BLEND_SCREEN << 4;
  light_paint(lit, gradients, 7, true);
  EXPECT_FLOAT_EQ(lit.color[1] * kAboveWhite, .25f * encode(7.f));
  EXPECT_EQ(lit.blend(), BLEND_ABOVE(BLEND_SCREEN));
  Paint blinding = solid;
  light_paint(blinding, gradients, 1e9f, true);
  EXPECT_EQ(blinding.color, solid.color) << "no more than kAboveWhite";
}

}  // namespace
}  // namespace palladion::render::coverage2d
