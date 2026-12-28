// Blurred pictures against closed forms: a rectangle under a Gaussian is a product of two differences of the error
// function, in the rectangle's own axes, whatever the map; its mean over a pixel is taken from 8 x 8 points.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <random>

#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"
#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "paint_scenes.h"
#include "tiles_told.h"

namespace palladion::render::coverage2d {
namespace {

namespace S = palladion::schema;
using scene::Draw2;
using scene::Vec4;

float half(uint32_t h) {
  const uint32_t e = h >> 10 & 31, m = h & 1023;
  return e ? std::ldexp(float(1024 + m), int(e) - 25) : std::ldexp(float(m), -24);
}
std::array<float, 4> pixel(const Overlay& o, int width, int x, int y) {
  const Y5& p = o.pixels[size_t(y) * size_t(width) + size_t(x)];
  return {half(p[0] & 0xffff), half(p[0] >> 16), half(p[1] & 0xffff), half(p[1] >> 16)};
}

Draw2 box(float x0, float y0, float x1, float y1, Vec4 color = {0, 0, 0, 1}) {
  Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = color;
  d.opacity = 1;
  return d;
}
Draw2 soft(std::vector<Draw2> content, std::array<double, 2> sigma, const scene::Affine2d& place, std::optional<Vec4> tint = {},
           S::Interpolation light = S::Interpolation::Encoded, bool inverse = false, const ir::Growth& growth = {}) {
  Draw2 d = box(0, 0, 1, 1);
  if (!inverse) d.geometry = scene::GeometryRef::whole();
  scene::paint_with(d, scene::make_soft_picture(scene::make_picture_content(std::move(content)), sigma, light, tint.has_value(), false, false, growth), place, tint, 1, inverse);
  return d;
}
// A frame whose units are pixels, the origin in its middle, y up.
Overlay draw(std::vector<Draw2> draws, int W, int H, SoftStore* store = nullptr, std::vector<scene::DrawGroup> groups = {}, bool over_scene = false) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {float(W), float(H)};
  v.steps.emplace_back();
  b.view(std::move(v));
  b.overlay_step(std::move(draws), std::nullopt, std::nullopt, std::move(groups), over_scene);
  const CpuFrame frame(b.finish(), W, H, {}, kCurveTolerance, Keys::Write, nullptr, nullptr, store);
  CpuExecutor by;
  return frame.sizes(0, by).finish();
}

double cdf(double x) { return .5 * std::erfc(-x / std::numbers::sqrt2); }
struct Case {
  std::array<double, 4> rect;
  std::array<double, 2> sigma;
  scene::Affine2d m;  // to the frame's units, y up
  ir::Growth growth = {};
  std::array<double, 2> back(double x, double y) const {
    const double det = m[0] * m[3] - m[1] * m[2], X = x - m[4], Y = y - m[5];
    return {(m[3] * X - m[2] * Y) / det, (m[0] * Y - m[1] * X) / det};
  }
  double at(double x, double y) const {  // of the frame
    const auto [u, v] = back(x, y);
    const double by = growth.at(u, v);
    if (!std::isfinite(by)) return 0;
    const auto one = [](double a, double b, double t, double s) { return s > 0 ? cdf((b - t) / s) - cdf((a - t) / s) : double(t >= a && t < b); };
    return one(rect[0], rect[2], u, by * sigma[0]) * one(rect[1], rect[3], v, by * sigma[1]);
  }
  int fine = 8;  // points across a pixel
  double mean(int W, int H, int x, int y) const {
    double sum = 0;
    for (int j = 0; j < 8; ++j)
      for (int i = 0; i < fine; ++i) sum += at(x + (i + .5) / fine - .5 * W, .5 * H - y - (j + .5) / 8);
    return sum / (8 * fine);
  }
};
scene::Affine2d turned(double degrees, double sx, double sy, double e, double f) {
  const double t = degrees * std::numbers::pi / 180, c = std::cos(t), s = std::sin(t);
  return {c * sx, s * sx, -s * sy, c * sy, e, f};
}
// The worst pixel, in codes of 255.
double worst(const Case& c, int W, int H, SoftStore* store = nullptr) {
  const auto& r = c.rect;
  const Overlay got = draw({soft({box(float(r[0]), float(r[1]), float(r[2]), float(r[3]))}, c.sigma, c.m, Vec4{0, 0, 0, 1})}, W, H, store);
  double most = 0;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) most = std::max(most, std::fabs(pixel(got, W, x, y)[3] - c.mean(W, H, x, y)) * 255);
  return most;
}

TEST(Soft, AWideBlurIsTheGaussianWhateverTheMap) {
  SoftStore store;
  for (const double px : {1.25, 2., 5., 12.})
    for (const double degrees : {0., 17., 45., 100.})
      for (const double narrow : {1., .7, .3}) {
        const Case c{{-3.1, -2.2, 4.3, 1.9}, {1, 1}, turned(degrees, px, px * narrow, .37, -1.21)};
        EXPECT_LT(worst(c, 128, 96, &store), narrow * px < .7 ? 3 : 1.5) << px << " px, " << degrees << " degrees, by " << narrow;
      }
  EXPECT_EQ(store.made(), 1u);  // one picture, whatever the camera
}

TEST(Soft, CellsAreOblongWhereTheBlurIs) {
  for (const double degrees : {0., 30.}) EXPECT_LT(worst({{-20, -9, 15, 11}, {6, 2.5}, turned(degrees, 1, 1, .2, .4)}, 128, 96), 1);
}

TEST(Soft, ANarrowBlurIsWithinWhatThePixelsAllow) {
  for (const double degrees : {0., 25.})
    for (const auto& [px, most] : {std::pair{1., 9.5}, {.6, 25.}, {.3, 37.}})
      EXPECT_LT(worst({{-20.3, -9.1, 15.2, 11.4}, {1, 1}, turned(degrees, px, px, .37, .21)}, 96, 64), most) << px << " px, " << degrees << " degrees";
  // Wide along one axis alone.
  EXPECT_LT(worst({{-20, -8, 14, 11}, {9, 0}, turned(0, 1, 1, 0, 0)}, 128, 96), 1);
}

