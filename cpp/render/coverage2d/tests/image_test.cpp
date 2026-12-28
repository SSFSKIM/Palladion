// Images as paint against what an ideal reader shows: a pixel of the image itself at one to one, a smooth picture's own
// value at the pixel's centre under any map, the mean of what is finer than the frame's pixels.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

#include "palladion/render/coverage2d/image.h"
#include "palladion/scene/rest.h"
#include "tiles_told.h"

namespace palladion::render::coverage2d {
namespace {

using Pixel = std::array<double, 4>;  // straight, 0 to 1

struct Images {
  std::vector<std::vector<uint8_t>> all;
  ir::Hash add(uint32_t w, uint32_t h, auto&& at) {
    std::vector<uint8_t> v;
    for (uint32_t y = 0; y < h; ++y)
      for (uint32_t x = 0; x < w; ++x)
        for (const double c : Pixel(at(x, y))) v.push_back(uint8_t(std::lround(std::clamp(c, 0., 1.) * 255)));
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, w, h, b.CreateVector(v)));
    all.emplace_back(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    return name(all.size() - 1);
  }
  static ir::Hash name(size_t n) {
    ir::Hash h{};
    h.bytes[0] = uint8_t(n), h.bytes[1] = 1;
    return h;
  }
  CpuResources resources() const {
    return [this](const ir::Hash& h) { return std::span<const uint8_t>(all.at(h.bytes[0])); };
  }
};

// The colours, 0 to 1 and premultiplied, of a frame that an image covers, `place` taking its pixels to the frame's.
struct Shot {
  int width;
  Paint paint;
  std::vector<PlacedPicture> placed;
  std::vector<std::array<double, 4>> pixels;
  const std::array<double, 4>& at(int x, int y) const { return pixels.at(size_t(y * width + x)); }
};
Shot shoot(const Images& images, const ir::Hash& image, const scene::Affine2d& place, int W, int H, ImageStore& store,
           scene::PictureUse use = {}, scene::Vec4 color = {0, 0, 0, 1}, float opacity = 1) {
  scene::Draw2 d;
  const float w = float(W), h = float(H);
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{0, 0}, {w, 0}, {w, h}, {0, h}}));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = color, d.opacity = opacity, d.paint = scene::PaintKind::Picture;
  use.image = image, use.place = place;
  d.picture = std::make_shared<scene::PictureUse>(use);
  Shot s{W, {}, {}, {}};
  s.paint = paint_image(d, {1, 0, 0, 1, 0, 0}, W, H, images.resources(), store, s.placed);
  const Paints paints({}, {}, {}, nullptr, s.placed);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const C4 c = colour_at(s.paint, paints, x, y);
      s.pixels.push_back({c[0] * 0x1p-24, c[1] * 0x1p-24, c[2] * 0x1p-24, c[3] * 0x1p-24});
    }
  return s;
}
scene::Affine2d turned(double degrees, double sx, double sy, double e, double f) {
  const double t = degrees * std::numbers::pi / 180, c = std::cos(t), s = std::sin(t);
  return {c * sx, s * sx, -s * sy, c * sy, e, f};
}
double apart(const Shot& a, const Shot& b) {  // in codes of 255
  double most = 0;
  for (size_t i = 0; i < a.pixels.size(); ++i)
    for (size_t k = 0; k < 4; ++k) most = std::max(most, std::fabs(a.pixels[i][k] - b.pixels[i][k]) * 255);
  return most;
}

auto noise(uint32_t seed, bool opaque) {
  return [rng = std::mt19937(seed), opaque](uint32_t, uint32_t) mutable {
    const auto one = [&] { return double(rng() % 256) / 255; };
    return Pixel{one(), one(), one(), opaque ? 1 : one()};
  };
}

TEST(Image, AtOneToOneItIsItsOwnPixelsAndGoesOnAsItsEdge) {
  Images images;
  ImageStore store;
  for (const bool opaque : {false, true}) {
    auto at = noise(3, opaque);
    std::vector<Pixel> own;
    const auto image = images.add(23, 17, [&](uint32_t x, uint32_t y) { return own.emplace_back(at(x, y)); });
    for (const double scale : {1., 1 + 1e-9}) {
      const Shot s = shoot(images, image, {scale, 0, 0, scale, 5, 4}, 40, 30, store);
      EXPECT_EQ((s.paint.what & PAINT_OPAQUE) != 0, opaque);
      for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 40; ++x) {
          const Pixel& p = own[size_t(std::clamp(y - 4, 0, 16) * 23 + std::clamp(x - 5, 0, 22))];
          for (size_t k = 0; k < 4; ++k) ASSERT_NEAR(s.at(x, y)[k], k == 3 ? p[3] : p[k] * p[3], .51 / 255) << x << " " << y << " " << k;
        }
    }
  }
}

