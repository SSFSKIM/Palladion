// Kept layers as the CPU's executor reads them: near their contents drawn on the frame's own pixels, and the same bytes
// whatever was drawn before.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "kept_scenes.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {
namespace {

using testing::KeptScenes;
using Frame = std::shared_ptr<const scene::FrameDescription>;

struct Drawn {
  Overlay overlay;
  size_t parts = 0, views = 0;
};
Drawn draw(const Frame& f, int W, int H, std::shared_ptr<LayerCells> cells = {}, bool as_layers = true) {
  if (!cells) cells = std::make_shared<LayerCells>();
  SoftStore soft;
  const auto layers = as_layers ? frame_layers(*f, W, H, testing::scene_images, cells) : nullptr;
  const CpuFrame frame(f, W, H, testing::scene_images, .05f, Keys::Write, nullptr, nullptr, &soft, layers);
  CpuExecutor by;
  Drawn out{frame.sizes(0, by).finish(), 0, 0};
  if (layers) out.parts = layers->at(0).names.size(), out.views = layers->at(0).views.size();
  return out;
}
float half(uint32_t h) {
  const uint32_t e = h >> 10 & 31, m = h & 1023;
  return e ? std::ldexp(float(1024 + m), int(e) - 25) : std::ldexp(float(m), -24);
}
struct Off {
  double rms = 0, most = 0, mean = 0;  // codes of 255
};
Off apart(const Overlay& a, const Overlay& b) {
  Off out;
  size_t n = 0;
  for (size_t i = 0; i < a.pixels.size(); ++i)
    for (size_t k = 0; k < 4; ++k, ++n) {
      const double d = (half(a.pixels[i][k / 2] >> (16 * (k % 2)) & 0xffff) - half(b.pixels[i][k / 2] >> (16 * (k % 2)) & 0xffff)) * 255;
      out.rms += d * d, out.mean += d, out.most = std::max(out.most, std::fabs(d));
    }
  out.rms = std::sqrt(out.rms / double(n)), out.mean /= double(n);
  return out;
}

TEST(Layers, OneIsNearItsContentWhereverItLies) {
  KeptScenes make(5);
  const int W = 200, H = 140;
  const auto c = make.content(90, 6, true, false);
  Off worst;
  for (const double turn : {0., std::numbers::pi / 2, .3})
    for (const double zoom : {1., 1.2, 1.7, 2.6})
      for (const double x : {0., .37, .5, 17.81}) {
        const auto m = KeptScenes::even(zoom, turn, x == .5, x, -.6 * x);
        const Drawn got = draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, W, H), W, H);
        EXPECT_EQ(got.views, 1u);
        EXPECT_GE(got.parts, 1u);
        const Off off = apart(got.overlay, draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, W, H), W, H).overlay);
        std::printf("turned %.2f zoom %.1f at %.2f: rms %.3f most %.1f mean %.4f\n", turn, zoom, x, off.rms, off.most, off.mean);
        worst = {std::max(worst.rms, off.rms), std::max(worst.most, off.most), std::max(worst.mean, std::fabs(off.mean))};
      }
  EXPECT_LT(worst.rms, 1.6);
  EXPECT_LT(worst.most, 40);
  EXPECT_LT(worst.mean, .05);
}

TEST(Layers, OneMayBeSquashedAlongItsAxes) {
  KeptScenes make(5);
  const int W = 200, H = 140;
  const auto c = make.content(90, 6, true, false);
  for (const scene::Affine2d& m : {scene::Affine2d{1, 0, 0, .3, .37, .2}, {.4, 0, 0, -1.9, 3, 4}, {0, 1.3, -.5, 0, 0, .5}}) {
    const Drawn got = draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, W, H), W, H);
    EXPECT_EQ(got.views, 1u);
    const Off off = apart(got.overlay, draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, W, H), W, H).overlay);
    std::printf("squashed %.1f %.1f: rms %.3f most %.1f mean %.4f\n", m[0] + m[1], m[2] + m[3], off.rms, off.most, off.mean);
    EXPECT_LT(off.rms, 1.6);
    EXPECT_LT(std::fabs(off.mean), .05);
  }
}

TEST(Layers, AFramesBytesAreItsOwn) {
  // In the middle of a move that a store has seen all of, forwards and back, and alone.
  KeptScenes make(6);
  const int W = 160, H = 100;
  const auto far = make.content(150, 5, true, false), near = make.content(50, 4, false, true);
  const auto at = [&](int k) {
    return KeptScenes::frame({KeptScenes::layer(far, KeptScenes::even(1, 0, false, .31 * k, 0), 1, 1),
                              KeptScenes::layer(near, KeptScenes::even(1 + .07 * k, .01 * k, false, 1.7 * k, -.4 * k), 1, 2, .8f)}, W, H);
  };
  const auto cells = std::make_shared<LayerCells>(), small = std::make_shared<LayerCells>(1);  // the second keeps nothing
  for (const int k : {0, 3, 9, 12, 9, 3, 0}) {
    const Overlay alone = draw(at(k), W, H).overlay;
    for (const auto& store : {cells, small}) {
      const Overlay got = draw(at(k), W, H, store).overlay;
      EXPECT_EQ(got.pixels, alone.pixels) << k;
      EXPECT_EQ(got.entity, alone.entity) << k;
    }
  }
}

TEST(Layers, APixelIsAnEntitysOnlyWhereItsLayerShows) {
  scene::Draw2 disc;
  std::vector<scene::Vec2> p;
  std::vector<uint8_t> v;
  for (int k = 0; k < 40; ++k) v.push_back(k ? 1 : 0), p.push_back({float(20 * std::cos(k * std::numbers::pi / 20)), float(20 * std::sin(k * std::numbers::pi / 20))});
  v.push_back(4);
  disc.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(v), std::move(p)));
  disc.transform = {1, 0, 0, 1, 0, 0}, disc.color = {1, 0, 0, 1}, disc.opacity = 1;
  const auto c = scene::make_picture_content({disc});
  const Overlay o = draw(KeptScenes::frame({KeptScenes::layer(c, {1, 0, 0, 1, 0, 0}, 1, 7)}, 96, 96), 96, 96).overlay;
  for (int y = 0; y < 96; ++y)
    for (int x = 0; x < 96; ++x) {
      const double r = std::hypot(x + .5 - 48, y + .5 - 48);
      if (r < 18 || r > 22) EXPECT_EQ(o.entity[size_t(y) * 96 + size_t(x)], r < 18 ? 7u : 0u) << x << ' ' << y;
    }
}

TEST(Layers, WhatNoLayerHoldsIsDrawnAsItIs) {
  KeptScenes make(8);
  const auto c = make.content(40, 3, false, false);
  for (const scene::Affine2d& m : {scene::Affine2d{1, 0, .2, 1, 0, 0}, {.8, .6, -.4, .3 * 16 / 9, 3, 4}}) {  // sheared; turned and squashed
    const Drawn got = draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, 100, 80), 100, 80);
    EXPECT_EQ(got.views, 0u);
    EXPECT_EQ(got.overlay.pixels, draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, 100, 80), 100, 80).overlay.pixels);
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d