TEST(Soft, NoBlurIsTheContentItself) {
  Draw2 red = box(-10.3f, -7.7f, 12.1f, 5.2f, {1, 0, 0, .5f}), green = box(-3, -3, 20.4f, 9.9f, {0, 1, 0, 1});
  red.transform = {.9f, .3f, -.3f, .9f, 1, 2};
  for (const auto light : {S::Interpolation::Encoded, S::Interpolation::Linear}) {
    const Overlay plain = draw({red, green}, 64, 48), got = draw({soft({red, green}, {0, 0}, {1, 0, 0, 1, 0, 0}, {}, light)}, 64, 48);
    double most = 0;
    for (int y = 0; y < 48; ++y)
      for (int x = 0; x < 64; ++x)
        for (size_t k = 0; k < 4; ++k) most = std::max(most, double(std::fabs(pixel(plain, 64, x, y)[k] - pixel(got, 64, x, y)[k])));
    EXPECT_LT(most * 1023, .6);
  }
}

TEST(Soft, APushMovesNoPixelByTheChangeOfMethod) {
  // From half a pixel to three, 1% a frame: against the ideal, the error may not step by more than 2 codes.
  SoftStore store;
  std::vector<double> before;
  double step = 0;
  for (double px = .5; px < 3; px *= 1.01) {
    const Case c{{-9.1, -6.2, 8.3, 7.9}, {1, 1}, turned(20, px, px, .37, .21)};
    const Overlay got = draw({soft({box(-9.1f, -6.2f, 8.3f, 7.9f)}, c.sigma, c.m, Vec4{0, 0, 0, 1})}, 80, 60, &store);
    std::vector<double> off;
    for (int y = 0; y < 60; ++y)
      for (int x = 0; x < 80; ++x) off.push_back((pixel(got, 80, x, y)[3] - c.mean(80, 60, x, y)) * 255);
    for (size_t i = 0; i < before.size(); ++i) step = std::max(step, px > 1.0 ? std::fabs(off[i] - before[i]) : 0.);
    before = std::move(off);
  }
  EXPECT_LT(step, 2);
}

TEST(Soft, AFlipSqueezesItFlat) {
  // A card's turn about a line, through edge on: of 5 pixels of blur nothing is left along one axis.
  SoftStore store;
  for (const double degrees : {0., 40., 70., 80., 85., 88., 89., 89.9, 95., 150.}) {
    const double by = std::cos(degrees * std::numbers::pi / 180);
    const bool thin = std::fabs(by) < .1;
    const auto card = [&](const scene::Affine2d& m) { return Case{{-20.3, -9.1, 15.2, 11.4}, {1, 1}, m, {}, thin ? 128 : 8}; };
    EXPECT_LT(worst(card({5 * by, 0, 0, 1.6, .37, .21}), thin ? 32 : 256, 64, &store), 1.5) << degrees;
    EXPECT_LT(worst(card(turned(30, 3 * by, 1.6, .37, .21)), thin ? 48 : 192, 96, &store), 3 * std::fabs(by) < .7 ? 3 : 1.5) << degrees << ", turned";
  }
  EXPECT_EQ(store.made(), 1u);  // and it is one picture throughout
}

TEST(Soft, APanHoldsStill) {
  // An eighth of a pixel a frame, over what a pixel's own mean leaves: whole pixels later it is the same picture.
  SoftStore store;
  const auto at = [&](double by, double px) {
    return draw({soft({box(-9.1f, -6.2f, 8.3f, 7.9f), box(-3, -3, 4, 4, {1, .5f, .2f, 1})}, {1, 1}, turned(17, px, px, .37 + by, .21 - by))}, 128, 96, &store);
  };
  for (const double px : {.4, 1.1, 1.6, 4.}) {
    double most = 0;
    for (const double part : {0., .125, .5, .875}) {
      const Overlay a = at(part, px), b = at(part + 3, px);
      for (int y = 0; y < 90; ++y)
        for (int x = 0; x < 120; ++x)
          for (size_t k = 0; k < 4; ++k) most = std::max(most, double(std::fabs(pixel(a, 128, x, y)[k] - pixel(b, 128, x + 3, y + 3)[k])) * 255);
    }
    EXPECT_LT(most, .3) << px;
  }
}

TEST(Soft, InLinearLightItFadesToNothingWithoutAStep) {
  // From a pixel and a half to none, 2% of a pixel a frame.
  std::vector<std::array<float, 4>> before;
  double step = 0;
  for (double px = 1.5; px > -.01; px -= .02) {
    const Overlay got = draw({soft({box(-20.3f, -12.6f, 21.1f, 9.4f, {.1f, .2f, .7f, 1}), box(-7.3f, -6.1f, 8.2f, 14.7f, {1, .8f, 0, 1})}, {std::max(px, 0.), std::max(px, 0.)},
                                   turned(20, 1, 1, .37, .21), {}, S::Interpolation::Linear)}, 64, 48);
    std::vector<std::array<float, 4>> now;
    for (int y = 0; y < 48; ++y)
      for (int x = 0; x < 64; ++x) now.push_back(pixel(got, 64, x, y));
    for (size_t i = 0; i < before.size(); ++i)
      for (size_t k = 0; k < 4; ++k) step = std::max(step, double(std::fabs(now[i][k] - before[i][k])) * 255);
    before = std::move(now);
  }
  EXPECT_LT(step, 6);
}

TEST(Soft, OneInsideAnotherIsOneWiderBlur) {
  const auto inner = [](double s) { return soft({box(-15, -10, 11, 12)}, {s, s}, {1, 0, 0, 1, 0, 0}, Vec4{0, 0, 0, 1}); };
  for (const double s : {3., 1.}) {
    const Overlay got = draw({soft({inner(s)}, {4, 4}, turned(10, 1, 1, 0, 0), Vec4{0, 0, 0, 1})}, 128, 96);
    const Case c{{-15, -10, 11, 12}, {std::hypot(s, 4.), std::hypot(s, 4.)}, turned(10, 1, 1, 0, 0)};
    double most = 0;
    for (int y = 0; y < 96; ++y)
      for (int x = 0; x < 128; ++x) most = std::max(most, std::fabs(pixel(got, 128, x, y)[3] - c.mean(128, 96, x, y)) * 255);
    EXPECT_LT(most, 1.2) << s;
  }
}