TEST(Image, OneColourStaysThatUnderAnyMap) {
  Images images;
  ImageStore store;
  std::mt19937 rng(5);
  const auto unit = [&] { return double(rng() % 65536) / 65536; };
  const auto image = images.add(37, 90, [](uint32_t, uint32_t) { return Pixel{.8, .4, .2, 1}; });
  for (int k = 0; k < 60; ++k) {
    const Shot s = shoot(images, image, turned(360 * unit(), std::exp2(9 - 16 * unit()), std::exp2(9 - 16 * unit()), 30 * unit(), 30 * unit()), 12, 9, store);
    for (const auto& p : s.pixels) {
      ASSERT_EQ(p[3], 1);
      for (size_t c = 0; c < 3; ++c) ASSERT_NEAR(p[c], (std::array{.8, .4, .2}[c]), 1e-5) << k;
    }
  }
}

TEST(Image, ASmoothPictureIsItselfUnderAnyMap) {
  Images images;
  ImageStore store;
  constexpr double W = 640, H = 480;
  const auto wave = [](double x, double y, double period) { return .5 + .45 * std::sin(2 * std::numbers::pi * (x + .6 * y) / period); };
  for (const double scale : {3., 1.3, .8, .55, .3, .12, .04})
    for (const double squeeze : {1., .4, .1}) {
      // Forty of the frame's pixels a wave along the image's shorter side.
      const double period = 40 / (scale * squeeze);
      const auto image = images.add(uint32_t(W), uint32_t(H), [&](double x, double y) { return Pixel{wave(x + .5, y + .5, period), 0, 0, 1}; });
      for (const double degrees : {0., 33.}) {
        const auto m = turned(degrees, scale, scale * squeeze, 32, 24);
        const scene::Affine2d place{m[0], m[1], m[2], m[3], 32 - m[0] * W / 2 - m[2] * H / 2, 24 - m[1] * W / 2 - m[3] * H / 2};
        const Shot s = shoot(images, image, place, 64, 48, store);
        const double det = m[0] * m[3] - m[1] * m[2];
        double most = 0;
        for (int y = 0; y < 48; ++y)
          for (int x = 0; x < 64; ++x) {
            const double X = x + .5 - place[4], Y = y + .5 - place[5];
            const double u = (m[3] * X - m[2] * Y) / det, v = (m[0] * Y - m[1] * X) / det, edge = 3 / (scale * squeeze);
            if (u < edge || v < edge || u > W - edge || v > H - edge) continue;
            most = std::max(most, std::fabs(s.at(x, y)[0] - wave(u, v, period)) * 255);
          }
        EXPECT_LT(most, 2) << scale << " by " << squeeze << ", " << degrees << " degrees";
      }
    }
}

TEST(Image, WhatIsFinerThanAPixelIsItsMean) {
  Images images;
  ImageStore store;
  const auto checks = images.add(512, 512, [](uint32_t x, uint32_t y) { const double v = (x + y) & 1; return Pixel{v, v, v, 1}; });
  const auto lines = images.add(512, 512, [](uint32_t x, uint32_t y) { const double v = (x + 2 * y) % 5 < 2; return Pixel{v, v, v, 1}; });
  for (const double degrees : {0., 7., 45.})
    for (const auto& [scale, squeeze] : {std::pair{.5, 1.}, {.31, 1.}, {.26, .5}, {.09, 1.}, {.2, .2}})
      for (const auto& [image, mean] : {std::pair{checks, .5}, {lines, .4}}) {
        const Shot s = shoot(images, image, turned(degrees, scale, scale * squeeze, degrees > 0 ? 12 : 0, 0), 16, 12, store);
        for (int y = 5; y < 8; ++y)
          for (int x = 6; x < 10; ++x)
            EXPECT_NEAR(s.at(x, y)[0], mean, scale > .3 && image == lines ? .12 : .04) << scale << " by " << squeeze << ", " << degrees << " degrees " << x << " " << y;
      }
}

