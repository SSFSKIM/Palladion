// Points, directions and colours in binary64.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace palladion::reference::scene {

inline constexpr double kPi = std::numbers::pi;

struct Vec {
  double x = 0, y = 0, z = 0;
  bool operator==(const Vec&) const = default;
  double operator[](int k) const { return k == 0 ? x : k == 1 ? y : z; }
  Vec& operator+=(const Vec& b) { return x += b.x, y += b.y, z += b.z, *this; }
};
inline Vec operator+(Vec a, const Vec& b) { return a += b; }
inline Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec operator-(const Vec& a) { return {-a.x, -a.y, -a.z}; }
inline Vec operator*(const Vec& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec operator*(double s, const Vec& a) { return a * s; }
inline Vec operator*(const Vec& a, const Vec& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline Vec operator/(const Vec& a, double s) { return {a.x / s, a.y / s, a.z / s}; }
inline double dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(const Vec& a) { return std::sqrt(dot(a, a)); }
inline Vec unit(const Vec& a) { return a / length(a); }
inline double largest(const Vec& a) { return std::max({std::fabs(a.x), std::fabs(a.y), std::fabs(a.z)}); }
inline bool finite(const Vec& a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
/// The primaries that light is worked out in; what is written is stated in sRGB's.
enum class Primaries : unsigned char { Srgb, Rec2020 };
/// Between the two, over the same white, from their chromaticities (ITU-R BT.709 and BT.2020).
Vec to_rec2020(const Vec& srgb);
Vec from_rec2020(const Vec& c);
inline Vec lit_in(Primaries p, const Vec& srgb) { return p == Primaries::Srgb ? srgb : to_rec2020(srgb); }
/// Of a colour over sRGB's primaries, or over others.
double luminance(const Vec& c, Primaries p);
inline double luminance(const Vec& c) { return 0.2126 * c.x + 0.7152 * c.y + 0.0722 * c.z; }

/// Two unit vectors that make a right-handed frame with the unit vector `z`.
struct Frame {
  Vec x, y, z;
  explicit Frame(const Vec& n) : z(n) {
    const double s = std::copysign(1.0, n.z), a = -1 / (s + n.z), b = n.x * n.y * a;
    x = {1 + s * n.x * n.x * a, s * b, -s * n.x}, y = {b, s + n.y * n.y * a, -n.y};
  }
  Vec out(const Vec& l) const { return x * l.x + y * l.y + z * l.z; }
  Vec in(const Vec& w) const { return {dot(w, x), dot(w, y), dot(w, z)}; }
};

/// An affine map: its columns, then where it puts the origin.
struct Place {
  Vec x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, at;
  static Place of(const std::array<double, 16>& m) {
    return {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}, {m[12], m[13], m[14]}};
  }
  Vec direction(const Vec& d) const { return x * d.x + y * d.y + z * d.z; }
  Vec point(const Vec& p) const { return direction(p) + at; }
  Place inverse() const {
    const double d = determinant();
    const Vec a = cross(y, z) / d, b = cross(z, x) / d, c = cross(x, y) / d;  // the inverse's rows
    Place p{{a.x, b.x, c.x}, {a.y, b.y, c.y}, {a.z, b.z, c.z}, {}};
    p.at = -p.direction(at);
    return p;
  }
  bool operator==(const Place&) const = default;
  double determinant() const { return dot(cross(x, y), z); }
  /// A normal by the inverse transpose, its length unspecified, on the side that the map carries it to.
  Vec normal(const Vec& n) const {
    const double s = determinant() < 0 ? -1 : 1;
    return s * (cross(y, z) * n.x + cross(z, x) * n.y + cross(x, y) * n.z);
  }
};

/// The sRGB transfer curve, carried on above 1 and mirrored below 0.
inline double encode(double v) {
  const double a = std::fabs(v), e = a <= 0.0031308 ? 12.92 * a : 1.055 * std::pow(a, 1 / 2.4) - 0.055;
  return std::copysign(e, v);
}
inline double decode(double v) {
  const double a = std::fabs(v), l = a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4);
  return std::copysign(l, v);
}
inline Vec decode(const Vec& c) { return {decode(c.x), decode(c.y), decode(c.z)}; }
/// The 8-bit code of a linear value, before it is rounded.
inline double code(double linear) { return 255 * std::clamp(encode(linear), 0.0, 1.0); }
inline Vec code(const Vec& c) { return {code(c.x), code(c.y), code(c.z)}; }

}  // namespace palladion::reference::scene
