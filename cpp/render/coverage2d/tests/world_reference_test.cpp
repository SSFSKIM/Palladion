// The reference for layers in the world (testing/world_reference.h) against what can be written down: how a disc spreads a
// point, an edge and a movement, and how layers lie on one another as light.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <optional>

#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/pictures.h"
#include "world_reference.h"

namespace palladion::render::coverage2d {
namespace {

using namespace scene;

constexpr int kSize = 96;       // pixels, and the frame is as many units wide
constexpr double kGrey = 0.25;  // the background, encoded

/// A box in pixels from the frame's middle.
std::shared_ptr<const Path32> box(float x0, float y0, float x1, float y1) {
  return make_path32({0, 1, 1, 1, 4}, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}});
}
struct Layer {
  std::shared_ptr<const Path32> path;
  Vec4 color{1, 1, 1, 1};
  double blur = 0, opacity = 1, brightness = 1;
  std::vector<Affine2d> maps = {{1, 0, 0, 1, 0, 0}};
  schema::BlendMode blend = schema::BlendMode::Normal;
  float shines = 1;  // the draw's own
  std::optional<Draw2> more;  // and one on it
};
Draw2 a_draw(std::shared_ptr<const Path32> path, const Vec4& color, float shines = 1, schema::BlendMode blend = schema::BlendMode::Normal) {
  Draw2 d;
  d.geometry = GeometryRef::generated(std::move(path));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = color, d.opacity = 1, d.brightness = shines, d.blend = blend;
  return d;
}
SeenLayer seen(const Layer& l) {
  auto draws = std::make_shared<std::vector<Draw2>>();
  draws->push_back(a_draw(l.path, l.color, l.shines));
  if (l.more) draws->push_back(*l.more);
  std::vector<const Draw2*> order;
  for (const Draw2& d : *draws) order.push_back(&d);
  SeenLayer out;
  out.content = make_overlay_step(std::move(order), {draws}, std::nullopt);
  for (const Affine2d& m : l.maps) out.seen.push_back({m, 1});
  out.z = 10, out.blur = float(l.blur), out.opacity = float(l.opacity), out.brightness = float(l.brightness), out.blend = l.blend;
  return make_seen_layer(std::move(out));
}
WorldPicture drawn(const std::vector<Layer>& layers, const WorldReference& how = {}) {
  FrameDescription f;
  auto view = std::make_shared<View>();
  view->background = {float(kGrey), float(kGrey), float(kGrey)};
  view->frame_size = {kSize, kSize};
  f.view = view;
  for (const Layer& l : layers) f.world.push_back(seen(l));
  return draw_world(f, kSize, kSize, {}, how);
}
double grey() { return decode(float(kGrey)); }
Affine2d moved(double x, double y = 0) { return {1, 0, 0, 1, x, y}; }

TEST(WorldReference, ADiscsPartsAreItsArea) {
  constexpr double kPi = std::numbers::pi;
  EXPECT_NEAR(disc_area(4, -9, 9, -9, 9), 4 * kPi, 1e-12);
  EXPECT_NEAR(disc_area(4, 0, 9, -9, 9), 2 * kPi, 1e-12);
  EXPECT_NEAR(disc_area(4, 0, 9, 0, 9), kPi, 1e-12);
  EXPECT_NEAR(disc_area(4, -1, 1, -1, 1), 4, 1e-12);  // a square within it
  EXPECT_NEAR(disc_area(4, 2, 9, -9, 9), 0, 1e-12);
  EXPECT_NEAR(disc_area(4, 1, 9, -9, 9), 4 * kPi / 3 - std::sqrt(3.0), 1e-12);  // a cap a radius's half from the middle
  double sum = 0;
  for (int i = -4; i < 4; ++i)
    for (int j = -4; j < 4; ++j) sum += disc_area(5.3, i * 0.7, (i + 1) * 0.7, j * 0.7, (j + 1) * 0.7);
  EXPECT_NEAR(sum, kPi * 5.3 * 5.3 / 4, 1e-12);
}

TEST(WorldReference, ASharpLayerIsItsColourByItsCover) {
  const auto p = drawn({{.path = box(-10.5, -10, 10, 10), .color = {0.5f, 0.2f, 1, 0.5f}}});
  const double c = decode(0.5f);
  EXPECT_NEAR(p.at(48, 48)[0], c * 0.5 + grey() * 0.5, 1e-3);
  EXPECT_NEAR(p.at(37, 48)[0], c * 0.25 + grey() * 0.75, 1e-3) << "half a pixel of half";
  EXPECT_NEAR(p.at(36, 48)[0], grey(), 1e-9);
}

