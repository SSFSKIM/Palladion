// The colours between two stops of a list, and a list read as a table: the one place that mixes in the encoded values, in
// linear light or in OKLab, for a 2D gradient and for a surface coloured by value alike.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

struct StopColours {
  using D3 = std::array<double, 3>;
  using D4 = std::array<double, 4>;
  schema::Interpolation space;
  bool premultiplied;
  D4 a, b;  // in the space, premultiplied where that is asked for

  static double decoded(double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
  static double encoded(double v) { return v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055; }
  static D3 times(const double (&m)[3][3], const D3& v) {
    D3 r{};
    for (int i = 0; i < 3; ++i)
      for (int k = 0; k < 3; ++k) r[std::size_t(i)] += m[i][k] * v[std::size_t(k)];
    return r;
  }
  // Björn Ottosson's matrices, from linear sRGB and back.
  static D3 oklab(const D3& rgb) {
    static constexpr double a[3][3] = {{.4122214708, .5363325363, .0514459929}, {.2119034982, .6806995451, .1073969566}, {.0883024619, .2817188376, .6299787005}};
    static constexpr double b[3][3] = {{.2104542553, .7936177850, -.0040720468}, {1.9779984951, -2.4285922050, .4505937099}, {.0259040371, .7827717662, -.8086757660}};
    D3 v = times(a, rgb);
    for (double& x : v) x = std::cbrt(x);
    return times(b, v);
  }
  static D3 from_oklab(const D3& lab) {
    static constexpr double a[3][3] = {{1, .3963377774, .2158037573}, {1, -.1055613458, -.0638541728}, {1, -.0894841775, -1.2914855480}};
    static constexpr double b[3][3] = {{4.0767416621, -3.3077115913, .2309699292}, {-1.2684380046, 2.6097574011, -.3413193965}, {-.0041960863, -.7034186147, 1.7076147010}};
    D3 v = times(a, lab);
    for (double& x : v) x = x * x * x;
    return times(b, v);
  }

  static D4 into(const Vec4& c, schema::Interpolation space, bool premultiplied) {
    D3 v{c[0], c[1], c[2]};
    if (space != schema::Interpolation::Encoded)
      for (double& x : v) x = decoded(x);
    if (space == schema::Interpolation::OkLab) v = oklab(v);
    const double k = premultiplied ? double(c[3]) : 1;
    return {v[0] * k, v[1] * k, v[2] * k, c[3]};
  }
  /// Encoded and premultiplied, at the share s of the way from a to b.
  D4 at(double s) const {
    D4 c;
    for (std::size_t k = 0; k < 4; ++k) c[k] = a[k] + (b[k] - a[k]) * s;
    if (premultiplied && space == schema::Interpolation::Encoded) return c;
    if (c[3] <= 0) return {};
    D3 v{c[0], c[1], c[2]};
    if (premultiplied)
      for (double& x : v) x /= c[3];
    if (space == schema::Interpolation::OkLab) v = from_oklab(v);
    if (space != schema::Interpolation::Encoded)
      for (double& x : v) x = encoded(std::clamp(x, 0., 1.));
    return {std::clamp(v[0], 0., 1.) * c[3], std::clamp(v[1], 0., 1.) * c[3], std::clamp(v[2], 0., 1.) * c[3], c[3]};
  }
};

/// An opaque list at `n` even places from 0 to 1, in linear light, mixed with `base` by `share`: what a surface's shading
/// reads, straight between two entries. A hard stop is as wide as one step of the table.
inline std::vector<std::array<float, 4>> linear_table(const StopList& list, float share, const Vec4& base, std::size_t n) {
  std::vector<std::array<float, 4>> out(n);
  const auto& s = list.stops;
  std::size_t next = 0;  // the first stop beyond the place
  for (std::size_t i = 0; i < n; ++i) {
    const double t = double(i) / double(n - 1);
    while (next < s.size() && double(s[next].place) <= t) ++next;
    const GradientStop &lo = s[next ? next - 1 : 0], &hi = s[std::min(next, s.size() - 1)];
    const double from = lo.place, to = hi.place;
    const StopColours between{list.interpolation, list.premultiplied, StopColours::into(lo.color, list.interpolation, list.premultiplied),
                              StopColours::into(hi.color, list.interpolation, list.premultiplied)};
    const auto c = between.at(to > from ? std::clamp((t - from) / (to - from), 0., 1.) : 0);
    for (std::size_t k = 0; k < 3; ++k) out[i][k] = share == 1 ? float(StopColours::decoded(c[k])) : float(base[k] + (StopColours::decoded(c[k]) - base[k]) * share);
    out[i][3] = 1;
  }
  return out;
}

/// The place, from 0 to 1 between the ends of `c`, of the value at a point of the surface before its model, as the form
/// f · (x, y, z, 1); of Formula and Vertex, of the point's own number in the place of x. A range of no width puts every value in the middle.
inline std::array<float, 4> value_place(const ValueColor& c) {
  const double width = double(c.high) - double(c.low);
  std::array<float, 4> f{0, 0, 0, .5f};
  if (!(std::fabs(width) > 0)) return f;
  f[c.value > schema::SurfaceValue::Z ? 0 : std::size_t(c.value)] = float(1 / width);
  f[3] = float(-double(c.low) / width);
  return f;
}

}  // namespace palladion::scene