TEST(Soft, LinearLightIsMixedBeforeTheMean) {
  // Red and green stripes finer than a cell: their mean in linear light, not the mean of their codes.
  std::vector<Draw2> stripes;
  for (int k = -43; k < 43; ++k) stripes.push_back(box(float(k) * .47f, -20, float(k + 1) * .47f, 20, k & 1 ? Vec4{1, 0, 0, 1} : Vec4{0, 1, 0, 1}));
  const auto middle = [&](S::Interpolation light) { return pixel(draw({soft(stripes, {4, 4}, {1, 0, 0, 1, 0, 0}, {}, light)}, 64, 64), 64, 32, 32); };
  EXPECT_NEAR(middle(S::Interpolation::Linear)[0] * 255, 187.5, 1);
  EXPECT_NEAR(middle(S::Interpolation::Encoded)[0] * 255, 127.5, 1);
}

TEST(Soft, LinearLightIsTheGaussianOfLight) {
  // White beside black, whose code is steepest where there is least light.
  const auto code = [](double v) { return v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055; };
  for (const double px : {1.3, 2., 6.}) {
    const Overlay got = draw({soft({box(-90, -90, 90, 90), box(0, -90, 90, 90, {1, 1, 1, 1})}, {1, 1}, {px, 0, 0, px, .3, 0}, {}, S::Interpolation::Linear)}, 128, 32);
    double most = 0;
    for (int x = 0; x < 128; ++x) {
      double mean = 0;
      for (int k = 0; k < 16; ++k) mean += code(cdf((x + (k + .5) / 16 - 64.3) / px)) / 16;
      most = std::max(most, std::fabs(pixel(got, 128, x, 16)[0] - mean) * 255);
    }
    EXPECT_LT(most, 1) << px;
  }
}

// The most that the alpha at one of the four positions of 3D samples is off, in codes of 255.
double worst_point(const Case& c) {
  const auto& r = c.rect;
  const Overlay got = draw({soft({box(float(r[0]), float(r[1]), float(r[2]), float(r[3]))}, c.sigma, c.m, Vec4{0, 0, 0, 1})}, 96, 64, nullptr, {}, true);
  constexpr std::array<float, 4> kx POINTS_X, ky POINTS_Y;
  double most = 0;
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 96; ++x) {
      const Y5& p = got.pixels[size_t(y) * 96 + size_t(x)];
      for (size_t j = 0; j < 4; ++j) {
        const double alpha = half(p[2 + j / 2] >> (16 * (j % 2)) & 0xffff);
        most = std::max(most, std::fabs(alpha - c.at(x + .5 + double(kx[j]) - 48, 32 - y - .5 - double(ky[j]))) * 255);
      }
    }
  return most;
}

TEST(Soft, OverASceneItsAlphaIsReadAtTheSamples) {
  constexpr std::array<float, 4> kx POINTS_X, ky POINTS_Y;
  for (size_t j = 0; j < 4; ++j) {
    EXPECT_EQ(kx[j] + .5f, tier0::standard_4x()[j].x);
    EXPECT_EQ(ky[j] + .5f, tier0::standard_4x()[j].y);
  }
  const auto at = [](double px, double degrees) { return Case{{-20.3, -9.1, 15.2, 11.4}, {1, 1}, turned(degrees, px, px, .37, .21)}; };
  for (const double degrees : {0., 25.})
    for (const double px : {1.3, 2., 5.}) EXPECT_LT(worst_point(at(px, degrees)), 1) << px << " px, " << degrees << " degrees";
  // The narrow one's few taps, a pixel apart, are what is left.
  EXPECT_LT(worst_point(at(1, 0)), 10);
  EXPECT_LT(worst_point(at(1.1, 25)), 10);
  EXPECT_LT(worst_point(at(.6, 0)), 25);
  EXPECT_LT(worst_point(at(.3, 25)), 60);
  // Without a blur each position is in or out.
  EXPECT_EQ(worst_point({{-20.3, -9.1, 15.2, 11.4}, {0, 0}, turned(0, 1, 1, 0, 0)}), 0);
}

TEST(Soft, AGroupsOpacityReachesThePicture) {
  Draw2 half = soft({box(-10, -10, 10, 10)}, {2, 2}, {1, 0, 0, 1, 0, 0}, Vec4{1, .5f, 0, 1}), whole = half;
  half.opacity = .5f;
  scene::DrawGroup g;
  g.last = 1, g.opacity = .5f, g.isolate = true;
  const Overlay a = draw({half}, 64, 64), b = draw({whole}, 64, 64, nullptr, {g});
  EXPECT_GT(pixel(a, 64, 32, 32)[3], .49);
  EXPECT_EQ(a.pixels, b.pixels);
}

TEST(Soft, TheInverseTheTintAndTheDrawsOpacity) {
  const auto content = [] { return std::vector{box(-10, -10, 10, 10)}; };
  Draw2 shadow = soft(content(), {2, 2}, {1, 0, 0, 1, 5, 0}, Vec4{1, .5f, 0, .5f});
  shadow.opacity = .5f;
  auto p = pixel(draw({shadow}, 64, 64), 64, 37, 32);  // well inside
  EXPECT_NEAR(p[0], .25, 1e-3);
  EXPECT_NEAR(p[1], .125, 1e-3);
  EXPECT_NEAR(p[3], .25, 1e-3);
  // An inner shadow: a square of 40 painted by the inverse.
  Draw2 inner = soft(content(), {2, 2}, {1, 0, 0, 1, 0, 0}, Vec4{0, 0, 0, 1}, S::Interpolation::Encoded, true);
  inner.geometry = box(-20, -20, 20, 20).geometry;
  const Overlay o = draw({inner}, 64, 64);
  EXPECT_NEAR(pixel(o, 64, 32, 32)[3], 0, 1e-3);
  EXPECT_NEAR(pixel(o, 64, 13, 13)[3], 1, 1e-3);
  EXPECT_EQ(pixel(o, 64, 5, 5)[3], 0);
}

