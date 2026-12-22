#include "output_reference.h"

#include <algorithm>
#include <cmath>

namespace palladion::render::loop::reference {
namespace {

// BT.709-6 (item 3.2) and its limited-range quantization (item 4.6).
constexpr double kKr = 0.2126, kKb = 0.0722, kKg = 1.0 - kKr - kKb;
constexpr double kLumaScale = 219.0, kLumaOffset = 16.0, kChromaScale = 224.0, kChromaOffset = 128.0;

struct Row {
  float r, g, b, offset;
};
// Each coefficient in binary64, rounded to binary32.
Row luma_row() { return {float(kKr * kLumaScale), float(kKg * kLumaScale), float(kKb * kLumaScale), float(kLumaOffset)}; }
Row cb_row() {
  const double d = 2 * (1 - kKb);  // Cb = (B' - Y') / d
  return {float(-kKr / d * kChromaScale), float(-kKg / d * kChromaScale), float(0.5 * kChromaScale), float(kChromaOffset)};
}
Row cr_row() {
  const double d = 2 * (1 - kKr);  // Cr = (R' - Y') / d
  return {float(0.5 * kChromaScale), float(-kKg / d * kChromaScale), float(-kKb / d * kChromaScale), float(kChromaOffset)};
}

// In binary32, in the pinned order; floor(v + 0.5) clamped.
std::uint8_t code_of(const Row& m, float r, float g, float b) {
  const float v = ((r * m.r + g * m.g) + b * m.b) + m.offset;
  return std::uint8_t(std::clamp(std::floor(v + 0.5f), 0.0f, 255.0f));
}

struct Rgb {
  float r, g, b;
};
// R'G'B' of the even extent's texel (x, y): the edge repeated past an odd width or height, each channel's code / 255.
Rgb value(const Picture& p, std::uint32_t x, std::uint32_t y) {
  const float* c = p.at(std::min(x, p.width - 1), std::min(y, p.height - 1));
  return {float(srgb_code(c[0])) / 255.0f, float(srgb_code(c[1])) / 255.0f, float(srgb_code(c[2])) / 255.0f};
}

Rgb add(Rgb a, Rgb b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }

// The CbCr pair of the block whose top-left sample is (x, y).
std::pair<std::uint8_t, std::uint8_t> chroma(const Picture& p, std::uint32_t x, std::uint32_t y, SumOrder order) {
  const Rgb a0 = value(p, x, y), a1 = value(p, x + 1, y), b0 = value(p, x, y + 1), b1 = value(p, x + 1, y + 1);
  const Rgb s = order == SumOrder::Columns ? add(add(a0, b0), add(a1, b1)) : add(add(add(a0, a1), b0), b1);
  const Rgb m{s.r * 0.25f, s.g * 0.25f, s.b * 0.25f};
  return {code_of(cb_row(), m.r, m.g, m.b), code_of(cr_row(), m.r, m.g, m.b)};
}

std::uint8_t luma(const Picture& p, std::uint32_t x, std::uint32_t y) {
  const Rgb v = value(p, x, y);
  return code_of(luma_row(), v.r, v.g, v.b);
}

}  // namespace

std::uint8_t srgb_code(float linear) {
  if (std::isnan(linear)) return 0;
  const double x = std::clamp(double(linear), 0.0, 1.0);
  const double e = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
  return std::uint8_t(std::clamp(std::floor(e * 255.0 + 0.5), 0.0, 255.0));
}

std::vector<std::uint8_t> rgba8(const Picture& p) {
  std::vector<std::uint8_t> out(std::size_t(p.width) * p.height * 4);
  for (std::uint32_t y = 0; y < p.height; ++y)
    for (std::uint32_t x = 0; x < p.width; ++x) {
      const float* c = p.at(x, y);
      std::uint8_t* o = &out[(std::size_t(y) * p.width + x) * 4];
      o[0] = srgb_code(c[0]);
      o[1] = srgb_code(c[1]);
      o[2] = srgb_code(c[2]);
      o[3] = 255;
    }
  return out;
}

std::vector<std::uint8_t> nv12(const Picture& p) {
  const std::uint32_t w = p.width + (p.width & 1), h = p.height + (p.height & 1);
  const std::size_t plane = std::size_t(w) * h;
  std::vector<std::uint8_t> out((plane * 3 / 2 + 3) / 4 * 4, 0);
  for (std::uint32_t y = 0; y < h; ++y)
    for (std::uint32_t x = 0; x < w; ++x) out[std::size_t(y) * w + x] = luma(p, x, y);
  for (std::uint32_t y = 0; y < h; y += 2)
    for (std::uint32_t x = 0; x < w; x += 2) {
      const auto [cb, cr] = chroma(p, x, y, SumOrder::Columns);
      out[plane + std::size_t(y / 2) * w + x] = cb;
      out[plane + std::size_t(y / 2) * w + x + 1] = cr;
    }
  return out;
}

Planes planes(const Picture& p) {
  Planes out;
  out.width = p.width + (p.width & 1);
  out.height = p.height + (p.height & 1);
  out.luma.resize(std::size_t(out.width) * out.height);
  out.chroma.resize(std::size_t(out.width / 2) * (out.height / 2) * 2);
  for (std::uint32_t y = 0; y < out.height; ++y)
    for (std::uint32_t x = 0; x < out.width; ++x) out.luma[std::size_t(y) * out.width + x] = luma(p, x, y);
  for (std::uint32_t y = 0; y < out.height; y += 2)
    for (std::uint32_t x = 0; x < out.width; x += 2) {
      const auto [cb, cr] = chroma(p, x, y, SumOrder::Rows);
      const std::size_t i = (std::size_t(y / 2) * (out.width / 2) + x / 2) * 2;
      out.chroma[i] = cb;
      out.chroma[i + 1] = cr;
    }
  return out;
}

}  // namespace palladion::render::loop::reference
