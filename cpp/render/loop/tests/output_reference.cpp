#include "output_reference.h"

#include <algorithm>
#include <array>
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
float rounded(const Row& m, float r, float g, float b) { return std::floor((((r * m.r + g * m.g) + b * m.b) + m.offset) + 0.5f); }
std::uint8_t code_of(const Row& m, float r, float g, float b) {
  return std::uint8_t(std::clamp(rounded(m, r, g, b), 0.0f, 255.0f));
}
// The 10-bit code, in the high bits. Its rows are the 8-bit ones' times 4, which is exact.
std::uint16_t sample_of(Row m, float r, float g, float b) {
  for (float* v : {&m.r, &m.g, &m.b, &m.offset}) *v *= 4.0f;
  return std::uint16_t(std::uint16_t(std::clamp(rounded(m, r, g, b), 0.0f, 1023.0f)) << 6);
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

double encoded(double x) { return x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055; }

struct Chord {
  float slope, at0;
};
constexpr int kOctaves = 9, kChords = 32;  // from 2^-9 to 1, and in each octave
std::array<Chord, kOctaves * kChords> make_chords() {
  std::array<Chord, kOctaves * kChords> out{};
  for (int i = 0; i < kOctaves * kChords; ++i) {
    const double octave = std::ldexp(1.0, i / kChords - kOctaves);
    const double a = octave * (1.0 + double(i % kChords) / kChords), b = octave * (1.0 + double(i % kChords + 1) / kChords);
    const double slope = (encoded(b) - encoded(a)) / (b - a);
    out[std::size_t(i)] = {float(slope), b <= 0.0031308 ? 0.0f : float(encoded(a) - slope * a)};
  }
  return out;
}

Rgb value10(const Picture& p, std::uint32_t x, std::uint32_t y) {
  const float* c = p.at(std::min(x, p.width - 1), std::min(y, p.height - 1));
  return {srgb_value(c[0]), srgb_value(c[1]), srgb_value(c[2])};
}

}  // namespace

double extended_srgb(double x) { return x < 0 ? -encoded(-x) : encoded(x); }
double extended_linear(double e) {
  const double a = std::abs(e), d = a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4);
  return e < 0 ? -d : d;
}

Picture mix(const Picture* first, const Picture* second, std::uint32_t width, std::uint32_t height, const float colour[3],
            std::uint32_t weight, std::uint32_t of) {
  Picture out{width, height, std::vector<float>(std::size_t(width) * height * 4, 1.0f)};
  const double w = double(weight) / of;
  for (std::uint32_t y = 0; y < height; ++y)
    for (std::uint32_t x = 0; x < width; ++x)
      for (int c = 0; c < 3; ++c) {
        const auto value = [&](const Picture* p) { return p ? extended_srgb(p->at(x, y)[c]) : double(colour[c]); };
        const double a = value(first), b = value(second);
        out.rgba[(std::size_t(y) * width + x) * 4 + std::size_t(c)] = float(extended_linear(a + (b - a) * w));
      }
  return out;
}

float srgb_value(float linear) {
  static const auto chords = make_chords();
  const float x = linear > 0.0f ? std::min(linear, 1.0f) : 0.0f;
  int exponent = 0;
  const double mantissa = 2.0 * std::frexp(double(x), &exponent);  // x = mantissa * 2^(exponent - 1), in [1, 2)
  const int i = x > 0.0f ? (exponent - 1 + kOctaves) * kChords + int((mantissa - 1.0) * kChords) : 0;
  const Chord& c = chords[std::size_t(std::clamp(i, 0, kOctaves * kChords - 1))];
  return x * c.slope + c.at0;
}

std::uint8_t srgb_code(float linear) {
  if (std::isnan(linear)) return 0;
  const double e = encoded(std::clamp(double(linear), 0.0, 1.0));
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

std::vector<std::uint16_t> p010(const Picture& p, SumOrder order) {
  const std::uint32_t w = p.width + (p.width & 1), h = p.height + (p.height & 1);
  std::vector<std::uint16_t> out(std::size_t(w) * h * 3 / 2);
  for (std::uint32_t y = 0; y < h; ++y)
    for (std::uint32_t x = 0; x < w; ++x) {
      const Rgb v = value10(p, x, y);
      out[std::size_t(y) * w + x] = sample_of(luma_row(), v.r, v.g, v.b);
    }
  for (std::uint32_t y = 0; y < h; y += 2)
    for (std::uint32_t x = 0; x < w; x += 2) {
      const Rgb a0 = value10(p, x, y), a1 = value10(p, x + 1, y), b0 = value10(p, x, y + 1), b1 = value10(p, x + 1, y + 1);
      const Rgb s = order == SumOrder::Columns ? add(add(a0, b0), add(a1, b1)) : add(add(add(a0, a1), b0), b1);
      const std::size_t at = std::size_t(h + y / 2) * w + x;
      out[at] = sample_of(cb_row(), s.r * 0.25f, s.g * 0.25f, s.b * 0.25f);
      out[at + 1] = sample_of(cr_row(), s.r * 0.25f, s.g * 0.25f, s.b * 0.25f);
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
