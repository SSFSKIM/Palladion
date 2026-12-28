// The smaller copies of a picture: whose mean each texel is.
#include <gtest/gtest.h>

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

}  // namespace