TEST(Soft, AStrokeIsBentWithItsPicture) {
  // A line of width 2 in a content that is drawn three times as wide as high is 6 wide where it runs down.
  Draw2 line = box(0, 0, 0, 0);
  line.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1}, {{0, -10}, {0, 10}}));
  line.stroke = scene::Stroke{2, S::LineJoin::Miter, S::LineCap::Butt, 4};
  const Overlay got = draw({soft({line}, {.01, .01}, {3, 0, 0, 1, 0, 0}, Vec4{0, 0, 0, 1})}, 64, 64);
  double across = 0;
  for (int x = 0; x < 64; ++x) across += pixel(got, 64, x, 32)[3];
  EXPECT_NEAR(across, 6, .02);
  // One that is wider at its points than the stroke says is as wide, and not cut at the even one's reach.
  line.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1}, {{0, -10}, {0, 10}}, {8, 8}));
  const Overlay wide = draw({soft({line}, {.01, .01}, {3, 0, 0, 1, 0, 0}, Vec4{0, 0, 0, 1})}, 64, 64);
  across = 0;
  for (int x = 0; x < 64; ++x) across += pixel(wide, 64, x, 32)[3];
  EXPECT_NEAR(across, 48, .05);
}

// The worst pixel of a blur that grows, in codes of 255, where it is `from` pixels wide and more, and where it is less.
struct Grown {
  double wide = 0, narrow = 0;
};
Overlay grown(const Case& c, int W, int H, SoftStore* store, bool over_scene = false) {
  const auto& r = c.rect;
  return draw({soft({box(float(r[0]), float(r[1]), float(r[2]), float(r[3]))}, c.sigma, c.m, Vec4{0, 0, 0, 1}, S::Interpolation::Encoded, false, c.growth)}, W, H, store, {}, over_scene);
}
Grown worst_grown(const Case& c, int W, int H, double px, SoftStore* store = nullptr) {
  const Overlay got = grown(c, W, H, store);
  Grown most;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const auto [u, v] = c.back(x + .5 - .5 * W, .5 * H - y - .5);
      const double off = std::fabs(pixel(got, W, x, y)[3] - c.mean(W, H, x, y)) * 255;
      double& to = std::max(c.sigma[0], c.sigma[1]) * c.growth.at(u, v) * px >= 1.5 ? most.wide : most.narrow;
      to = std::max(to, off);
    }
  return most;
}

TEST(Soft, ABlurThatGrowsIsTheGaussianAsWideAsItIsThere) {
  // A shadow 90 by 24 units, crisp at one end and up to a third of its length wide at the other; along it, across it, aslant, and
  // of a floor that goes away from the eye.
  SoftStore store;
  const std::array<double, 4> rect{-45, -12, 45, 12};
  for (const double most : {4., 12., 30.})
    for (const double degrees : {0., 25.}) {
      const double s = most / 90;
      const Case along{rect, {1, 1}, turned(degrees, 2, 2, .37, -1.21), {{45 * s, s, 0}, {}}}, across{rect, {1, 1}, turned(degrees, 2, 2, .37, -1.21), {{12 * s, 0, s}, {}}},
          aslant{rect, {1, .6}, turned(degrees, 2, 2, .37, -1.21), {{35 * s, .7 * s, -.5 * s}, {}}},
          floor{rect, {1, 1}, turned(degrees, 2, 2, .37, -1.21), {{45 * s, s, 0}, {-.004, .003}}};
      for (const auto& [name, c] : {std::pair{"along", along}, {"across", across}, {"aslant", aslant}, {"on a floor", floor}}) {
        const Grown off = worst_grown(c, 256, 128, 2, &store);
        // Two steps' mix is 1.2 codes off at an edge, and up to 3 of a thing no larger than its blur, which past the end grows on.
        EXPECT_LT(off.wide, most < 10 ? 2. : 3.2) << name << ", " << most << " at the end, " << degrees << " degrees";
        EXPECT_LT(off.narrow, 26) << name << ", " << most << " at the end, " << degrees << " degrees";  // ANarrowBlurIsWithinWhatThePixelsAllow
      }
    }
}

TEST(Soft, ABlurThatGrowsIsSeenWhereTheThingItIsOfEnds) {
  // Crisp all over the thing itself, up to its edge, and wide past it.
  SoftStore store;
  for (const double by : {.1, .5, 1.}) {
    const Case c{{-100, -50, 0, 50}, {1, 1}, turned(0, 1, 1, .3, 0), {{0, by, 0}, {}}};
    const Grown off = worst_grown(c, 256, 128, 1, &store);
    EXPECT_LT(off.wide, 2.) << by;
    EXPECT_GT(c.at(5.3, 0), by < .2 ? 0 : .01);
  }
}

TEST(Soft, ABlurThatGrowsPopsNoThinThingInAPush) {
  // A pixel's dot at the crisp end, a tenth of a percent a frame, its blur there of a width between two steps. It moves as one of
  // one width does, which goes by the pixels' own samples of so small a thing.
  SoftStore store;
  double most = 0, before = 0;
  for (int k = 0; k < 900; ++k) {
    const double px = .6 * std::pow(1.001, k);
    const Case c{{-.5, -.5, .5, .5}, {1, 1}, turned(0, px, px, .5, .5), {{.6, .01, 0}, {}}}, even{c.rect, {.6, .6}, c.m};
    const double now = (pixel(grown(c, 32, 32, &store), 32, 16, 15)[3] - pixel(grown(even, 32, 32, &store), 32, 16, 15)[3]) * 255;
    if (k) most = std::max(most, std::fabs(now - before));
    before = now;
  }
  EXPECT_LT(most, 1.6);
}