// A colour and a map of numbers made from the same bytes.
TEST(Image, APlanesHatchAveragesLightAndItsGrainAveragesNumbers) {
  Images images;
  ImageStore store;
  const auto hatch = images.add(128, 64, [](uint32_t x, uint32_t) {
    const double v = x & 1;
    return Pixel{v, v, v, 1};
  });
  const scene::Affine2d map{1, 0, 0, 1, 0, 0};
  const auto numbers = place_image({hatch}, false, map, images.resources(), store, true);
  ASSERT_TRUE(numbers);
  scene::Draw2 d;
  scene::PictureUse use;
  use.image = hatch, use.place = map;
  d.picture = std::make_shared<scene::PictureUse>(use), d.color = {1, 1, 1, 1}, d.opacity = 1;
  PlacedNet plane;
  plane.leans = true;
  std::vector<PlacedPicture> placed;
  paint_image(d, map, 128, 64, images.resources(), store, placed, &plane);
  ASSERT_EQ(placed.size(), 1u);
  for (float height : {1.f, 4.f, 5.5f}) {
    PixelPlace p{};
    p.leans = true, p.at = {63.5f, 31.5f, {8, 0, 0, height}};
    EXPECT_NEAR(grain_at(*numbers, p)[0], .5, .003);
    // Between two pixels that are as large as the picture's lies the mean of their codes, as flat; what one pixel sees of many is light.
    EXPECT_NEAR(image_at(placed[0], {1, 1, 1, 1}, p)[0] * 0x1p-24 * 255, height == 1 ? 127.5 : 187.52, .5) << height;
  }
  // White at a third opacity beside opaque black: a quarter of white's light, at two thirds alpha.
  use.image = images.add(128, 64, [](uint32_t x, uint32_t) { return x & 1 ? Pixel{1, 1, 1, 1. / 3} : Pixel{0, 0, 0, 1}; });
  d.picture = std::make_shared<scene::PictureUse>(use);
  paint_image(d, map, 128, 64, images.resources(), store, placed, &plane);
  ASSERT_EQ(placed.size(), 2u);
  PixelPlace p{};
  p.leans = true, p.at = {63.5f, 31.5f, {8, 0, 0, 4}};
  const auto c = image_at(placed[1], {1, 1, 1, 1}, p);
  EXPECT_NEAR(c[3] * 0x1p-24, 2. / 3, .001);
  EXPECT_NEAR(c[0] * 0x1p-24, .5371 * 2 / 3, .001);
}

// Seen large, what lies between an image's pixels is the same mix of their codes on a plane as flat.
TEST(Image, BetweenItsPixelsAPlaneMixesAsFlat) {
  Images images;
  ImageStore store;
  scene::PictureUse use;
  use.image = images.add(16, 16, noise(5, true)), use.place = {1, 0, 0, 1, 0, 0};
  scene::Draw2 d;
  d.picture = std::make_shared<scene::PictureUse>(use), d.color = {1, 1, 1, 1}, d.opacity = 1;
  PlacedNet plane;
  plane.leans = true;
  std::vector<PlacedPicture> placed;
  paint_image(d, {9, 0, 0, 9, 0, 0}, 144, 144, images.resources(), store, placed);
  paint_image(d, {9, 0, 0, 9, 0, 0}, 144, 144, images.resources(), store, placed, &plane);
  ASSERT_EQ(placed.size(), 2u);
  for (int y = 3; y < 144; y += 11)
    for (int x = 2; x < 144; x += 7) {
      PixelPlace p{};
      p.at = {float(x), float(y), {1, 0, 0, 1}};
      const auto flat = image_at(placed[0], {1, 1, 1, 1}, p);
      p.leans = true;
      const auto got = image_at(placed[1], {1, 1, 1, 1}, p);
      for (std::size_t k = 0; k < 4; ++k) EXPECT_NEAR(got[k] * 0x1p-24, flat[k] * 0x1p-24, .004) << x << " " << y << " " << k;
    }
}

TEST(Image, AStretchedPartOfABentPictureKeepsItsPixels) {
  Images images;
  ImageStore store;
  scene::PictureUse use;
  use.image = images.add(256, 256, [](uint32_t x, uint32_t) { return Pixel{double(x & 1), 0, 0, 1}; });
  use.place = {1, 0, 0, 1, 0, 0}, use.pixelated = true;
  scene::Draw2 d;
  d.picture = std::make_shared<scene::PictureUse>(use), d.color = {1, 1, 1, 1}, d.opacity = 1;
  PlacedNet plane;
  plane.leans = true, plane.within = 1;
  std::vector<PlacedPicture> placed;
  paint_image(d, {.125, 0, 0, .125, 0, 0}, 32, 32, images.resources(), store, placed, &plane);
  ASSERT_EQ(placed.size(), 1u);
  // On this triangle each pixel spans an eighth of the mean frame's: one pixel of the image.
  for (int x : {120, 121}) {
    PixelPlace p{};
    p.leans = true, p.at = {(x + .5f) / 8 - .5f, 16, {.125f, 0, 0, .125f}};
    EXPECT_NEAR(image_at(placed[0], {1, 1, 1, 1}, p)[0] * 0x1p-24, x & 1, .002);
  }
}

