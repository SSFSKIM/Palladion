#include "output_reference.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace palladion::render::loop::reference {
namespace {

// BT.709-6 (item 3.2) and its limited-range quantization (item 4.6).
struct Weights {
  double kr = 0.2126, kb = 0.0722;
  double kg() const { return 1.0 - kr - kb; }
};
constexpr Weights kBt2020{0.2627, 0.0593};  // BT.2020-2, table 4
constexpr double kLumaScale = 219.0, kLumaOffset = 16.0, kChromaScale = 224.0, kChromaOffset = 128.0;

struct Row {
  float r, g, b, offset;
};
// Each coefficient in binary64, rounded to binary32.
Row luma_row(Weights w = {}) { return {float(w.kr * kLumaScale), float(w.kg() * kLumaScale), float(w.kb * kLumaScale), float(kLumaOffset)}; }
Row cb_row(Weights w = {}) {
  const double d = 2 * (1 - w.kb);  // Cb = (B' - Y') / d
  return {float(-w.kr / d * kChromaScale), float(-w.kg() / d * kChromaScale), float(0.5 * kChromaScale), float(kChromaOffset)};
}
Row cr_row(Weights w = {}) {
  const double d = 2 * (1 - w.kr);  // Cr = (R' - Y') / d
  return {float(0.5 * kChromaScale), float(-w.kg() / d * kChromaScale), float(-w.kb / d * kChromaScale), float(kChromaOffset)};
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

// ---- The outputs beside sRGB

using ir::OutputTransform;
using Vec = std::array<double, 3>;

// a's solution of a x = b, by elimination.
Vec solve(std::array<Vec, 3> a, Vec b) {
  for (int k = 0; k < 3; ++k) {
    int most = k;
    for (int i = k + 1; i < 3; ++i)
      if (std::abs(a[i][k]) > std::abs(a[most][k])) most = i;
    std::swap(a[k], a[most]);
    std::swap(b[k], b[most]);
    for (int i = 0; i < 3; ++i) {
      if (i == k) continue;
      const double much = a[i][k] / a[k][k];
      for (int j = 0; j < 3; ++j) a[i][j] -= much * a[k][j];
      b[i] -= much * b[k];
    }
  }
  return {b[0] / a[0][0], b[1] / a[1][1], b[2] / a[2][2]};
}

// The XYZ of each primary at full drive, by row X, Y, Z: of chromaticities r, g, b with D65 as their sum.
std::array<Vec, 3> lights(const std::array<std::array<double, 2>, 3>& xy) {
  const auto z = [](std::array<double, 2> c) { return 1 - c[0] - c[1]; };
  std::array<Vec, 3> m{Vec{xy[0][0], xy[1][0], xy[2][0]}, Vec{xy[0][1], xy[1][1], xy[2][1]}, Vec{z(xy[0]), z(xy[1]), z(xy[2])}};
  const Vec much = solve(m, {0.3127 / 0.3290, 1.0, (1 - 0.3127 - 0.3290) / 0.3290});
  for (Vec& row : m)
    for (int j = 0; j < 3; ++j) row[j] *= much[j];
  return m;
}

struct Definition {
  std::array<std::array<double, 2>, 3> primaries;
  double (*encode)(double);
  double most;
  int first;
};
const Definition& definition(OutputTransform t) {
  static const Definition rec709{{{{.64, .33}, {.30, .60}, {.15, .06}}}, [](double x) { return std::pow(x, 1 / 2.4); }, 1, -35};
  static const Definition p3{{{{.68, .32}, {.265, .69}, {.15, .06}}}, encoded, 1, -9};
  static const Definition pq{{{{.708, .292}, {.17, .797}, {.131, .046}}}, [](double x) {
    constexpr double m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
    const double y = std::pow(x * 203 / 10000, m1);
    return std::pow((c1 + c2 * y) / (1 + c3 * y), m2);
  }, 1000.0 / 203, -30};
  return t == OutputTransform::Pq ? pq : t == OutputTransform::DisplayP3 ? p3 : rec709;
}

struct Wide {
  float matrix[3][3];
  std::array<Vec, 3> exact;
  std::vector<Chord> chords;
};
const Wide& wide(OutputTransform t) {
  static const auto make = [](OutputTransform t) {
    const Definition& d = definition(t);
    Wide w;
    const auto from = lights(definition(OutputTransform::Rec709).primaries), to = lights(d.primaries);
    for (int j = 0; j < 3; ++j) {
      const Vec column = solve(to, {from[0][j], from[1][j], from[2][j]});
      for (int i = 0; i < 3; ++i) {
        // A primary the two share is itself alone.
        const double v = std::abs(column[i]) < 1e-12 ? 0 : std::abs(column[i] - 1) < 1e-12 ? 1 : column[i];
        w.exact[i][j] = v, w.matrix[i][j] = float(v);
      }
    }
    for (int i = 0;; ++i) {
      const double octave = std::ldexp(1.0, i / kChords + d.first);
      const double a = octave * (1.0 + double(i % kChords) / kChords), b = octave * (1.0 + double(i % kChords + 1) / kChords);
      if (a >= d.most) break;
      const double slope = (d.encode(b) - d.encode(a)) / (b - a);
      w.chords.push_back({float(slope), d.encode == encoded && b <= 0.0031308 ? 0.0f : float(d.encode(a) - slope * a)});
    }
    return w;
  };
  static const Wide rec709 = make(OutputTransform::Rec709), p3 = make(OutputTransform::DisplayP3), pq = make(OutputTransform::Pq);
  return t == OutputTransform::Pq ? pq : t == OutputTransform::DisplayP3 ? p3 : rec709;
}

float limited(float x) { return std::isnan(x) ? 0.0f : std::clamp(x, -65504.0f, 65504.0f); }

Rgb value10(const Picture& p, std::uint32_t x, std::uint32_t y, OutputTransform t = OutputTransform::Srgb) {
  const float* c = p.at(std::min(x, p.width - 1), std::min(y, p.height - 1));
  if (t == OutputTransform::Srgb) return {srgb_value(c[0]), srgb_value(c[1]), srgb_value(c[2])};
  const auto v = output_value(t, c);
  return {v[0], v[1], v[2]};
}

// The sum, over 4, about the top left sample of the block at (x, y).
Rgb sited(const Picture& p, std::uint32_t x, std::uint32_t y, OutputTransform t) {
  const auto twice = [](Rgb a) { return Rgb{2 * a.r, 2 * a.g, 2 * a.b}; };
  const auto row = [&](std::uint32_t at) {
    return add(add(value10(p, x ? x - 1 : 0, at, t), value10(p, x + 1, at, t)), twice(value10(p, x, at, t)));
  };
  const Rgb s = add(add(row(y ? y - 1 : 0), row(y + 1)), twice(row(y)));
  return {s.r * 0.25f, s.g * 0.25f, s.b * 0.25f};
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

double curve(OutputTransform t, double light) { return definition(t).encode(std::clamp(light, 0.0, definition(t).most)); }

std::array<float, 3> output_value(OutputTransform t, const float* linear) {
  const Wide& w = wide(t);
  const float r = limited(linear[0]), g = limited(linear[1]), b = limited(linear[2]);
  std::array<float, 3> out{};
  for (int i = 0; i < 3; ++i) {
    const float light = (r * w.matrix[i][0] + g * w.matrix[i][1]) + b * w.matrix[i][2];
    const float x = light > 0.0f ? std::min(light, float(definition(t).most)) : 0.0f;
    int exponent = 0;
    const double mantissa = 2.0 * std::frexp(double(x), &exponent);
    const int at = x > 0.0f ? (exponent - 1 - definition(t).first) * kChords + int((mantissa - 1.0) * kChords) : 0;
    const Chord& c = w.chords[std::size_t(std::clamp(at, 0, int(w.chords.size()) - 1))];
    out[std::size_t(i)] = x * c.slope + c.at0;
  }
  return out;
}

std::array<double, 3> exact_output_value(OutputTransform t, const float* linear) {
  std::array<double, 3> out{};
  for (int i = 0; i < 3; ++i) {
    double light = 0;
    for (int j = 0; j < 3; ++j) light += double(limited(linear[j])) * wide(t).exact[i][j];
    out[std::size_t(i)] = curve(t, light);
  }
  return out;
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

std::vector<std::uint16_t> p010(const Picture& p, OutputTransform output) {
  const bool top_left = output == OutputTransform::Pq;
  const Weights by = top_left ? kBt2020 : Weights{};
  const std::uint32_t w = p.width + (p.width & 1), h = p.height + (p.height & 1);
  std::vector<std::uint16_t> out(std::size_t(w) * h * 3 / 2);
  for (std::uint32_t y = 0; y < h; ++y)
    for (std::uint32_t x = 0; x < w; ++x) {
      const Rgb v = value10(p, x, y, output);
      out[std::size_t(y) * w + x] = sample_of(luma_row(by), v.r, v.g, v.b);
    }
  // Cb, then Cr.
  Row rows[2]{cb_row(by), cr_row(by)};
  for (Row& r : rows)
    for (float* v : {&r.r, &r.g, &r.b, &r.offset}) *v *= 4.0f;
  const int across = int(w / 2), down = int(h / 2);
  const auto at = [&](int bx, int by_, std::uint32_t i, std::uint32_t j) { return value10(p, 2 * std::uint32_t(bx) + i, 2 * std::uint32_t(by_) + j, output); };
  for (int c = 0; c < 2; ++c) {
    const Row& r = rows[c];
    std::vector<float> plain(std::size_t(across) * std::size_t(down));
    const auto block = [&](int bx, int by_) -> float& { return plain[std::size_t(by_) * std::size_t(across) + std::size_t(bx)]; };
    const auto coded = [&](Rgb s, float by) { return ((s.r * by * r.r + s.g * by * r.g) + s.b * by * r.b) + r.offset; };
    const auto column = [&](int x, int y, std::uint32_t i) { return coded(add(at(x, y, i, 0), at(x, y, i, 1)), 0.5f); };
    const auto lesser = [](float u, float v) { return u > 0 ? std::max(std::min(u, v), 0.0f) : std::min(std::max(u, v), 0.0f); };
    for (int y = 0; y < down; ++y)
      for (int x = 0; x < across; ++x) {
        if (top_left) {
          block(x, y) = coded(sited(p, 2 * std::uint32_t(x), 2 * std::uint32_t(y), output), 0.25f);
          continue;
        }
        const float left = column(x, y, 0), right = column(x, y, 1);
        const float before = x % 8 ? column(x - 1, y, 1) : left - (x + 1 < across ? lesser(right - left, column(x + 1, y, 0) - right) : 0.0f);
        block(x, y) = ((before + right) + 2.0f * left) * 0.25f;
      }
    // How much more the two neighbours along an axis have than block (x, y) has together.
    const auto neighbours = [&](int x, int y, bool level) {
      const float own = block(x, y);
      const int n = level ? x : y, most = level ? across : down;
      const auto change = [&](int to) { return (level ? block(to, y) : block(x, to)) - own; };
      const bool low = n > 0, high = n + 1 < most, first = n % 8 == 0, last = n % 8 == 7;
      float before = low && !first ? change(n - 1) : 0.0f, after = high && !last ? change(n + 1) : 0.0f;
      const Rgb a = at(x, y, 0, 0), b = at(x, y, level ? 0 : 1, level ? 1 : 0), e = at(x, y, level ? 1 : 0, level ? 0 : 1), f = at(x, y, 1, 1);
      const Rgb far = add(e, f), near = add(a, b);
      const float rise = ((far.r - near.r) * r.r + (far.g - near.g) * r.g) + (far.b - near.b) * r.b;
      if (low && first) before = lesser(-rise, -after);
      if (high && last) after = lesser(rise, -before);
      return before + after;
    };
    for (int y = 0; y < down; ++y)
      for (int x = 0; x < across; ++x) {
        const float code = block(x, y) - (neighbours(x, y, true) + neighbours(x, y, false)) * 0.125f;
        out[std::size_t(h + std::uint32_t(y)) * w + 2 * std::size_t(x) + std::size_t(c)] =
            std::uint16_t(std::uint16_t(std::clamp(std::floor(code + 0.5f), 0.0f, 1023.0f)) << 6);
      }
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