TEST(Soft, WhereABlurThatGrowsIsNoneItIsTheContent) {
  const Case c{{-20.3, -9.1, 15.2, 11.4}, {1, 1}, turned(17, 2, 2, .37, .21), {{0, .3, 0}, {}}};
  const auto& r = c.rect;
  Draw2 plain = box(float(r[0]), float(r[1]), float(r[2]), float(r[3]));
  plain.transform = {float(c.m[0]), float(c.m[1]), float(c.m[2]), float(c.m[3]), float(c.m[4]), float(c.m[5])};
  const Overlay got = grown(c, 128, 96, nullptr), want = draw({plain}, 128, 96);
  int count = 0;
  double off = 0;
  for (int y = 0; y < 96; ++y)
    for (int x = 0; x < 128; ++x)
      if (c.back(x + .5 - 64, 47.5 - y)[0] < 0) ++count, off = std::max(off, std::fabs(double(pixel(got, 128, x, y)[3] - pixel(want, 128, x, y)[3])) * 255);
  EXPECT_GT(count, 4000);
  EXPECT_LT(off, .2);
}

TEST(Soft, ABlurOfOneWidthIsNoneThatGrows) {
  const auto content = scene::make_picture_content({box(0, 0, 3, 2)});
  const auto plain = scene::make_soft_picture(content, {3, 1.5}, S::Interpolation::Encoded, true).picture;
  EXPECT_EQ(scene::make_soft_picture(content, {2, 1}, S::Interpolation::Encoded, true, false, false, {{1.5, 0, 0}, {}}).picture->hash, plain->hash);
  EXPECT_EQ(scene::make_soft_picture(content, {0, 0}, S::Interpolation::Encoded, true, false, false, {{1, 2, 0}, {}}).picture->hash, scene::make_soft_picture(content, {0, 0}, S::Interpolation::Encoded, true).picture->hash);
  EXPECT_NE(scene::make_soft_picture(content, {3, 1.5}, S::Interpolation::Encoded, true, false, false, {{1, 0, 0}, {.1, 0}}).picture->hash, plain->hash);
}

TEST(Soft, ABlurThatGrowsStepsNoPixelInAPushOrAsItGrows) {
  // 1% a frame: against the ideal, the error may not step by more than 2 codes where the blur is a pixel wide, as one of one width.
  SoftStore store;
  const auto step = [&](auto&& at) {
    std::vector<double> before;
    double most = 0;
    for (int k = 0; k < 160; ++k) {
      const Case c = at(std::pow(1.01, k));
      const double px = std::hypot(c.m[0], c.m[1]);
      const Overlay got = grown(c, 128, 96, &store);
      std::vector<double> off;
      for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 128; ++x) {
          const auto [u, v] = c.back(x + .5 - 64, 47.5 - y);
          off.push_back(c.growth.at(u, v) * px > 1. ? (pixel(got, 128, x, y)[3] - c.mean(128, 96, x, y)) * 255 : NAN);
        }
      for (size_t i = 0; i < before.size(); ++i)
        if (!std::isnan(off[i] - before[i])) most = std::max(most, std::fabs(off[i] - before[i]));
      before = std::move(off);
    }
    return most;
  };
  const std::array<double, 4> rect{-20.3, -9.1, 15.2, 11.4};
  EXPECT_LT(step([&](double by) { return Case{rect, {1, 1}, turned(20, by, by, .37, .21), {{2, .1, 0}, {}}}; }), 2);
  EXPECT_LT(step([&](double by) { return Case{rect, {1, 1}, turned(20, 2, 2, .37, .21), {{.5 * by, .025 * by, 0}, {}}}; }), 2);
}

TEST(Soft, OverASceneABlurThatGrowsIsReadAtTheSamples) {
  constexpr std::array<float, 4> kx POINTS_X, ky POINTS_Y;
  const Case c{{-45, -12, 45, 12}, {1, 1}, turned(25, 1, 1, .37, -1.21), {{9, .15, 0}, {}}};
  const Overlay got = grown(c, 128, 96, nullptr, true);
  double most = 0;
  for (int y = 0; y < 96; ++y)
    for (int x = 0; x < 128; ++x)
      for (size_t j = 0; j < 4; ++j) {
        const double px = x + .5 + double(kx[j]) - 64, py = 48 - y - .5 - double(ky[j]);
        if (const auto [u, v] = c.back(px, py); c.growth.at(u, v) < 1.6) continue;
        const double alpha = half(got.pixels[size_t(y) * 128 + size_t(x)][2 + j / 2] >> (16 * (j % 2)) & 0xffff);
        most = std::max(most, std::fabs(alpha - c.at(px, py)) * 255);
      }
  EXPECT_LT(most, 3.5);  // the four are read at the pixel's own width
}

// The longest side that anything made for `d` is drawn on, in a frame of W x H pixels, its units.
uint32_t longest(const Draw2& d, int W, int H, SoftStore& store) {
  std::vector<PlacedPicture> placed;
  paint_picture(d, {1, 0, 0, -1, .5 * W, .5 * H}, W, H, {}, store, placed);
  std::vector<std::shared_ptr<const PictureWords>> all;
  uint32_t most = 0;
  for (const PlacedPicture& at : placed) {
    for (const auto& of : {at.kept, at.narrow})
      if (of) most = std::max({most, of->width, of->height});
    for (const auto& of : at.sources())
      if (of) all.push_back(of);
  }
  if (const auto drawn = DrawnSoft::make(all, {}, store, nullptr))
    for (const auto& picture : drawn->pictures()) most = std::max({most, uint32_t(picture.width), uint32_t(picture.height)});
  return most;
}