TEST(Image, SquarePixelsOnAPlaneDoNotJumpBetweenCopies) {
  Images images;
  ImageStore store;
  const auto image = images.add(128, 128, [](uint32_t x, uint32_t) { return Pixel{double(x >= 64), 0, 0, 1}; });
  const auto placed = place_image({image}, true, {1, 0, 0, 1, 0, 0}, images.resources(), store, true);
  for (float side : {2.f, 4.f, 8.f}) {
    const auto of = [&](float by) {
      PixelPlace p{};
      p.leans = true, p.at = {63.5f - .25f * side, 64, {by, 0, 0, by}};
      return image_at(*placed, {1, 1, 1, 1}, p)[0] * 0x1p-24;
    };
    EXPECT_NEAR(of(side - .0001f), of(side + .0001f), .001) << side;
  }
}

TEST(Image, NothingJumpsWhereTheReadersPartsChange) {
  Images images;
  ImageStore store;
  const auto image = images.add(300, 200, noise(9, false));
  // Where another copy begins, a second read, a third, and the longest a pixel is read along.
  for (const bool square : {false, true})
    for (const auto& [x, y] : {std::pair{1., 1.}, {.5, .5}, {.25, .25}, {1., 1 / 3.}, {1., .2}, {1., 1 / 15.}, {.5, 1 / 30.}, {2., 1.}}) {
      constexpr double e = 1e-5;
      const auto of = [&](double by) { return shoot(images, image, turned(20, x * by, y * by, 3, 5), 40, 30, store, {.pixelated = square}); };
      const auto longer = [&](double by) { return shoot(images, image, turned(20, x, y * by, 3, 5), 40, 30, store, {.pixelated = square}); };
      EXPECT_LT(apart(of(1 - e), of(1 + e)), .6) << x << " " << y << " " << square;
      EXPECT_LT(apart(longer(1 - e), longer(1 + e)), .6) << x << " " << y << " " << square;
    }
}

// Of an image that repeats, or is mirrored, past its sides: at one to one its own pixels there.
// Of numbers that a pixel sees 16 of one way, two that meet anywhere in it are told apart, each with its share: upright and on a plane.
TEST(Image, TwoStrokesThatMeetBesideAPixelsMiddleAreToldApart) {
  Images images;
  ImageStore store;
  const std::array<Pixel, 2> of{Pixel{40 / 255., 200 / 255., 80 / 255., 1}, Pixel{220 / 255., 60 / 255., 180 / 255., 1}};
  for (const uint32_t meet : {122u, 124u, 126u, 128u, 130u, 132u, 134u}) {  // the pixel's are 120 to 136
    const ImageSides numbers{images.add(256, 8, [&](uint32_t x, uint32_t) { return of[x >= meet]; }), schema::Spread::Pad, schema::Spread::Pad, true};
    for (const bool leans : {false, true}) {
      const auto placed = place_image(numbers, false, leans ? scene::Affine2d{1, 0, 0, 1, 0, 0} : scene::Affine2d{1. / 16, 0, 0, 1, .5, 0}, images.resources(), store, leans);
      ASSERT_TRUE(placed);
      PixelPlace place{};
      place.leans = leans, place.at = leans ? RestPlace{127.5f, 3.5f, {16, 0, 0, 1}} : RestPlace{8, 3};
      const auto mean = image_spread(*placed, place);
      const TwoStrokes two = image_two(*placed, place, mean[0], mean[1]);
      const bool turned = two.first[0] > two.second[0];
      const double left = (mean[0] - of[1][0]) / (of[0][0] - of[1][0]);
      EXPECT_NEAR(left, (meet - 120) / 16., .12) << meet << leans;  // a spline's, wider than the pixel
      for (size_t k = 0; k < 3; ++k) {
        EXPECT_NEAR(two.first[k], of[turned][k], 1e-6) << meet << leans;
        EXPECT_NEAR(two.second[k], of[!turned][k], 1e-6) << meet << leans;
      }
      EXPECT_NEAR(turned ? 1 - two.share : two.share, left, 1e-5) << meet << leans;
    }
  }
}