TEST(WorldReference, APointSeventyTimesWhiteKeepsItsLightAndGetsItsRadius) {
  constexpr double kAcross = 24;
  const auto p = drawn({{.path = box(-0.5, -0.5, 0.5, 0.5), .blur = kAcross, .brightness = 70}});
  double light = 0, farthest = 0;
  for (int y = 0; y < kSize; ++y)
    for (int x = 0; x < kSize; ++x) {
      // The background is let through but for the disc's thin alpha.
      const double more = p.at(x, y)[1] - grey();
      light += more;
      if (more > 1e-9) farthest = std::max(farthest, std::hypot(x + 0.5 - 48, y + 0.5 - 48));
    }
  EXPECT_NEAR(light, 70 - grey(), 0.07) << "a pixel's square of it, less what it covers";
  EXPECT_NEAR(farthest, kAcross / 2, 1.5);
  const double density = (70 - grey()) / (std::numbers::pi * kAcross * kAcross / 4);
  for (const int r : {0, 5, 10}) EXPECT_NEAR(p.at(48 + r, 48)[1] - grey(), density, density * 1e-3) << r;
}

TEST(WorldReference, AStraightEdgeFallsAsTheDiscCrossesIt) {
  constexpr double kAcross = 20, r = kAcross / 2;
  const auto p = drawn({{.path = box(-200, -200, 0, 200), .blur = kAcross}});
  for (int x = 30; x < 66; ++x) {
    double want = 0;  // the mean over the pixel of the share of the disc that lies on the edge's side
    for (int k = 0; k < 64; ++k) {
      const double d = std::clamp(x - 48 + (k + 0.5) / 64, -r, r);
      want += (0.5 - (d * std::sqrt(r * r - d * d) + r * r * std::asin(d / r)) / (std::numbers::pi * r * r)) / 64;
    }
    EXPECT_NEAR(p.at(x, 48)[0], want + grey() * (1 - want), 2e-4) << x;
  }
}

TEST(WorldReference, AnEdgeInMotionIsThereForItsTime) {
  // Across 16 pixels at one speed, and starting from rest: at u of the shutter it has come u, or u squared, of the way.
  const auto steady = drawn({{.path = box(-200, -200, 0, 200), .maps = {moved(0), moved(8), moved(16)}}});
  const auto starts = drawn({{.path = box(-200, -200, 0, 200), .maps = {moved(0), moved(4), moved(16)}}});
  for (int x = 0; x < 16; ++x) {
    const double at = (x + 0.5) / 16, a = 1 - at, b = 1 - std::sqrt(at);
    EXPECT_NEAR(steady.at(48 + x, 48)[0], a + grey() * (1 - a), 1e-3) << x;
    EXPECT_NEAR(starts.at(48 + x, 48)[0], b + grey() * (1 - b), 1.0 / 64) << x;
  }
}

TEST(WorldReference, TwoThatMoveTogetherHideAtTheSameInstants) {
  // A dark one goes ahead of a light one at its speed: at no instant does the light one show, though each alone is smeared.
  const std::vector<Affine2d> way{moved(0), moved(8), moved(16)};
  const auto p = drawn({{.path = box(-4, -200, 4, 200), .maps = way}, {.path = box(-5, -200, 5, 200), .color = {0, 0, 0, 1}, .maps = way}});
  for (int x = 30; x < 70; ++x) EXPECT_LE(p.at(x, 48)[0], grey() + 1e-6) << x;
}

TEST(WorldReference, LayersLieOnOneAnotherAsLight) {
  const auto whole = box(-200, -200, 200, 200);
  const double red = decode(0.5f);
  {
    const auto p = drawn({{.path = whole, .color = {0.5f, 0, 0, 1}}, {.path = whole, .color = {1, 1, 1, 0.5f}, .opacity = 0.5}});
    EXPECT_NEAR(p.at(9, 9)[0], 0.25 + 0.75 * red, 1e-3);
    EXPECT_NEAR(p.at(9, 9)[1], 0.25, 1e-3);
  }
  {
    const auto p = drawn({{.path = whole, .color = {0.5f, 0, 0, 1}}, {.path = whole, .color = {1, 1, 1, 0.5f}, .brightness = 3, .blend = schema::BlendMode::Plus}});
    EXPECT_NEAR(p.at(9, 9)[0], 1.5 + red, 2e-3) << "adds, covers nothing, and stops at no white";
  }
  {
    const auto p = drawn({{.path = whole, .color = {1, 1, 0, 1}}, {.path = whole, .color = {0.5f, 1, 1, 0.5f}, .blend = schema::BlendMode::Multiply}});
    EXPECT_NEAR(p.at(9, 9)[0], 0.5 + 0.5 * red, 1e-3);
    EXPECT_NEAR(p.at(9, 9)[1], 1, 1e-3);
    EXPECT_NEAR(p.at(9, 9)[2], 0, 1e-9);
  }
  const auto p = drawn({{.path = whole, .color = {1, 0.5f, 0, 1}, .shines = 9}});  // a lamp inside a layer
  EXPECT_NEAR(p.at(9, 9)[0], 9, 0.02);
}