TEST(Soft, NothingIsDrawnOnMoreThanAFrameMayBe) {
  // Each asks for more cells of its blur's own than that: a pixel's blur over a frame of 8000, one that grows a little there, and one
  // seen nearly from its edge, whose cells are a fortieth of a pixel high: in the rows that hold its ends, across which the blur is a twentieth
  // of a pixel, it is off by what a pixel allows (ANarrowBlurIsWithinWhatThePixelsAllow).
  SoftStore store;
  const auto off = [&](const std::string& name, const Case& c, int W, int H) {
    const auto& r = c.rect;
    const uint32_t most = longest(soft({box(float(r[0]), float(r[1]), float(r[2]), float(r[3]))}, c.sigma, c.m, Vec4{0, 0, 0, 1}, S::Interpolation::Encoded, false, c.growth), W, H, store);
    EXPECT_LE(most, uint32_t(kGridLimit)) << name;
    const Overlay got = grown(c, W, H, &store);
    double worst = 0, ends = 0;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x)
        if (double& to = W < H && std::fabs(std::fabs(c.back(0, .5 * H - y - .5)[1]) - r[3]) * c.m[3] < 1 ? ends : worst; (x < 128 || x >= W - 128 || x % 31 == 0) && (y < 128 || y >= H - 128 || y % 31 == 0)) to = std::max(to, std::fabs(pixel(got, W, x, y)[3] - c.mean(W, H, x, y)) * 255);
    printf("%-20s: %u cells on its longest side, %.2f of 255 off, %.2f at its ends\n", name.c_str(), most, worst, ends);
    EXPECT_LT(ends, 26) << name;
    return std::pair{most, worst};
  };
  const std::array<double, 4> rect{-3900.3, -9.1, 3890.2, 11.4};
  for (const auto& [name, c] : {std::pair{"even", Case{rect, {1.1, 1.1}, turned(0, 1, 1, .37, .21)}}, {"grows", Case{rect, {1, 1}, turned(0, 1, 1, .37, .21), {{1.2, .00003, 0}, {}}}}}) {
    const auto [most, worst] = off(name, c, 8000, 48);
    EXPECT_GT(most, 8000u) << name;
    EXPECT_LT(worst, 4) << name;
  }
  for (const double lies : {0., 1.}) {
    const auto [most, worst] = off(lies ? "on a floor" : "nearly from its edge", Case{{-20.3, -30000, 15.2, 30000}, {2, 2}, turned(0, 1, .025, .37, .21), {{1, .002, 0}, {0, lies / 80000}}}, 64, 1600);
    EXPECT_GT(most, 8000u) << lies;
    EXPECT_LT(worst, 3) << lies;
  }
  // And drawings of several, one in another, four cells to a pixel, as a card's are for one that is seen from near.
  for (uint32_t seed = 701; seed < 704; ++seed) {
    const auto frame = testing::PaintScenes(seed).scene("", 160, 96, 6, true, false, true).frame;
    std::vector<Draw2> draws;
    for (const Draw2* d : frame->overlay[0]->draws) draws.push_back(*d);
    const auto content = scene::make_picture_content(std::move(draws));
    const auto flat_at = [&](uint32_t fine) {
      constexpr uint32_t kWide = 3 * 160 + 32;
      return drawn_cells({content, {double(fine), 0, 0, -double(fine), .5 * kWide * fine, .5 * kWide * fine}, kWide * fine, kWide * fine, {true, false, 0}, {}, {}}, {}, store);
    };
    const Cells one = flat_at(1), four = flat_at(4);
    double sum = 0;
    for (uint32_t y = 0; y < one.height; ++y)
      for (uint32_t x = 0; x < one.width; ++x) {
        double mean = 0;
        for (uint32_t k = 0; k < 16; ++k) mean += four.at(4 * x + k % 4, 4 * y + k / 4, 3);
        sum += (mean / 16 - one.at(x, y, 3)) * (mean / 16 - one.at(x, y, 3)) / (257. * 257);
      }
    const double rms = std::sqrt(sum / (one.width * one.height));
    printf("blurs %u: %.3f of 255 rms between one cell a pixel and four\n", seed - 700, rms);
    EXPECT_LT(rms, 3) << seed;
  }
}

TEST(Soft, OfABlurThatGrowsLittleIsMade) {
  // A figure's shadow of 900 by 200 pixels, crisp at the foot and 100 wide at the head.
  SoftStore store;
  for (const double size : {1., 2.}) {
    const Draw2 d = soft({box(0, -100, 900, 100)}, {1, 1}, {size, 0, 0, size, -450 * size, 0}, Vec4{0, 0, 0, 1}, S::Interpolation::Encoded, false, {{0, 1. / 9, 0}, {}});
    std::vector<PlacedPicture> placed;
    const Paint p = paint_picture(d, {1, 0, 0, -1, 960 * size, 540 * size}, int(1920 * size), int(1080 * size), {}, store, placed);
    ASSERT_TRUE(p.what & PICTURE_GROWN);
    ASSERT_EQ(placed.size(), 1 + placed[0].place[GROWN_COUNT]);
    size_t cells = 0;
    for (const PlacedPicture& at : placed)
      for (const auto& of : {at.kept, at.narrow})
        if (of) cells += size_t(of->width) * of->height;
    EXPECT_LT(cells, 450000) << size;
    EXPECT_LT(placed.size(), 25) << size;
    RecordProperty("cells" + std::to_string(int(size)), int(cells));
    printf("at %g: %zu cells in %zu steps\n", size, cells, placed.size() - 1);
    // Every step is the card's, and the content is drawn a few times for them all.
    std::vector<std::shared_ptr<const PictureWords>> all;
    for (const PlacedPicture& at : placed)
      for (const auto& of : at.sources())
        if (of) all.push_back(of);
    const auto drawn = DrawnSoft::make(all, {}, store, nullptr);
    ASSERT_TRUE(drawn);
    size_t made = 0, own = 0;
    for (const auto& picture : drawn->pictures()) made += picture.made.size(), own += size_t(picture.width) * picture.height;
    EXPECT_EQ(made, all.size()) << size;
    EXPECT_LE(drawn->pictures().size(), 6u) << size;
    EXPECT_LT(own, 2 * cells) << size;
    printf("  %zu cells in %zu drawings\n", own, drawn->pictures().size());
  }
}

