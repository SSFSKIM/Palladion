#include "output_reference.h"

#include <algorithm>
#include <array>
#include <bit>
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
// Light above white on a screen whose brightest is `peak` (the header's "Light above white"), in binary32 as written.
float past_white(float x) { return x > 1.0f ? std::min(x, 65504.0f) - 1.0f : 0.0f; }
Rgb shown(Rgb v, float peak) {
  const float over = std::max({past_white(v.r), past_white(v.g), past_white(v.b)});
  if (over == 0.0f) return v;
  float fade = std::max(1.0f - over * (1.0f / 10240.0f), 0.0f);
  for (int i = 0; i < 8; ++i) fade *= fade;
  const float more = (0.035f * over) * fade, room = peak - 1.0f;
  for (float* x : {&v.r, &v.g, &v.b}) {
    *x = *x > 0.0f ? *x + more : more;
    const float d = past_white(*x);
    if (!(room > 0.0f) || !(d > 0.0f)) continue;
    const float b = room + d;
    float inverse = std::bit_cast<float>(0x7EF311C3u - std::bit_cast<std::uint32_t>(b));
    for (int i = 0; i < 3; ++i) inverse = inverse * (2.0f - b * inverse);
    *x = 1.0f + (room * d) * inverse;
  }
  return v;
}
// R'G'B' of the even extent's texel (x, y): the edge repeated past an odd width or height, each channel's code / 255.
Rgb value(const Picture& p, std::uint32_t x, std::uint32_t y) {
  const float* c = p.at(std::min(x, p.width - 1), std::min(y, p.height - 1));
  const Rgb v = shown({c[0], c[1], c[2]}, 1.0f);
  return {float(srgb_code(v.r)) / 255.0f, float(srgb_code(v.g)) / 255.0f, float(srgb_code(v.b)) / 255.0f};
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

float curve_value(OutputTransform t, float light) {
  const Wide& w = wide(t);
  const float x = light > 0.0f ? std::min(light, float(definition(t).most)) : 0.0f;
  int exponent = 0;
  const double mantissa = 2.0 * std::frexp(double(x), &exponent);
  const int at = x > 0.0f ? (exponent - 1 - definition(t).first) * kChords + int((mantissa - 1.0) * kChords) : 0;
  const Chord& c = w.chords[std::size_t(std::clamp(at, 0, int(w.chords.size()) - 1))];
  return x * c.slope + c.at0;
}

// The light of an encoded value in [0, 1], past the largest value an output takes too.
double light_of(OutputTransform t, double v) {
  if (t == OutputTransform::Rec709) return std::pow(v, 2.4);
  if (t == OutputTransform::Pq) {
    constexpr double m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
    const double y = std::pow(v, 1 / m2);
    return std::pow(std::max(y - c1, 0.0) / (c2 - c3 * y), 1 / m1) * 10000 / 203;
  }
  return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

float limited(float x) { return std::isnan(x) ? 0.0f : std::clamp(x, -65504.0f, 65504.0f); }

Rgb value10(const Picture& p, std::uint32_t x, std::uint32_t y, OutputTransform t = OutputTransform::Srgb) {
  const float* c = p.at(std::min(x, p.width - 1), std::min(y, p.height - 1));
  if (t == OutputTransform::Srgb) {
    const Rgb v = shown({c[0], c[1], c[2]}, 1.0f);
    return {srgb_value(v.r), srgb_value(v.g), srgb_value(v.b)};
  }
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

std::array<float, 3> output_light(OutputTransform t, const float* linear) {
  const Wide& w = wide(t);
  const float r = limited(linear[0]), g = limited(linear[1]), b = limited(linear[2]);
  const auto in = [&](int i) { return (r * w.matrix[i][0] + g * w.matrix[i][1]) + b * w.matrix[i][2]; };
  const Rgb v = shown({in(0), in(1), in(2)}, float(definition(t).most));
  return {v.r, v.g, v.b};
}
std::array<float, 3> output_value(OutputTransform t, const float* linear) {
  const auto v = output_light(t, linear);
  return {curve_value(t, v[0]), curve_value(t, v[1]), curve_value(t, v[2])};
}

std::array<double, 3> exact_shown(std::array<double, 3> light, double peak) {
  double over = 0;
  for (double x : light) over = std::max(over, x - 1);
  if (over <= 0) return light;
  const double room = peak - 1;
  for (double& x : light) {
    x = std::max(x, 0.0) + 0.035 * over * std::exp(-over / 40);
    if (x > 1) x = room > 0 ? 1 + room * (x - 1) / (room + x - 1) : 1;
  }
  return light;
}

std::array<double, 3> exact_output_value(OutputTransform t, const float* linear) {
  std::array<double, 3> out{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) out[std::size_t(i)] += double(limited(linear[j])) * wide(t).exact[i][j];
  out = exact_shown(out, definition(t).most);
  for (double& x : out) x = curve(t, x);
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
      const Rgb v = shown({c[0], c[1], c[2]}, 1.0f);
      o[0] = srgb_code(v.r);
      o[1] = srgb_code(v.g);
      o[2] = srgb_code(v.b);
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

float brightness(OutputTransform t, const std::array<float, 3>& rgb) {
  constexpr int kSteps = 256;
  using Lights = std::array<float, kSteps + 1>;
  static const auto make = [](OutputTransform t) {
    Lights out{};
    for (int i = 0; i <= kSteps; ++i) out[std::size_t(i)] = float(light_of(t, double(i) / kSteps));
    return out;
  };
  static const std::array<Lights, 4> all{make(OutputTransform::Srgb), make(OutputTransform::Rec709), make(OutputTransform::DisplayP3),
                                         make(OutputTransform::Pq)};
  const Lights& lights_of = all[t == OutputTransform::Srgb ? 0 : t == OutputTransform::Rec709 ? 1 : t == OutputTransform::DisplayP3 ? 2 : 3];
  const auto light = [&](float v) {
    const float at = std::clamp(v, 0.0f, 1.0f) * float(kSteps);
    const int i = std::min(int(at), kSteps - 1);
    const float a = lights_of[std::size_t(i)], b = lights_of[std::size_t(i) + 1];
    return a + (b - a) * (at - float(i));
  };
  if (t == OutputTransform::Srgb)
    return srgb_value((light(rgb[0]) * 0.2126f + light(rgb[1]) * 0.7152f) + light(rgb[2]) * 0.0722f);
  const auto weight = lights(definition(t).primaries)[1];
  return curve_value(t, (light(rgb[0]) * float(weight[0]) + light(rgb[1]) * float(weight[1])) + light(rgb[2]) * float(weight[2]));
}

std::vector<std::uint16_t> p010(const Picture& p, OutputTransform output) {
  const bool top_left = output == OutputTransform::Pq;
  const Weights by = top_left ? kBt2020 : Weights{};
  const std::uint32_t w = p.width + (p.width & 1), h = p.height + (p.height & 1);
  std::vector<std::uint16_t> out(std::size_t(w) * h * 3 / 2);
  struct Colour {
    float r = 0, b = 0;
  };
  Row y_row = luma_row(by);
  for (float* v : {&y_row.r, &y_row.g, &y_row.b, &y_row.offset}) *v *= 4.0f;
  const auto colour = [&](Rgb v) {
    const float y = ((v.r * y_row.r + v.g * y_row.g) + v.b * y_row.b) * float(1.0 / 876.0);
    return Colour{v.r - y, v.b - y};
  };
  std::vector<Colour> blocks(std::size_t(w / 2) * (h / 2));
  for (std::uint32_t y = 0; y < h; y += 2)
    for (std::uint32_t x = 0; x < w; x += 2) {
      const auto at = [&](std::uint32_t i, std::uint32_t j) { return value10(p, x + i, y + j, output); };
      const Rgb s = top_left ? sited(p, x, y, output) : add(add(at(0, 0), at(0, 1)), add(at(1, 0), at(1, 1)));
      const Rgb mean{s.r * 0.25f, s.g * 0.25f, s.b * 0.25f};
      blocks[std::size_t(y / 2) * (w / 2) + x / 2] = colour(mean);
      const std::size_t to = std::size_t(h + y / 2) * w + x;
      out[to] = sample_of(cb_row(by), mean.r, mean.g, mean.b);
      out[to + 1] = sample_of(cr_row(by), mean.r, mean.g, mean.b);
    }
  const float red = float(by.kr / by.kg()), blue = float(by.kb / by.kg());
  const auto inside = [&](int i, int j) { return i >= 0 && j >= 0 && i < int(w / 2) && j < int(h / 2); };
  const auto block = [&](int i, int j) { return blocks[std::size_t(j) * (w / 2) + std::size_t(i)]; };
  const auto minus = [](Colour a, Colour b) { return Colour{a.r - b.r, a.b - b.b}; };
  const auto lesser = [](float a, float b) { return a > 0 ? std::max(std::min(a, b), 0.0f) : std::min(std::max(a, b), 0.0f); };
  for (std::uint32_t y = 0; y < h; ++y)
    for (std::uint32_t x = 0; x < w; ++x) {
      const Rgb v = value10(p, x, y, output);
      const int bx = int(x / 2), by_ = int(y / 2), dx = x % 2 || top_left ? 1 : -1, dy = y % 2 || top_left ? 1 : -1;
      const float wx = !top_left ? 0.25f : x % 2 ? 0.5f : 0.0f, wy = !top_left ? 0.25f : y % 2 ? 0.5f : 0.0f;
      const Colour own = block(bx, by_), is = colour(v);
      const auto known = [&](int i, int j) { return inside(i, j) && i / 8 == bx / 8 && j / 8 == by_ / 8; };
      const auto change = [&](int i, int j, std::uint32_t other_x, std::uint32_t other_y) {
        if (!inside(bx + i, by_ + j)) return Colour{};
        if (known(bx + i, by_ + j)) return minus(block(bx + i, by_ + j), own);
        if (!inside(bx - i, by_ - j)) return Colour{};
        const Colour rise = minus(is, colour(value10(p, other_x, other_y, output))), before = minus(own, block(bx - i, by_ - j));
        return Colour{lesser(2 * rise.r, before.r), lesser(2 * rise.b, before.b)};
      };
      const Colour side = change(dx, 0, x ^ 1, y), above = change(0, dy, x, y ^ 1);
      const Colour both = known(bx + dx, by_ + dy) ? minus(block(bx + dx, by_ + dy), own) : Colour{side.r + above.r, side.b + above.b};
      const float a = wx * (1 - wy), b = (1 - wx) * wy, c = wx * wy;
      const float off_r = (own.r + ((side.r * a + above.r * b) + both.r * c)) - is.r;
      const float off_b = (own.b + ((side.b * a + above.b * b) + both.b * c)) - is.b;
      float more = 0;
      if (off_r != 0 || off_b != 0) {
        const Rgb seen{v.r + off_r, v.g - (off_r * red + off_b * blue), v.b + off_b};
        const float want = brightness(output, {v.r, v.g, v.b});
        for (int k = 0; k < 2; ++k) more += want - brightness(output, {seen.r + more, seen.g + more, seen.b + more});
      }
      const float code = ((v.r * y_row.r + v.g * y_row.g) + v.b * y_row.b) + y_row.offset + more * 876.0f;
      out[std::size_t(y) * w + x] = std::uint16_t(std::uint16_t(std::clamp(std::floor(code + 0.5f), 64.0f, 940.0f)) << 6);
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
