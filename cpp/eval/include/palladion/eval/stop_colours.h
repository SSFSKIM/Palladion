// The colours between two stops of a list: the one place that mixes in the encoded values, in linear light or in OKLab, for a
// 2D gradient, a surface coloured by value and a scale from value to colour alike.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "palladion/ir/schema.h"

namespace palladion::eval {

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
  static constexpr double kConesOf[3][3] = {{.4122214708, .5363325363, .0514459929}, {.2119034982, .6806995451, .1073969566}, {.0883024619, .2817188376, .6299787005}};
  static constexpr double kLabOf[3][3] = {{.2104542553, .7936177850, -.0040720468}, {1.9779984951, -2.4285922050, .4505937099}, {.0259040371, .7827717662, -.8086757660}};
  static constexpr double kConesFrom[3][3] = {{1, .3963377774, .2158037573}, {1, -.1055613458, -.0638541728}, {1, -.0894841775, -1.2914855480}};
  static constexpr double kLightFrom[3][3] = {{4.0767416621, -3.3077115913, .2309699292}, {-1.2684380046, 2.6097574011, -.3413193965}, {-.0041960863, -.7034186147, 1.7076147010}};
  /// A cube root by Newton's steps, whose operations every processor rounds alike: std::cbrt's last bits are its library's.
  static double cube_root(double x) {
    if (!(std::fabs(x) > 0)) return x;
    int e;
    const double part = std::frexp(std::fabs(x), &e);
    const int more = ((e % 3) + 3) % 3;
    const double v = std::ldexp(part, more);  // from 1/2 to 4, and a cube of a power of two beside it
    double y = .65 + .25 * v;                 // within 0.1 of it
    for (int k = 0; k < 5; ++k) y -= (y * y * y - v) / (3 * y * y);
    return std::copysign(std::ldexp(y, (e - more) / 3), x);
  }
  static D3 oklab(const D3& rgb) {
    D3 v = times(kConesOf, rgb);
    for (double& x : v) x = cube_root(x);
    return times(kLabOf, v);
  }
  static D3 from_oklab(const D3& lab) {
    D3 v = times(kConesFrom, lab);
    for (double& x : v) x = x * x * x;
    return times(kLightFrom, v);
  }

  /// An encoded colour in the space, `c[3]` its alpha.
  template <class Colour>
  static D4 into(const Colour& c, schema::Interpolation space, bool premultiplied) {
    D3 v{double(c[0]), double(c[1]), double(c[2])};
    if (space != schema::Interpolation::Encoded)
      for (double& x : v) x = decoded(x);
    if (space == schema::Interpolation::OkLab) v = oklab(v);
    const double k = premultiplied ? double(c[3]) : 1;
    return {v[0] * k, v[1] * k, v[2] * k, double(c[3])};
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

}  // namespace palladion::eval
