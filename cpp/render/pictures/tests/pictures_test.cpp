// The smaller copies of a picture: whose mean each texel is.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <vector>

#include "../src/halve_lanes.h"
#include "palladion/ir/schema.h"
#include "palladion/render/pictures/pictures.h"

namespace {

using namespace palladion;
using render::pictures::Kind;
using Bytes = std::vector<std::uint8_t>;

double light(double b) { return b / 255 <= 0.04045 ? b / 255 / 12.92 : std::pow((b / 255 + 0.055) / 1.055, 2.4); }
double encoded(double v) { return 255 * (v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055); }

/// All the copies' texels after the picture's own.
Bytes copies(Kind kind, std::uint32_t w, std::uint32_t h, const Bytes& pixels) {
  Bytes all(gpu::textureBytes(render::pictures::texture(kind, w, h)));
  render::pictures::write(kind, w, h, pixels, std::as_writable_bytes(std::span(all)));
  EXPECT_EQ(std::memcmp(all.data(), pixels.data(), pixels.size()), 0);
  return Bytes(all.begin() + std::ptrdiff_t(pixels.size()), all.end());
}

TEST(Pictures, HalvesDownToOneTexel) {
  const gpu::TextureDesc d = render::pictures::texture(Kind::Color, 7, 3);
  EXPECT_EQ(d.levels, 3u);  // 7 x 3, 3 x 1, 1 x 1
  EXPECT_EQ(gpu::textureBytes(d), (21u + 3u + 1u) * 4u);
  EXPECT_EQ(render::pictures::texture(Kind::Numbers, 1, 1).levels, 1u);
  EXPECT_EQ(render::pictures::texture(Kind::Numbers, 1024, 5).levels, 11u);
}

TEST(Pictures, AColourIsAMeanOfLightByItsAlpha) {
  // Black and white: half the light, and not the code half way.
  Bytes c = copies(Kind::Color, 2, 1, {0, 0, 0, 255, 255, 255, 255, 255});
  EXPECT_EQ(c, (Bytes{188, 188, 188, 255}));
  // Red at a quarter of blue's alpha, beside texels that are clear and green.
  c = copies(Kind::Color, 2, 2, {255, 0, 0, 51, 0, 0, 255, 204, 0, 255, 0, 0, 0, 255, 0, 0});
  EXPECT_NEAR(c[0], encoded(0.2), 0.51);
  EXPECT_EQ(c[1], 0);
  EXPECT_NEAR(c[2], encoded(0.8), 0.51);
  EXPECT_EQ(c[3], 64);  // (51 + 204) / 4
  // Clear everywhere: its colour stays.
  c = copies(Kind::Color, 2, 1, {200, 10, 0, 0, 200, 10, 0, 0});
  EXPECT_EQ(c, (Bytes{200, 10, 0, 0}));
}

TEST(Pictures, NumbersAreMeansOfNumbers) {
  EXPECT_EQ(copies(Kind::Numbers, 2, 1, {0, 100, 255, 0, 255, 101, 255, 0}), (Bytes{128, 101, 255, 0}));
}

TEST(Pictures, ANormalMapsTexelsAreUnitAndItsCopiesAsShortAsTheyDiffer) {
  // Half as long as a unit vector, and one that leans as far the other way: their mean is upright, and short.
  const Bytes two{166, 128, 179, 9, 51, 128, 230, 9};
  Bytes all(gpu::textureBytes(render::pictures::texture(Kind::Normals, 2, 1)));
  render::pictures::write(Kind::Normals, 2, 1, two, std::as_writable_bytes(std::span(all)));
  EXPECT_NEAR(all[0], 204, 1);
  EXPECT_NEAR(all[2], 230, 1);
  EXPECT_NEAR(all[4], 51, 1);
  EXPECT_NEAR(all[8], 128, 1);
  EXPECT_NEAR(all[10], 230, 1);
  EXPECT_EQ(all[3], 9);
}

TEST(Pictures, AnImageWithHolesSaysHowMuchOfEachTexelIsNone) {
  // Four by two: the left half clear, and of the right one texel under the threshold.
  Bytes px;
  for (const int a : {0, 0, 200, 200, 0, 0, 90, 200}) px.insert(px.end(), {1, 2, 3, std::uint8_t(a)});
  Bytes all(gpu::textureBytes(render::pictures::texture(Kind::Cut, 4, 2)));
  ASSERT_EQ(all.size(), (8u + 2u + 1u) * 2);
  render::pictures::write(Kind::Cut, 4, 2, px, std::as_writable_bytes(std::span(all)), 128);
  const int alphas[] = {0, 0, 200, 200, 0, 0, 90, 200};
  for (std::size_t i = 0; i < 8; ++i) EXPECT_EQ(all[2 * i], alphas[i]);
  EXPECT_EQ(all[1], 0);
  EXPECT_EQ(all[7], 255);  // the farthest from the holes
  // Each copy has the mean of what it covers.
  const double right = (all[5] + all[7] + all[13] + all[15]) / 4.;
  EXPECT_NEAR(all[19], right, .51);
  EXPECT_GT(all[19], 120);
  EXPECT_LT(all[19], 230);
  EXPECT_NEAR(all[21], (all[17] + all[19]) / 2., .51);
  // A threshold under all but the clear ones.
  render::pictures::write(Kind::Cut, 4, 2, px, std::as_writable_bytes(std::span(all)), 1);
  EXPECT_EQ(all[19], 255);
}

TEST(Pictures, ATexelAcrossAnEdgeCountsByItsShare) {
  // Three into one, five into two: of five, each takes two and half of the middle.
  Bytes five;
  for (const int v : {10, 20, 100, 60, 90}) five.insert(five.end(), {std::uint8_t(v), std::uint8_t(v), std::uint8_t(v), 255});
  const Bytes c = copies(Kind::Numbers, 5, 1, five);
  ASSERT_EQ(c.size(), 12u);  // 2 x 1, 1 x 1
  EXPECT_EQ(c[0], 32);       // (10 + 20 + 50) / 2.5
  EXPECT_EQ(c[4], 80);
  EXPECT_EQ(c[8], 56);
  // The mean of the whole at every size, whatever the sides are.
  for (const auto& [w, h] : {std::pair(13u, 7u), {64u, 64u}, {100u, 3u}, {1u, 31u}}) {
    Bytes p;
    double sum = 0, straight = 0;
    for (std::uint32_t k = 0; k < w * h; ++k) {
      const std::uint8_t v = std::uint8_t(k * 2654435761u >> 24);
      sum += light(v), straight += v;
      p.insert(p.end(), {v, v, v, 255});
    }
    const Bytes of_light = copies(Kind::Color, w, h, p), of_numbers = copies(Kind::Numbers, w, h, p);
    EXPECT_NEAR(of_light[of_light.size() - 4], encoded(sum / (w * h)), 0.6) << w << " x " << h;
    EXPECT_NEAR(of_numbers[of_numbers.size() - 4], straight / (w * h), 0.6) << w << " x " << h;
  }
}

TEST(Pictures, EveryProcessorHalvesAlike) {
  namespace lanes = render::pictures::lanes;
  std::uint32_t seed = 1;
  const auto next = [&] { return std::uint8_t((seed = seed * 1664525u + 1013904223u) >> 24); };
  for (const bool opaque : {true, false})
    for (const bool of_light : {true, false})
      for (std::size_t n = 1; n < 12; ++n) {
        Bytes px(n * 2 * 4 * 2);
        for (std::size_t i = 0; i < px.size(); ++i) px[i] = i % 4 < 3 ? next() : opaque ? 255 : i / 8 % 3 ? next() : 0;
        const std::uint8_t *a = px.data(), *b = a + n * 8;
        std::vector<float> made(n * 4), same(n * 4), once(n / 2 * 4 + 4), twice(once);
        Bytes bytes(n * 4), others(n * 4), small(once.size()), smaller(small);
        const lanes::Halve& base = *lanes::halve_named("base");
        base.first(a, b, n, of_light, made.data(), bytes.data());
        base.next(made.data(), made.data(), n / 2, of_light, once.data(), small.data());
        for (std::size_t x = 0; x < n; ++x) {
          const std::uint8_t* t[4] = {a + 8 * x, a + 8 * x + 4, b + 8 * x, b + 8 * x + 4};
          double alpha = 0;
          for (const auto* p : t) alpha += p[3] / 4.;
          EXPECT_NEAR(bytes[4 * x + 3], alpha, .501);
          for (std::size_t k = 0; k < 3; ++k) {
            double sum = 0;
            for (const auto* p : t) sum += of_light ? light(p[k]) * (alpha > 0 ? p[3] / alpha : 1) / 4 : p[k] / 4.;
            EXPECT_NEAR(bytes[4 * x + k], of_light ? encoded(sum) : sum, .53) << n << " " << x;
          }
        }
        for (const char* name : {"avx2", "avx512"})
          if (const lanes::Halve* wide = lanes::halve_named(name)) {
            wide->first(a, b, n, of_light, same.data(), others.data());
            wide->next(made.data(), made.data(), n / 2, of_light, twice.data(), smaller.data());
            EXPECT_EQ(others, bytes) << name << " " << n;
            EXPECT_EQ(same, made) << name << " " << n;
            EXPECT_EQ(smaller, small) << name << " " << n;
            EXPECT_EQ(twice, once) << name << " " << n;
          }
      }
}

TEST(Pictures, TheStoreIsToldWhatItLoads) {
  schema::ImageDataT image;
  image.width = 2, image.height = 2;
  image.pixels = Bytes(16, 255);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(schema::ImageData::Pack(b, &image));
  const ir::Hash id = ir::blake3({b.GetBufferPointer(), b.GetSize()});
  const auto r = render::pictures::request(Kind::Color, {id}, [&](const ir::Hash& h) {
    return h == id ? std::span<const std::uint8_t>(b.GetBufferPointer(), b.GetSize()) : std::span<const std::uint8_t>{};
  });
  EXPECT_EQ(r.layout, "picture.color");
  const auto layout = r.loader->measure(id);
  EXPECT_EQ(layout.bytes, 20u);
  EXPECT_EQ(layout.texture.format, gpu::Format::RGBA8UnormSrgb);
  Bytes to(20);
  r.loader->write(id, layout, std::as_writable_bytes(std::span(to)));
  EXPECT_EQ(to, Bytes(20, 255));
  EXPECT_THROW(r.loader->measure(ir::Hash{}), std::runtime_error);
}

// ---- a sky's picture as it is mirrored

using Light = std::array<double, 3>;
struct Sky {
  std::uint32_t width;
  std::vector<std::vector<Light>> levels;
  static Light way(std::uint32_t w, std::uint32_t h, std::uint32_t x, std::uint32_t y) {
    const double a = 2 * M_PI * ((x + .5) / w - .5), d = M_PI * (y + .5) / h;
    return {std::sin(d) * std::sin(a), std::sin(d) * std::cos(a), std::cos(d)};
  }
};
template <class F>
Sky mirrored(std::uint32_t width, F&& light, std::vector<render::pictures::Cap> caps = {}) {
  const std::uint32_t height = width / 2;
  std::vector<_Float16> halves;
  for (std::uint32_t y = 0; y < height; ++y)
    for (std::uint32_t x = 0; x < width; ++x)
      for (const double c : light(Sky::way(width, height, x, y))) halves.push_back(_Float16(c));
  const gpu::TextureDesc d = render::pictures::sky_texture(width);
  std::vector<std::byte> all(gpu::textureBytes(d));
  render::pictures::write_sky(width, height, {reinterpret_cast<const std::uint8_t*>(halves.data()), halves.size() * 2}, caps, all);
  Sky out{d.width, {}};
  const std::byte* at = all.data();
  for (std::uint32_t k = 0; k < d.levels; ++k) {
    auto& level = out.levels.emplace_back(std::size_t(std::max(1u, d.width >> k)) * std::max(1u, d.height >> k));
    for (Light& c : level) {
      _Float16 v[4];
      std::memcpy(v, at, sizeof v), at += sizeof v;
      c = {double(v[0]), double(v[1]), double(v[2])};
    }
  }
  EXPECT_EQ(at, all.data() + all.size());
  return out;
}

TEST(SkyPicture, AnEvenSkyIsEvenInEverySize) {
  const Sky s = mirrored(64, [](const Light&) { return Light{1, 2, .5}; });
  ASSERT_EQ(s.levels.size(), 7u);
  for (const auto& level : s.levels)
    for (const Light& c : level) {
      EXPECT_NEAR(c[0], 1, 2e-3);
      EXPECT_NEAR(c[1], 2, 4e-3);
      EXPECT_NEAR(c[2], .5, 1e-3);
    }
}

TEST(SkyPicture, ASpotIsAsWideAndAsBrightWhereverItStands) {
  // Overhead, slanting and at the horizon, across the seam: in each size as wide as that blurs, .6 of a texel of its horizon.
  for (const Light& to : {Light{0, 0, 1}, Light{.6, 0, .8}, Light{0, -1, 0}, Light{0, .28, -.96}}) {
    const Sky s = mirrored(256, [&](const Light& d) { return d[0] * to[0] + d[1] * to[1] + d[2] * to[2] > std::cos(.03) ? Light{100, 100, 100} : Light{}; });
    double first = 0;
    for (std::size_t k = 0; k < 6; ++k) {
      const std::uint32_t w = 256u >> k, h = w / 2;
      double sum = 0, wide = 0;
      for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x) {
          const Light d = Sky::way(w, h, x, y);
          const double share = s.levels[k][y * w + x][0] * std::sin(M_PI * (y + .5) / h) / (double(w) * h);
          sum += share, wide += share * 2 * (1 - (d[0] * to[0] + d[1] * to[1] + d[2] * to[2]));
        }
      if (!k) first = sum;
      const double blur = .6 * 2 * M_PI / w, spread = std::sqrt(wide / sum / 2);
      EXPECT_NEAR(sum / first, 1, .05) << "size " << w << ", height " << to[2];
      if (k) EXPECT_NEAR(spread / std::sqrt(blur * blur + .015 * .015), 1, .15) << "size " << w << ", height " << to[2];
    }
  }
}