TEST(Image, ItIsThereAgainOrMirroredPastItsEdges) {
  Images images;
  ImageStore store;
  auto at = noise(3, true);
  std::vector<Pixel> own;
  const auto image = images.add(23, 17, [&](uint32_t x, uint32_t y) { return own.emplace_back(at(x, y)); });
  using enum schema::Spread;
  const auto of = [](int i, int n, schema::Spread s) {
    if (s == Pad) return std::clamp(i, 0, n - 1);
    const int m = ((i % (2 * n)) + 2 * n) % (2 * n);
    return s == Repeat ? m % n : std::min(m, 2 * n - 1 - m);
  };
  for (const auto u : {Pad, Repeat, Reflect})
    for (const auto v : {Repeat, Reflect, Pad})
      for (const int far : {0, 23 * 2000}) {
        const Shot s = shoot(images, image, {1, 0, 0, 1, 5. - far, 4. - far}, 90, 70, store, {.wrap_u = u, .wrap_v = v});
        for (int y = 0; y < 70; ++y)
          for (int x = 0; x < 90; ++x) {
            const Pixel& p = own[size_t(of(y - 4 + far, 17, v) * 23 + of(x - 5 + far, 23, u))];
            for (size_t k = 0; k < 3; ++k) ASSERT_NEAR(s.at(x, y)[k], p[k], .51 / 255) << int(u) << int(v) << " " << far << " " << x << " " << y;
          }
      }
}

// The endless picture of one that repeats has no seam, however it is turned and as small as it is, though its sides are odd:
// it is the smooth function it was drawn from.
TEST(Image, OneThatRepeatsHasNoSeam) {
  Images images;
  ImageStore store(size_t(512) << 20);
  constexpr double tau = 2 * std::numbers::pi;
  for (const auto& [W, H] : {std::pair{64u, 64u}, {101u, 77u}, {333u, 90u}}) {
    const auto wave = [W, H](double x, double y) { return Pixel{.5 + .4 * std::sin(tau * x / W), .5 + .4 * std::cos(tau * y / H), .5 + .3 * std::sin(tau * (x / W + y / H)), 1}; };
    const auto image = images.add(W, H, [&](uint32_t x, uint32_t y) { return wave(x + .5, y + .5); });
    // Mirrored, a picture whose slope is none at its sides goes on smoothly.
    const auto hill = [W, H](double x, double y) { return Pixel{.5 + .4 * std::cos(tau * x / 2 / W), .5 + .4 * std::cos(tau * y / 2 / H), .5, 1}; };
    const auto mirrored = images.add(W, H, [&](uint32_t x, uint32_t y) { return hill(x + .5, y + .5); });
    for (const double scale : {3., 1., .7, .5, .3, .17, .08}) {
      for (const double turn : {0., 31., 90.}) {
        const auto place = turned(turn, scale, scale, 13.3, 7.1);
        const Shot a = shoot(images, image, place, 80, 60, store, {.wrap_u = schema::Spread::Repeat, .wrap_v = schema::Spread::Repeat});
        const Shot b = shoot(images, mirrored, place, 80, 60, store, {.wrap_u = schema::Spread::Reflect, .wrap_v = schema::Spread::Reflect});
        const double det = place[0] * place[3] - place[1] * place[2];
        // A wave over fewer than some 12 pixels of the frame is flattened a little by any reader.
        const double near = scale * std::min(W, H) < 12 ? 32 : scale * std::min(W, H) < 24 ? 10 : 2.5;
        for (int y = 0; y < 60; ++y)
          for (int x = 0; x < 80; ++x) {
            const double px = x + .5 - place[4], py = y + .5 - place[5];
            const double u = (place[3] * px - place[2] * py) / det, v = (place[0] * py - place[1] * px) / det;
            const Pixel p = wave(u, v), q = hill(u, v);
            for (size_t k = 0; k < 3; ++k) {
              ASSERT_NEAR(a.at(x, y)[k] * 255, p[k] * 255, near) << W << " " << scale << " " << turn << " " << x << " " << y << " " << k;
              ASSERT_NEAR(b.at(x, y)[k] * 255, q[k] * 255, near) << W << " " << scale << " " << turn << " " << x << " " << y << " " << k;
            }
          }
      }
    }
  }
}

// One far smaller than a pixel is its mean, wherever it lies.
TEST(Image, OneThatRepeatsWithinAPixelIsItsMean) {
  Images images;
  ImageStore store;
  const auto image = images.add(40, 30, [](uint32_t x, uint32_t) { return x < 20 ? Pixel{1, 0, .5, 1} : Pixel{0, 1, .5, 1}; });
  for (const double scale : {1e-2, 1e-3, 1e-5}) {
    const Shot s = shoot(images, image, turned(20, scale, scale, 9, 4), 30, 20, store, {.wrap_u = schema::Spread::Repeat, .wrap_v = schema::Spread::Reflect});
    for (const auto& p : s.pixels)
      for (size_t k = 0; k < 3; ++k) ASSERT_NEAR(p[k], .5, .02) << scale;
  }
}

