#include "palladion/render/coverage2d/encode.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace palladion::render::coverage2d {
namespace {

// kSrgbThreshold[k - 1] is the bit pattern of the smallest binary32 whose code is at least k, k = 1..255. The values
// are those of shaders/loop/srgb_thresholds.slang; encode_test.cpp checks each against the binary64 encode.
constexpr std::array<uint32_t, 255> kSrgbThreshold = {
    0x391f22b4u, 0x39eeb40eu, 0x3a46eb61u, 0x3a8b3e5eu, 0x3ab3070bu, 0x3adacfb8u, 0x3b014c33u, 0x3b153089u,
    0x3b2914dfu, 0x3b3cf936u, 0x3b50f2d1u, 0x3b65fb9bu, 0x3b7c3403u, 0x3b89d060u, 0x3b962333u, 0x3ba314bdu,
    0x3bb0a731u, 0x3bbedcb7u, 0x3bcdb76du, 0x3bdd3967u, 0x3bed64afu, 0x3bfe3b46u, 0x3c07df91u, 0x3c10f91bu,
    0x3c1a6b32u, 0x3c2436c8u, 0x3c2e5cc7u, 0x3c38de1au, 0x3c43bba4u, 0x3c4ef648u, 0x3c5a8ee4u, 0x3c668654u,
    0x3c72dd71u, 0x3c7f950fu, 0x3c865702u, 0x3c8d148fu, 0x3c940396u, 0x3c9b247cu, 0x3ca277a6u, 0x3ca9fd78u,
    0x3cb1b653u, 0x3cb9a298u, 0x3cc1c2a9u, 0x3cca16e3u, 0x3cd29fa4u, 0x3cdb5d4bu, 0x3ce45032u, 0x3ced78b5u,
    0x3cf6d72eu, 0x3d0035fcu, 0x3d051bb4u, 0x3d0a1cecu, 0x3d0f39d0u, 0x3d14728au, 0x3d19c745u, 0x3d1f382cu,
    0x3d24c567u, 0x3d2a6f22u, 0x3d303584u, 0x3d3618b7u, 0x3d3c18e4u, 0x3d423632u, 0x3d4870cau, 0x3d4ec8d2u,
    0x3d553e73u, 0x3d5bd1d3u, 0x3d628318u, 0x3d69526au, 0x3d703feeu, 0x3d774bcau, 0x3d7e7624u, 0x3d82df90u,
    0x3d869372u, 0x3d8a56cbu, 0x3d8e29abu, 0x3d920c27u, 0x3d95fe4fu, 0x3d9a0035u, 0x3d9e11ecu, 0x3da23384u,
    0x3da66510u, 0x3daaa6a0u, 0x3daef847u, 0x3db35a15u, 0x3db7cc1bu, 0x3dbc4e6bu, 0x3dc0e114u, 0x3dc58429u,
    0x3dca37b9u, 0x3dcefbd6u, 0x3dd3d08fu, 0x3dd8b5f5u, 0x3dddac19u, 0x3de2b30au, 0x3de7cad9u, 0x3decf395u,
    0x3df22d50u, 0x3df77817u, 0x3dfcd3fcu, 0x3e012087u, 0x3e03dfaeu, 0x3e06a77bu, 0x3e0977f6u, 0x3e0c5126u,
    0x3e0f3314u, 0x3e121dc5u, 0x3e151143u, 0x3e180d95u, 0x3e1b12c2u, 0x3e1e20d1u, 0x3e2137cbu, 0x3e2457b6u,
    0x3e278099u, 0x3e2ab27du, 0x3e2ded68u, 0x3e313161u, 0x3e347e70u, 0x3e37d49cu, 0x3e3b33ecu, 0x3e3e9c67u,
    0x3e420e15u, 0x3e4588fbu, 0x3e490d22u, 0x3e4c9a90u, 0x3e50314cu, 0x3e53d15du, 0x3e577acau, 0x3e5b2d9au,
    0x3e5ee9d4u, 0x3e62af7eu, 0x3e667e9fu, 0x3e6a573eu, 0x3e6e3962u, 0x3e722511u, 0x3e761a52u, 0x3e7a192cu,
    0x3e7e21a5u, 0x3e8119e2u, 0x3e8327c7u, 0x3e853a86u, 0x3e875222u, 0x3e896e9du, 0x3e8b8ffcu, 0x3e8db641u,
    0x3e8fe170u, 0x3e92118bu, 0x3e944696u, 0x3e968095u, 0x3e98bf89u, 0x3e9b0377u, 0x3e9d4c62u, 0x3e9f9a4cu,
    0x3ea1ed38u, 0x3ea4452bu, 0x3ea6a226u, 0x3ea9042eu, 0x3eab6b44u, 0x3eadd76du, 0x3eb048aau, 0x3eb2bf00u,
    0x3eb53a71u, 0x3eb7bb00u, 0x3eba40b1u, 0x3ebccb85u, 0x3ebf5b81u, 0x3ec1f0a7u, 0x3ec48af9u, 0x3ec72a7cu,
    0x3ec9cf32u, 0x3ecc791eu, 0x3ecf2842u, 0x3ed1dca2u, 0x3ed49641u, 0x3ed75521u, 0x3eda1946u, 0x3edce2b2u,
    0x3edfb168u, 0x3ee2856au, 0x3ee55ebdu, 0x3ee83d63u, 0x3eeb215du, 0x3eee0ab1u, 0x3ef0f95fu, 0x3ef3ed6bu,
    0x3ef6e6d8u, 0x3ef9e5a8u, 0x3efce9deu, 0x3efff37eu, 0x3f018145u, 0x3f030b82u, 0x3f049877u, 0x3f062827u,
    0x3f07ba92u, 0x3f094fb9u, 0x3f0ae79fu, 0x3f0c8244u, 0x3f0e1faau, 0x3f0fbfd2u, 0x3f1162beu, 0x3f13086eu,
    0x3f14b0e4u, 0x3f165c22u, 0x3f180a29u, 0x3f19bafau, 0x3f1b6e96u, 0x3f1d24ffu, 0x3f1ede36u, 0x3f209a3cu,
    0x3f225913u, 0x3f241abcu, 0x3f25df38u, 0x3f27a689u, 0x3f2970afu, 0x3f2b3dadu, 0x3f2d0d83u, 0x3f2ee032u,
    0x3f30b5bdu, 0x3f328e24u, 0x3f346968u, 0x3f36478bu, 0x3f38288fu, 0x3f3a0c73u, 0x3f3bf33au, 0x3f3ddce5u,
    0x3f3fc975u, 0x3f41b8ebu, 0x3f43ab48u, 0x3f45a08fu, 0x3f4798bfu, 0x3f4993dbu, 0x3f4b91e3u, 0x3f4d92d8u,
    0x3f4f96bdu, 0x3f519d92u, 0x3f53a758u, 0x3f55b411u, 0x3f57c3beu, 0x3f59d65fu, 0x3f5bebf7u, 0x3f5e0486u,
    0x3f60200eu, 0x3f623e90u, 0x3f64600cu, 0x3f668485u, 0x3f68abfbu, 0x3f6ad670u, 0x3f6d03e5u, 0x3f6f345au,
    0x3f7167d2u, 0x3f739e4du, 0x3f75d7ccu, 0x3f781451u, 0x3f7a53ddu, 0x3f7c9671u, 0x3f7edc0eu,
};

// BT.709-6 item 3.2 (Kr, Kb) with item 4.6's limited range: 219 luma codes from 16, 224 chroma codes about 128. Each
// coefficient is evaluated in binary64 in this order, then rounded to binary32.
constexpr double kKr = 0.2126, kKb = 0.0722, kKg = 1.0 - kKr - kKb;
constexpr double kCbDiv = 2 * (1 - kKb), kCrDiv = 2 * (1 - kKr);
struct Row {
  float r, g, b, offset;
};
constexpr Row kY = {float(kKr * 219.0), float(kKg * 219.0), float(kKb * 219.0), 16.0f};
constexpr Row kCb = {float(-kKr / kCbDiv * 224.0), float(-kKg / kCbDiv * 224.0), 112.0f, 128.0f};
constexpr Row kCr = {112.0f, float(-kKg / kCrDiv * 224.0), float(-kKb / kCrDiv * 224.0), 128.0f};

struct Rgb {
  float r, g, b;
};
Rgb operator+(Rgb a, Rgb b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }

uint8_t code_of(const Row& m, Rgb c) {
  const float v = ((c.r * m.r + c.g * m.g) + c.b * m.b) + m.offset;
  return uint8_t(std::clamp(std::floor(v + 0.5f), 0.0f, 255.0f));
}

void check(const Picture& p) {
  if (p.pixels.size() != size_t(p.width) * p.height)
    throw std::invalid_argument("coverage2d encode: a picture needs width * height pixels");
}

// The picture's R'G'B', padded to the even extent.
struct Encoded {
  uint32_t width, height;
  std::vector<Rgb> texels;