TEST(SkyPicture, WhatALampStandsForIsScaledDownToItsLevel) {
  const auto sun = [](const Light& d) { return d[2] > std::cos(.1) ? Light{50, 50, 25} : Light{1, 1, 1}; };
  const Sky s = mirrored(256, sun, {{{0, 0, 1}, .2f, 2}});
  const Light c = s.levels[0][3];
  EXPECT_NEAR(c[0], c[1], 1e-6);
  EXPECT_NEAR(c[2] / c[0], .5, 1e-3);
  EXPECT_GT(c[0], 1.9);
  EXPECT_LT(c[0], 2.2);
  EXPECT_NEAR(s.levels[0][64 * 256][0], 1, 1e-6);  // and what is no brighter stays
}

TEST(SkyPicture, OneOfAnySizeIsReadBySizesOfPowersOfTwo) {
  EXPECT_EQ(render::pictures::sky_texture(6000).width, 4096u);
  EXPECT_EQ(render::pictures::sky_texture(8192).height, 2048u);
  const Sky s = mirrored(100, [](const Light& d) { return Light{1 + d[2], 1, 1}; });
  ASSERT_EQ(s.width, 64u);
  for (std::uint32_t y = 0; y < 32; ++y) EXPECT_NEAR(s.levels[0][y * 64 + 5][0], 1 + std::cos(M_PI * (y + .5) / 32), .02);
}

}  // namespace