TEST(Image, SquarePixelsKeepTheirEdges) {
  Images images;
  ImageStore store;
  auto at = noise(4, true);
  std::vector<Pixel> own;
  const auto image = images.add(9, 7, [&](uint32_t x, uint32_t y) { return own.emplace_back(at(x, y)); });
  const Shot s = shoot(images, image, {8.3, 0, 0, 8.3, 0, 0}, 70, 55, store, {.pixelated = true});
  for (int y = 0; y < 55; ++y)
    for (int x = 0; x < 70; ++x) {
      const double u = (x + .5) / 8.3, v = (y + .5) / 8.3;
      const auto clear = [](double a) { return std::fabs(a - std::round(a)) * 8.3 > .51; };  // the pixel meets no edge
      if (!clear(u) || !clear(v) || u > 9 || v > 7) continue;
      for (size_t k = 0; k < 3; ++k) ASSERT_NEAR(s.at(x, y)[k], own[size_t(int(v) * 9 + int(u))][k], 1e-6) << x << " " << y;
    }
}

TEST(Image, ATintTakesItsAlphaAlone) {
  Images images;
  ImageStore store;
  const auto half = images.add(4, 4, [](uint32_t, uint32_t) { return Pixel{1, 1, 1, .6}; });
  const auto full = images.add(4, 4, [](uint32_t, uint32_t) { return Pixel{1, 1, 1, 1}; });
  const scene::Vec4 red{1, 0, .5f, .5f};
  const scene::Affine2d place{3, 0, 0, 3, 0, 0};
  EXPECT_NEAR(shoot(images, half, place, 8, 8, store, {.tinted = true}, red).at(3, 3)[2], .6 * .25, 1e-5);
  EXPECT_NEAR(shoot(images, half, place, 8, 8, store, {.tinted = true, .inverse = true}, red).at(3, 3)[0], .4 * .5, 1e-5);
  const auto solid = shoot(images, full, place, 8, 8, store, {.tinted = true}, red);
  EXPECT_EQ(solid.paint.kind(), PAINT_SOLID);
  EXPECT_NEAR(solid.at(1, 1)[3], .5, 1e-6);
  EXPECT_EQ(shoot(images, full, place, 8, 8, store, {.tinted = true, .inverse = true}, red).at(1, 1)[3], 0);
  // An opaque image that fades isn't opaque.
  const auto faded = shoot(images, full, place, 8, 8, store, {}, {0, 0, 0, 1}, .5f);
  EXPECT_FALSE(faded.paint.what & PAINT_OPAQUE);
  EXPECT_NEAR(faded.at(1, 1)[0], .5, 1e-6);
}

// A picture of some things on nothing, under all kinds of maps: each tile that is told is what it is told to be, and most
// that could be are.
TEST(Image, TilesAreToldWhereItShowsNothingOrHidesAll) {
  Images images;
  std::mt19937 rng(7);
  const auto within = [&](double a, double b) { return a + (b - a) * double(rng()) / 4294967296.; };
  std::vector<std::array<double, 5>> things;  // where, half their sides, and how soft: 0 for sharp ones
  for (int k = 0; k < 9; ++k) things.push_back({within(0, 300), within(0, 210), within(5, 70), within(5, 70), k % 3 ? 0 : within(1, 20)});
  const auto image = images.add(300, 210, [&](uint32_t x, uint32_t y) {
    double alpha = 0;
    for (const auto& [u, v, w, h, soft] : things) {
      const double out = std::max(std::fabs(x - u) - w, std::fabs(y - v) - h);
      alpha = std::max(alpha, soft ? std::clamp(-out / soft, 0., 1.) : double(out < 0));
    }
    return Pixel{.8, double(x % 7) / 7, double(y % 5) / 5, alpha};
  });
  ImageStore store;
  Told all;
  for (int k = 0; k < 120; ++k) {
    const double size = std::exp2(within(-4, 3)), uneven = k % 4 ? 1 : std::exp2(within(-3, 3));
    scene::PictureUse use;
    use.pixelated = k % 5 == 1, use.tinted = k % 7 == 2, use.inverse = k % 14 == 2;
    if (k % 6 == 3) use.wrap_u = schema::Spread::Repeat, use.wrap_v = schema::Spread::Reflect;
    const Shot s = shoot(images, image, turned(k % 3 ? within(-180, 180) : 0, size, k % 11 == 5 ? -size * uneven : size * uneven, within(-60, 250), within(-60, 180)),
                         320, 240, store, use, {.3f, .6f, .9f, 1}, k % 9 == 4 ? .5f : 1);
    const Paints of({}, {}, {}, nullptr, s.placed);
    all.look(s.paint, of, 320, 240);
    if (HasFailure()) FAIL() << "at map " << k;
  }
  EXPECT_GT(all.told[1], .3 * all.are[1]);  // many lie past its edges, where things end that are cut there
  EXPECT_GT(all.told[2], .5 * all.are[2]);
  EXPECT_GT(all.told[2], 1000);
}