TEST(WorldReference, ASmallDiscIsMixedWithTheSharpPicture) {
  // Black over half of a pixel of white: half of white's code there where the picture is sharp, half of its light through the
  // lens. One passes over into the other from 0.7 pixels to twice that.
  const double sharp = decode(0.5f);
  for (const double across : {0.0, 0.7, 0.875, 1.05, 1.4, 3.0}) {
    const auto p = drawn({{.path = box(-200, -200, 200, 200), .blur = across, .more = a_draw(box(-200, -200, 0.5, 200), {0, 0, 0, 1})}});
    EXPECT_NEAR(p.at(48, 48)[0], sharp + std::clamp(across / 0.7 - 1, 0.0, 1.0) * (0.5 - sharp), 2e-3) << across;
  }
}

TEST(WorldReference, WhatADrawAddsInALayerIsLight) {
  const auto whole = box(-200, -200, 200, 200);
  {
    // A glow alone covers nothing and shows by its light.
    const auto p = drawn({{.path = whole, .color = {0, 0, 0, 0}, .opacity = 0.5, .brightness = 3, .more = a_draw(whole, {0.5f, 0.2f, 0, 1}, 1, schema::BlendMode::Plus)}});
    EXPECT_NEAR(p.at(9, 9)[0], 1.5 * decode(0.5f) + grey(), 1e-3);
    EXPECT_NEAR(p.at(9, 9)[1], 1.5 * decode(0.2f) + grey(), 1e-3);
    EXPECT_NEAR(p.at(9, 9)[2], grey(), 1e-9);
  }
  {
    // On half a cover of red: up to the cover it is that cover's colour, and the rest is light.
    const auto p = drawn({{.path = whole, .color = {0.6f, 0, 0, 0.5f}, .more = a_draw(whole, {0.4f, 0.4f, 0, 1}, 1, schema::BlendMode::Plus)}});
    EXPECT_NEAR(p.at(9, 9)[0], 0.5 + decode(0.7f) - decode(0.5f) + 0.5 * grey(), 1e-3);
    EXPECT_NEAR(p.at(9, 9)[1], 0.5 * decode(0.8f) + 0.5 * grey(), 1e-3);
  }
}

TEST(WorldReference, ABrightnessInsideAPictureIsRefused) {
  for (const float shines : {1.f, .5f}) {
    const auto content = make_picture_content({a_draw(box(-9, -9, 9, 9), {1, 0, 0, 1}, shines), a_draw(box(-5, -5, 5, 5), {0, 1, 0, 1})});
    Draw2 d = a_draw(box(-9, -9, 9, 9), {1, 1, 1, 1});
    d.geometry = GeometryRef::whole();
    paint_with(d, make_soft_picture(content, {0, 0}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, std::nullopt, 1, false, 1);
    const Layer l{.path = box(-9, -9, 9, 9), .more = d};
    if (shines == 1) EXPECT_NEAR(drawn({l}).at(48, 41)[0], 1, 1e-3);
    else EXPECT_THROW(drawn({l}), std::invalid_argument);
  }
}

TEST(WorldReference, ALayersMapCarriesItsStrokesByTheirOwnScale) {
  Layer l{.path = box(-200, -0.0f, 200, 0.0f)};
  SeenLayer s = seen(l);
  auto draws = std::make_shared<std::vector<Draw2>>(1, *s.content->draws[0]);
  draws->front().geometry = GeometryRef::generated(make_path32({0, 1}, {{-200, 0}, {200, 0}}));
  draws->front().stroke = Stroke{2, schema::LineJoin::Miter, schema::LineCap::Butt, 10};
  s.content = make_overlay_step({&draws->front()}, {draws}, std::nullopt);
  s.seen = {{{4, 0, 0, 4, 0, 0}, 3}};
  FrameDescription f;
  auto view = std::make_shared<View>();
  view->frame_size = {kSize, kSize};
  f.view = view;
  f.world = {make_seen_layer(std::move(s))};
  const auto p = draw_world(f, kSize, kSize);
  double width = 0;
  for (int y = 0; y < kSize; ++y) width += p.at(48, y)[0];
  EXPECT_NEAR(width, 6, 1e-2);
}

}  // namespace
}  // namespace palladion::render::coverage2d