// The cells of a step are those of a content of its own on them: means of finer ones where it takes those.
TEST(Soft, WhatIsDrawnForSeveralIsWhatEachWouldDraw) {
  SoftStore store;
  Draw2 slab = box(-31.3f, -7.2f, 28.4f, 9.6f);
  slab.transform = {.8f, .6f, -.6f, .8f, .3f, -.4f};
  const Draw2 d = soft({slab, box(3.1f, -20.7f, 9.4f, 18.2f, {.2f, .6f, .9f, .7f})}, {1, 1}, {1, 0, 0, 1, 0, 0}, std::nullopt, S::Interpolation::Encoded, false, {{4, .11, .03}, {}});
  std::vector<PlacedPicture> placed;
  paint_picture(d, {1, 0, 0, -1, 64, 48}, 128, 96, {}, store, placed);
  int shared = 0, halved = 0;
  for (const PlacedPicture& at : placed)
    for (const auto& of : {at.kept, at.narrow}) {
      const auto* later = dynamic_cast<const LaterCells*>(of.get());
      if (!later || !later->job.drawn) continue;
      CellsJob alone = later->job;
      alone.drawn.reset();
      const auto got = store.get(later->job, {}), want = store.get(alone, {});
      int most = 0;
      for (uint32_t y = 0; y < got->height; ++y)
        for (uint32_t x = 0; x < got->width; ++x)
          for (uint32_t k = 0; k < 4; ++k) most = std::max(most, std::abs(int(got->at(x, y, k)) - int(want->at(x, y, k))));
      EXPECT_LE(most, 65535 / 255 / 2) << got->width << " x " << got->height;
      ++shared, halved += later->job.drawn->halvings > 0;
    }
  EXPECT_GE(shared, 6);
  EXPECT_GE(halved, 2);
}

TEST(Soft, SeenFromItsEdgeItIsNothingAndItsInverseAll) {
  // A sheet on its way through edge on, as thin as a millionth of a pixel: its places lie further apart than an address goes.
  SoftStore store;
  for (const ir::Growth& growth : {ir::Growth{}, ir::Growth{{.9, .007, .017}, {-.01, .015}}})
    for (const bool inverse : {false, true}) {
      const Draw2 d = soft({box(-1.2f, -11.5f, 9.8f, 1.3f)}, {1.06, .52}, {.6, -.8, -9e-7, -7e-7, 31, 205}, Vec4{0, 0, 0, 1}, S::Interpolation::Encoded, inverse, growth);
      std::vector<PlacedPicture> placed;
      const Paint p = paint_picture(d, {1, 0, 0, -1, 96, 330}, 191, 245, {}, store, placed);
      EXPECT_EQ(p.kind(), PAINT_SOLID);
      EXPECT_TRUE(placed.empty());
      EXPECT_EQ(p.color[3], inverse ? 1 : 0);
    }
}

// Shadows of a few things, wide and narrow, under all kinds of maps: the tiles where they show nothing are told.
TEST(Soft, TilesAreToldWhereItShowsNothing) {
  std::mt19937 rng(5);
  const auto within = [&](double a, double b) { return a + (b - a) * double(rng()) / 4294967296.; };
  SoftStore store;
  Told all;
  for (int k = 0; k < 60; ++k) {
    std::vector<Draw2> things;
    for (int n = 0; n < 3; ++n) {
      const float x = float(within(-90, 80)), y = float(within(-60, 50));
      things.push_back(box(x, y, x + float(within(2, 40)), y + float(within(2, 30)), {1, .5f, 0, 1}));
    }
    const double wide = k % 3 ? within(1, 8) : within(.2, 1.3);  // in the end, of pixels: kept, mixed and narrow ones
    const double size = std::exp2(within(-1, 1.5));
    const Draw2 d = soft(std::move(things), {wide / size, wide / size * (k % 5 ? 1 : .4)}, turned(k % 2 ? within(0, 360) : 0, size, k % 7 == 1 ? .1 * size : size, within(-60, 60), within(-40, 40)),
                         k % 4 ? std::optional(Vec4{0, 0, 0, .5f}) : std::nullopt, S::Interpolation::Encoded, false,
                         k % 4 != 2 ? ir::Growth{} : ir::Growth{{within(-.5, 1), within(-.02, .02), within(-.02, .02)}, {within(-.01, .01), within(-.01, .01)}});
    std::vector<PlacedPicture> placed;
    const Paint p = paint_picture(d, {1, 0, 0, -1, 160, 120}, 320, 240, {}, store, placed);
    store.look(p, placed);
    all.look(p, Paints({}, {}, {}, nullptr, placed), 320, 240);
    if (HasFailure()) FAIL() << "at picture " << k;
  }
  EXPECT_GT(all.told[1], .65 * all.are[1]);
  EXPECT_GT(all.told[1], 5000);
}

// A soft edge is as wide every way in cells, however uneven they are: under a blur far narrower along one axis than along
// the other its cells there are small, and the edge reaches past what its width in the content would say.
TEST(Soft, ASoftEdgesTilesAreToldInCells) {
  for (const double other : {3., .1875}) {
    Draw2 d = box(-30, -10, -20, 10);
    d.edge = scene::make_edge({48, {}});
    // The second draw keeps the picture's window wide enough to hold the first one's edge.
    const Draw2 picture = soft({d, box(150, -60, 152, 60)}, {3, other}, {1, 0, 0, 1, 0, 0}, Vec4{0, 0, 0, 1});
    SoftStore store;
    std::vector<PlacedPicture> placed;
    const Paint p = paint_picture(picture, {1, 0, 0, -1, 160, 120}, 320, 240, {}, store, placed);
    store.look(p, placed);
    Told told;
    told.look(p, Paints({}, {}, {}, nullptr, placed), 320, 240);
    EXPECT_GT(told.told[1], 0) << other;
  }
}

