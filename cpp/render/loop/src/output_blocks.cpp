// What engine.out.surface10's kernels are given of an output beside sRGB (outputs.h, output_block).
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "palladion/render/loop/outputs.h"

namespace palladion::render::loop {
namespace {

using ir::OutputTransform;
using Matrix = std::array<std::array<double, 3>, 3>;  // by row

Matrix operator*(const Matrix& a, const Matrix& b) {
  Matrix out{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
  return out;
}

Matrix inverse(const Matrix& m) {
  const auto minor = [&](int i, int j) {
    const int a = (i + 1) % 3, b = (i + 2) % 3, c = (j + 1) % 3, d = (j + 2) % 3;
    return m[a][c] * m[b][d] - m[a][d] * m[b][c];
  };
  const double whole = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
  Matrix out{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) out[i][j] = minor(j, i) / whole;
  return out;
}

// Light in these primaries, white at 1, as CIE XYZ. By their chromaticities (H.273, table 2), D65's in each.
struct Primaries {
  double r[2], g[2], b[2];
};
constexpr Primaries kSrgbPrimaries{{0.640, 0.330}, {0.300, 0.600}, {0.150, 0.060}},
    kP3Primaries{{0.680, 0.320}, {0.265, 0.690}, {0.150, 0.060}},
    k2020Primaries{{0.708, 0.292}, {0.170, 0.797}, {0.131, 0.046}};

Matrix xyz_of(const Primaries& p) {
  constexpr double white[2] = {0.3127, 0.3290};
  const auto xyz = [](const double (&c)[2]) { return std::array{c[0] / c[1], 1.0, (1.0 - c[0] - c[1]) / c[1]}; };
  const auto r = xyz(p.r), g = xyz(p.g), b = xyz(p.b), w = xyz(white);
  Matrix m{};
  for (int i = 0; i < 3; ++i) m[i] = {r[i], g[i], b[i]};
  const Matrix back = inverse(m);
  for (int j = 0; j < 3; ++j) {
    const double much = back[j][0] * w[0] + back[j][1] * w[1] + back[j][2] * w[2];
    for (int i = 0; i < 3; ++i) m[i][j] *= much;
  }
  return m;
}

double srgb(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055; }
double gamma24(double v) { return std::pow(v, 1.0 / 2.4); }
// SMPTE ST 2084's, of light with graphics white at 1.
double pq(double v) {
  const double p = std::pow(v * kPqWhiteNits / 10000.0, 2610.0 / 16384.0);
  return std::pow((3424.0 / 4096.0 + 2413.0 / 128.0 * p) / (1.0 + 2392.0 / 128.0 * p), 2523.0 / 32.0);
}

double srgb_light(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double gamma24_light(double v) { return std::pow(v, 2.4); }
double pq_light(double v) {
  const double p = std::pow(v, 32.0 / 2523.0);
  return std::pow(std::max(p - 3424.0 / 4096.0, 0.0) / (2413.0 / 128.0 - 2392.0 / 128.0 * p), 16384.0 / 2610.0) * 10000.0 / kPqWhiteNits;
}

struct Curve {
  double (*encode)(double);
  double (*light)(double);  // its inverse
  double most;  // the largest value it takes
  int first;    // the power of two at which its segments begin
};

// The weights by which a matrix makes luma of R'G'B': BT.709's, and BT.2020's.
struct Luma {
  double r, g, b;
};
constexpr Luma k709{0.2126, 0.7152, 0.0722}, k2020{0.2627, 0.6780, 0.0593};

std::vector<float> block_of(const Primaries& to, const Curve& curve, bool top_left, const Luma& by) {
  // The same primaries need no rounding.
  constexpr Matrix same{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  const Matrix m = &to == &kSrgbPrimaries ? same : inverse(xyz_of(to)) * xyz_of(kSrgbPrimaries);
  std::vector<float> out(kOutputBlockHead);
  // Display P3 has sRGB's blue: what binary64 leaves in the place of those two zeros is not light.
  for (int i = 0; i < 9; ++i) out[i] = std::abs(m[i / 3][i % 3]) < 1e-12 ? 0.0f : float(m[i / 3][i % 3]);
  // 32 segments between each power of two and the next, so a value's exponent and its first five bits name its own. Each is
  // the chord between the curve's values at its two ends, held as its slope and its value at 0.
  std::uint32_t count = 0;
  for (double from = std::ldexp(1.0, curve.first); from < curve.most; from *= 2)
    for (int i = 0; i < 32; ++i) {
      const double a = from * (1.0 + i / 32.0), b = from * (1.0 + (i + 1) / 32.0);
      if (a >= curve.most) break;
      const double at_a = curve.encode(a), slope = (curve.encode(b) - at_a) / (b - a);
      out.push_back(float(slope));
      // Below 0.0031308 sRGB's is a line through 0.
      out.push_back(curve.encode == srgb && b <= 0.0031308 ? 0.0f : float(at_a - slope * a));
      ++count;
    }
  out[9] = float(curve.most);
  out[10] = std::bit_cast<float>(std::bit_cast<std::uint32_t>(std::ldexp(1.0f, curve.first)) >> 18);
  out[11] = std::bit_cast<float>(count);
  out[12] = std::bit_cast<float>(std::uint32_t(top_left));
  for (int i = 0; i < 3; ++i) out[13 + i] = float(xyz_of(to)[1][i]);  // the brightness of each primary
  out[16] = float(by.r / by.g), out[17] = float(by.b / by.g);
  for (std::uint32_t i = 0; i <= kLightSteps; ++i) out.push_back(float(curve.light(double(i) / kLightSteps)));
  return out;
}

}  // namespace

bool chroma_top_left(OutputTransform t) { return t == OutputTransform::Pq; }

std::span<const float> output_block(OutputTransform t) {
  static const std::array<std::vector<float>, 3> blocks{
      block_of(kSrgbPrimaries, {gamma24, gamma24_light, 1.0, -35}, chroma_top_left(OutputTransform::Rec709), k709),
      block_of(kP3Primaries, {srgb, srgb_light, 1.0, -9}, chroma_top_left(OutputTransform::DisplayP3), k709),
      block_of(k2020Primaries, {pq, pq_light, kPqPeakNits / kPqWhiteNits, -30}, chroma_top_left(OutputTransform::Pq), k2020)};
  if (t == OutputTransform::Srgb) throw std::logic_error("sRGB's own kernels take no block");
  return blocks.at(std::size_t(t) - 1);
}

}  // namespace palladion::render::loop