  explicit Encoded(const Picture& p) : width(p.width + (p.width & 1)), height(p.height + (p.height & 1)) {
    check(p);
    texels.reserve(size_t(width) * height);
    for (uint32_t y = 0; y < height; ++y)
      for (uint32_t x = 0; x < width; ++x) {
        const auto& c = p.pixels[size_t(std::min(y, p.height - 1)) * p.width + std::min(x, p.width - 1)];
        texels.push_back({float(srgb_code(c[0])) / 255.0f, float(srgb_code(c[1])) / 255.0f,
                          float(srgb_code(c[2])) / 255.0f});
      }
  }
  Rgb at(uint32_t x, uint32_t y) const { return texels[size_t(y) * width + x]; }
};

void append_luma(const Encoded& e, std::vector<uint8_t>& out) {
  for (const Rgb& c : e.texels) out.push_back(code_of(kY, c));
}

// The CbCr rows. `sum` adds a block's texels (a0, a1, b0, b1) in the destination's order.
template <class Sum>
void append_chroma(const Encoded& e, Sum sum, std::vector<uint8_t>& out) {
  for (uint32_t y = 0; y < e.height; y += 2)
    for (uint32_t x = 0; x < e.width; x += 2) {
      const Rgb s = sum(e.at(x, y), e.at(x + 1, y), e.at(x, y + 1), e.at(x + 1, y + 1));
      const Rgb mean = {s.r * 0.25f, s.g * 0.25f, s.b * 0.25f};
      out.push_back(code_of(kCb, mean));
      out.push_back(code_of(kCr, mean));
    }
}

}  // namespace