// Much reduced, in a shape that goes on past it: there it is its outermost pixels, each of many of the image's.
TEST(Image, TilesPastItsEdgesAreToldByAllThatItsLastPixelsAreOf) {
  Images images;
  ImageStore store;
  Told all;
  for (const bool inside : {false, true})
    for (const uint32_t border : {1u, 3u, 8u, 20u}) {
      const auto image = images.add(512, 384, [&](uint32_t x, uint32_t y) {
        const bool in = std::min({x, y, 511 - x, 383 - y}) >= border;
        return Pixel{.8, .4, .2, double(in == inside)};
      });
      for (const double size : {1. / 5, 1. / 8, 1. / 14, 1. / 32}) {
        const Shot s = shoot(images, image, {size, 0, 0, size, 100.3, 90.6}, 320, 240, store);
        all.look(s.paint, Paints({}, {}, {}, nullptr, s.placed), 320, 240);
        if (HasFailure()) FAIL() << "a border of " << border << " at " << size << (inside ? ", clear" : ", opaque");
      }
    }
}

TEST(Image, CopiesAreMadeOnceAndTheOldestGoFirst) {
  Images images;
  ImageStore store(size_t(1) << 19);
  const auto a = images.add(512, 512, noise(1, true)), b = images.add(512, 512, noise(2, true)), c = images.add(16, 16, noise(3, true));
  EXPECT_EQ(shoot(images, a, turned(0, .3, .3, 0, 0), 20, 20, store).placed[0].copies[0]->width, 256u);
  const auto made = store.made();
  EXPECT_EQ(made, 2u);  // a half and a quarter
  shoot(images, a, turned(12, .3, .3, 2, 0), 20, 20, store);
  EXPECT_EQ(store.made(), made);
  // Of a draw past the frame no copy is made.
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{30, 0}, {40, 0}, {30, 9}}));
  d.color = {0, 0, 0, 1}, d.opacity = 1, d.paint = scene::PaintKind::Picture;
  d.picture = std::make_shared<scene::PictureUse>(scene::PictureUse{.image = c});
  std::vector<PlacedPicture> none;
  EXPECT_EQ(paint_image(d, {1, 0, 0, 1, 0, 0}, 20, 20, images.resources(), store, none).kind(), PAINT_SOLID);
  EXPECT_EQ(store.made(), made);
  shoot(images, b, turned(0, .3, .3, 0, 0), 20, 20, store);
  EXPECT_LE(store.bytes(), size_t(1) << 19);
  shoot(images, a, turned(0, .3, .3, 0, 0), 20, 20, store);
  EXPECT_EQ(store.made(), 3 * made);
}

// What a frame asks of an image that it shows doesn't go with its copies: it is known without the image's pixels being read again.
TEST(Image, WhereAnImageIsSeenIsKnownWithoutItsCopies) {
  Images images;
  const auto a = images.add(512, 512, noise(1, false)), b = images.add(512, 512, noise(2, false));
  std::map<ir::Hash, int> read;
  const CpuResources resources = [&](const ir::Hash& h) { return ++read[h], images.resources()(h); };
  ImageStore store(size_t(3) << 19);
  for (int k = 0; k < 4; ++k)
    for (const auto& h : {a, b}) store.copy({h}, 0, resources);  // of which one at a time finds room
  const auto before = read;
  EXPECT_GT(before.at(a), 2);
  for (const auto& h : {a, b}) EXPECT_EQ(store.extent({h}, resources).copies, 10u);
  EXPECT_EQ(read, before);
}

TEST(Image, AFileThatIsNoneIsSaid) {
  Images images;
  ImageStore store;
  images.all.push_back({1, 2, 3});
  EXPECT_THROW(shoot(images, Images::name(0), {1, 0, 0, 1, 0, 0}, 4, 4, store), std::invalid_argument);
}