// The passes that draw a frame's own pictures have none of what a package's shader paints: whoever makes such a one's cells
// refuses it by name.
TEST(Soft, OneOfAShadersPaintIsNotDrawnWithTheFrame) {
  const auto drawn = [](const Draw2& d) {
    SoftStore store;
    std::vector<PlacedPicture> placed;
    paint_picture(soft({d}, {12, 12}, {1, 0, 0, 1, 0, 0}), {1, 0, 0, -1, 160, 120}, 320, 240, {}, store, placed);
    return DrawnSoft::make({placed.at(0).kept}, {}, store, nullptr) != nullptr;
  };
  Draw2 d = box(-30, -10, 20, 10);
  EXPECT_TRUE(drawn(d));
  d.paint = scene::PaintKind::Shader, d.shader = scene::make_shader_use({std::make_shared<scene::ShaderCall>(), {1, 0, 0, 1, 0, 0}, {-30, -10, 20, 10}, {}});
  EXPECT_FALSE(drawn(d));
}

TEST(Soft, ABellsWeightsAddUpToOne) {
  for (const double slope : {0., .3, -.7})
    for (double width : {.3, 1., 2.6, 17., 300., 541., 553., 700., 1360.}) {
      const auto taps = bell_pass(width * width, false, slope);
      uint64_t all = 0;
      double square = 0;
      std::map<std::array<int, 2>, uint32_t> at;
      for (const Tap& t : taps) all += t.weight, square += double(t.weight) * t.x * t.x, at[{t.x, t.y}] += t.weight;
      EXPECT_EQ(all, 65536u) << width << " " << slope;
      EXPECT_NEAR(std::sqrt(square / 65536), width, .005 * width + .01) << slope;
      for (const auto& [p, w] : at) {
        ASSERT_LE(w, 65536u) << width;
        ASSERT_EQ(w, (at[{-p[0], -p[1]}])) << width << " " << p[0];
      }
    }
}

// Of a very large picture the cells near the frame are kept: however few are left at its edge, a read stays inside them.
TEST(Soft, AWindowHoldsAReadOrIsNotThere) {
  SoftStore store;
  size_t kept = 0;
  for (int edge = -400; edge < 400; ++edge)
    for (const bool inverse : {false, true}) {
      const Draw2 d = soft({box(-9000, -9000, 0, 9000)}, {6, 6}, {1, 0, 0, 1, double(edge), 0}, Vec4{0, 0, 0, 1}, S::Interpolation::Encoded, inverse);
      std::vector<PlacedPicture> placed;
      paint_picture(d, {1, 0, 0, -1, 64 + double(edge), 48}, 128, 96, {}, store, placed);
      for (const auto& p : placed) {
        if (!p.kept) continue;
        ++kept;
        EXPECT_TRUE(p.kept->width >= 3 && p.kept->height >= 3) << edge << " " << p.kept->width << " x " << p.kept->height;
      }
    }
  EXPECT_GT(kept, 400u);
}

TEST(Soft, AGroupThatLetsNothingThroughMakesNoPictures) {
  for (const float opacity : {0.f, .5f}) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {128, 96};
    v.steps.emplace_back();
    b.view(std::move(v));
    const Draw2 one = soft({box(-10, -10, 10, 10)}, {4, 4}, {1, 0, 0, 1, 0, 0}, Vec4{0, 0, 0, 1});
    scene::DrawGroup g;
    g.first = 0, g.last = 1, g.opacity = opacity;
    b.overlay_step({one, one}, std::nullopt, std::nullopt, {g});
    SoftStore store;
    const auto frame = b.finish();
    EXPECT_EQ(pictures_of(*frame, 0, 128, 96, {}, store).size(), opacity ? 2u : 1u);
    const CpuFrame records(frame, 128, 96, {}, kCurveTolerance, Keys::Skip, nullptr, nullptr, &store);
    CpuExecutor by;
    EXPECT_EQ(records.sizes(0, by).paints().pictures.size(), opacity ? 2u : 1u);
  }
}

TEST(Soft, APassIsTheMeanByItsWeights) {
  std::mt19937 rng(7);
  const auto upto = [&](uint32_t n) { return uint32_t(rng() % (n + 1)); };
  for (int round = 0; round < 60; ++round) {
    Cells from;
    from.width = 1 + upto(150), from.height = 1 + upto(40), from.colour = round & 1;
    from.words.resize(size_t(from.pitch()) * from.height);
    const auto channel = [](auto& cells, int64_t x, int64_t y, int k) -> auto& {
      auto* halves = reinterpret_cast<std::conditional_t<std::is_const_v<std::remove_reference_t<decltype(cells)>>, const uint16_t, uint16_t>*>(cells.words.data());
      return halves[size_t(y) * cells.pitch() * 2 + size_t(cells.colour ? 4 * x + k : x)];
    };
    const int channels = from.colour ? 4 : 1;
    const uint32_t empty = upto(3);  // of four rows
    for (uint32_t y = 0; y < from.height; ++y)
      for (uint32_t x = upto(3) < empty ? from.width : upto(9); x < from.width; ++x)
        for (int k = 0; k < channels; ++k) channel(from, x, y, k) = uint16_t(upto(4) ? rng() : 65535);
    const auto pass = [&] {
      std::vector<Tap> taps;
      uint32_t rest = 65536;
      for (uint32_t k = 0, n = upto(24); k < n; ++k) {
        taps.push_back({int32_t(upto(30)) - 15, int32_t(upto(30)) - 15, upto(rest / (k ? 4 : 1))});
        rest -= taps.back().weight;
      }
      taps.push_back({0, 0, rest});
      return taps;
    };
    const auto mean = [&](const Cells& of, const std::vector<Tap>& taps) {
      Cells to = of;
      for (int64_t y = 0; y < of.height; ++y)
        for (int64_t x = 0; x < of.width; ++x)
          for (int k = 0; k < channels; ++k) {
            uint64_t sum = 32768;
            for (const Tap& t : taps)
              if (x + t.x >= 0 && x + t.x < of.width && y + t.y >= 0 && y + t.y < of.height)
                sum += uint64_t(t.weight) * channel(of, x + t.x, y + t.y, k);
            channel(to, x, y, k) = uint16_t(sum >> 16);
          }
      return to;
    };
    const auto along = pass(), across = pass();
    const Cells ideal = mean(mean(from, along), across), to = blurred(from, along, across);
    ASSERT_EQ(to.words, ideal.words) << round;
    ASSERT_EQ(blurred(from, {}, across).words, mean(from, across).words) << round;
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d