uint8_t srgb_code(float linear) {
  // The number of thresholds at or below the value: none for a NaN, which every comparison rejects.
  const auto end = std::partition_point(kSrgbThreshold.begin(), kSrgbThreshold.end(),
                                        [&](uint32_t bits) { return linear >= std::bit_cast<float>(bits); });
  return uint8_t(end - kSrgbThreshold.begin());
}

std::vector<uint8_t> encode_rgba8(const Picture& p) {
  check(p);
  std::vector<uint8_t> out;
  out.reserve(p.pixels.size() * 4);
  for (const auto& c : p.pixels) {
    for (size_t i = 0; i < 3; ++i) out.push_back(srgb_code(c[i]));
    out.push_back(255);
  }
  return out;
}

std::vector<uint8_t> encode_nv12_packed(const Picture& p) {
  const Encoded e(p);
  const size_t bytes = (e.texels.size() * 3 / 2 + 3) / 4 * 4;
  std::vector<uint8_t> out;
  out.reserve(bytes);
  append_luma(e, out);
  append_chroma(e, [](Rgb a0, Rgb a1, Rgb b0, Rgb b1) { return (a0 + b0) + (a1 + b1); }, out);
  out.resize(bytes, 0);
  return out;
}

Nv12Planes encode_nv12_planes(const Picture& p) {
  const Encoded e(p);
  Nv12Planes out{.width = e.width, .height = e.height, .luma = {}, .chroma = {}};
  out.luma.reserve(e.texels.size());
  out.chroma.reserve(e.texels.size() / 2);
  append_luma(e, out.luma);
  append_chroma(e, [](Rgb a0, Rgb a1, Rgb b0, Rgb b1) { return ((a0 + a1) + b0) + b1; }, out.chroma);
  return out;
}

}  // namespace palladion::render::coverage2d