// What a shader is asked to paint: the pixels that a draw can touch, and where its own space and its box lie from their corner.
struct Shaded {
  scene::Draw2 d;
  explicit Shaded(std::vector<scene::Vec2> points, scene::Affine2d place = {1, 0, 0, 1, 0, 0}, std::array<double, 4> box = {0, 0, 40, 20}) {
    std::vector<uint8_t> verbs(points.size(), 1);
    verbs[0] = 0;
    d.geometry = scene::GeometryRef::generated(scene::make_path32(verbs, points));
    d.transform = {1, 0, 0, 1, 0, 0}, d.color = {0, 0, 0, 1}, d.opacity = 1, d.paint = scene::PaintKind::Shader;
    d.shader = scene::make_shader_use({std::make_shared<scene::ShaderCall>(), place, box, {}});
  }
  std::optional<ShaderPicture> at(const scene::Affine2d& px) const { return shader_picture(d, *d.shader, px, 640, 360, {}); }
};
const std::vector<scene::Vec2> kBar{{0, 0}, {40, 0}, {40, 20}, {0, 20}};

TEST(ShaderPicture, IsOfThePixelsThatAFillOrAStrokeCanTouch) {
  Shaded bar(kBar);
  const auto fill = bar.at({1, 0, 0, 1, 100, 200});
  ASSERT_TRUE(fill);
  EXPECT_EQ((std::array{fill->x, fill->y, fill->width, fill->height}), (std::array<uint32_t, 4>{96, 192, 48, 32}));
  EXPECT_FALSE(bar.at({1, 0, 0, 1, 700, 0}));
  EXPECT_EQ(bar.at({1, 0, 0, 1, -30, 350})->x, 0u);
  // A stroke 6 wide with mitres of up to 4 of that reaches 12 past it, under a map twice as large 24, and no further.
  bar.d.stroke = scene::Stroke{6};
  for (const double size : {1., 2.}) {
    const auto line = bar.at({size, 0, 0, size, 100, 200});
    ASSERT_TRUE(line);
    EXPECT_LE(line->x, 100 - 12 * size);
    EXPECT_GE(line->x + 20, 100 - 12 * size);
    EXPECT_GE(line->x + line->width, 100 + 52 * size);
    EXPECT_LE(line->x + line->width, 120 + 52 * size);
  }
  bar.d.place = scene::Place::InView, bar.d.placement = {.5, 0, 0, .5, 0, 0}, bar.d.width_in_view = 3, bar.d.transform = {};
  const auto seen = bar.at({1, 0, 0, 1, 100, 200});  // by a camera that shows it twice as large: 6 wide again
  ASSERT_TRUE(seen);
  EXPECT_LE(seen->x, 88u);
    EXPECT_GE(seen->x + 20, 88u);
  EXPECT_FALSE(bar.at({1, 0, 0, 1, 700, 0}));
}

TEST(ShaderPicture, ItsBoxLiesInTheShapesOwnCoordinatesWhateverItsPlace) {
  const auto told = [](const ShaderPicture& s, double x, double y) {  // at the pixel (x, y)
    const double u = x - s.x, v = y - s.y;
    std::array<double, 4> out;
    for (size_t k = 0; k < 2; ++k) out[k] = s.from[k] + s.turn[k] * u + s.turn[k + 2] * v, out[k + 2] = s.from[k + 2] + s.box_turn[k] * u + s.box_turn[k + 2] * v;
    return out;
  };
  const scene::Affine2d px{2, 0, 0, 2, 100.5, 200.5};
  // (10, 5) of the bar, a quarter along either side: with a place, and with the bar's origin moved to a corner of it, as it is
  // for a draw seen from very near.
  const auto plain = told(*Shaded(kBar).at(px), 120, 210), placed = told(*Shaded(kBar, {5, 0, 0, 5, 10, 0}).at(px), 120, 210);
  for (size_t k = 0; k < 4; ++k) EXPECT_NEAR(plain[k], (std::array{10., 5., .25, .25})[k], 1e-5) << k;
  for (size_t k = 0; k < 4; ++k) EXPECT_NEAR(placed[k], (std::array{0., 1., .25, .25})[k], 1e-5) << k;
  std::vector<scene::Vec2> moved = kBar;
  for (auto& p : moved) p[0] -= 40, p[1] -= 20;
  const auto near = told(*Shaded(moved, {1, 0, 0, 1, -40, -20}, {-40, -20, 0, 0}).at({2, 0, 0, 2, 180.5, 240.5}), 120, 210);
  for (size_t k = 0; k < 4; ++k) EXPECT_NEAR(near[k], plain[k], 1e-5) << k;
}

}  // namespace
}  // namespace palladion::render::coverage2d
