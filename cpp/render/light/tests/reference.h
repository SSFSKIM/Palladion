// Light in float64 with nothing fitted: the model of lamps.slang written again, summed over directions or over a lamp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace palladion::render::light::reference {

inline constexpr double pi = std::numbers::pi;

struct V {
  double x = 0, y = 0, z = 0;
  friend V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
  friend V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
  friend V operator*(V a, double k) { return {a.x * k, a.y * k, a.z * k}; }
};
inline double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double length(V a) { return std::sqrt(dot(a, a)); }
inline V unit(V a) { return a * (1 / length(a)); }
inline V across(V n) { return unit(cross(n, std::abs(n.x) < .7 ? V{1, 0, 0} : V{0, 1, 0})); }

// The surface at the origin.
struct Surface {
  V n, v;
  double a = 1;  // GGX's alpha
  double f0 = .04, diffuse = 1, f90 = 1;
  double nv() const { return std::max(dot(n, v), 1e-4); }
};

inline double fresnel5(double vh) { return std::pow(1 - std::clamp(vh, 0., 1.), 5); }
inline double height(double nh, double a) {
  const double d = (1 - nh * nh) + nh * nh * a * a;
  return a * a / (pi * d * d);
}
inline double visible(double nv, double nl, double a) {
  const double a2 = a * a;
  return .5 / (nl * std::sqrt(nv * nv * (1 - a2) + a2) + nv * std::sqrt(nl * nl * (1 - a2) + a2));
}

// What one bounce mirrors of light of one from l, its cosine included.
inline double answer(const Surface& s, V l) {
  const double nl = dot(s.n, l);
  if (nl <= 0) return 0;
  const V h = unit(s.v + l);
  const double f = s.f0 + (s.f90 - s.f0) * fresnel5(dot(s.v, h));
  return f * height(dot(s.n, h), s.a) * visible(s.nv(), nl, s.a) * nl;
}

struct Rectangle {
  V c, x, y;  // the middle seen from the surface, and from it to two edges
  bool two_sided = false;
  bool lights() const { return two_sided || dot(c, cross(x, y)) > 0; }
  bool holds(V l) const {
    const V n = cross(x, y);
    const double t = dot(c, n) / dot(l, n);
    if (!(t > 0)) return false;
    const V p = l * t - c;
    return std::abs(dot(p, x)) <= dot(x, x) && std::abs(dot(p, y)) <= dot(y, y);
  }
};

// What one bounce mirrors under light(l): slopes drawn from the highlight, n x n of them, its steepest ones spread out,
// without which views along the surface lose a fiftieth.
template <class Light>
double mirrored(const Surface& s, int n, Light&& light) {
  const V t = across(s.n), b = cross(s.n, t);
  const double nv = s.nv();
  double sum = 0;
  for (int i = 0; i < n; ++i) {
    const double k = (i + .5) / n, u = 1 - k * k, tan2 = s.a * s.a * u / (1 - u), c = 1 / std::sqrt(1 + tan2), sine = std::sqrt(tan2) * c;
    for (int j = 0; j < n; ++j) {
      const double p = 2 * pi * (j + .5 * (i & 1) + .25) / n;
      const V h = t * (sine * std::cos(p)) + b * (sine * std::sin(p)) + s.n * c;
      const double vh = dot(s.v, h);
      const V l = h * (2 * vh) - s.v;
      const double nl = dot(s.n, l);
      if (nl <= 0 || vh <= 0) continue;
      const double much = light(l);
      if (much == 0) continue;
      sum += 2 * k * much * (s.f0 + (s.f90 - s.f0) * fresnel5(vh)) * visible(nv, nl, s.a) * nl * 4 * vh / c;
    }
  }
  return sum / n / n;
}
// What the bounces after the first multiply that by: a surface of f0 = 1 mirrors all that it gets.
inline double bounces(Surface s) {
  const double f0 = s.f0;
  s.f0 = s.f90 = 1;
  const double whole = mirrored(s, 160, [](V) { return 1.; }), leaves = std::sqrt(whole);
  return 1 + f0 * (1 / whole - 1) * leaves / (1 - f0 * (1 - leaves));
}

// What the matte part sends back of any light that falls on it: its colour times what the first bounce leaves of an even one.
inline double matte(const Surface& s) { return s.diffuse > 0 ? s.diffuse * (1 - mirrored(s, 200, [](V) { return 1.; })) : 0; }

// The matte part under a rectangle of luminance one, over n x n points of it.
inline double diffuse(const Surface& s, const Rectangle& r, int n) {
  if (!r.lights()) return 0;
  const V k = cross(r.x, r.y);
  double sum = 0;
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      const V p = r.c + r.x * (2 * (i + .5) / n - 1) + r.y * (2 * (j + .5) / n - 1);
      const double d2 = dot(p, p);
      sum += std::max(dot(s.n, p), 0.) * std::abs(dot(p, k)) / (d2 * d2);
    }
  return matte(s) / pi * sum * 4 / n / n;
}

// The share of the half-sphere round n, by cosine, that a rectangle fills: Lambert's sum over the part above ground.
inline double share(V n, const Rectangle& r) {
  std::vector<V> in{r.c - r.x - r.y, r.c + r.x - r.y, r.c + r.x + r.y, r.c - r.x + r.y}, out;
  for (std::size_t i = 0; i < in.size(); ++i) {
    const V a = in[i], b = in[(i + 1) % in.size()];
    const double ha = dot(a, n), hb = dot(b, n);
    if (ha >= 0) out.push_back(a);
    if ((ha >= 0) != (hb >= 0)) out.push_back(a + (b - a) * (ha / (ha - hb)));
  }
  double sum = 0;
  for (std::size_t i = 0; i < out.size(); ++i) {
    const V a = out[i], b = out[(i + 1) % out.size()], k = cross(a, b);
    const double l = length(k);
    if (l > 0) sum += dot(k, n) / l * std::atan2(l, dot(a, b));
  }
  return sum / (2 * pi);
}

// What one bounce mirrors under a disc of directions round l, `angle` wide in all, giving one lux to a surface that faces it:
// n x n directions of the disc and n x n slopes of the highlight, each weighed by both chances.
inline double under_disc(const Surface& s, V l, double angle, int n) {
  const V t = across(l), b = cross(l, t), p = across(s.n), q = cross(s.n, p);
  const double low = std::cos(angle / 2), by_disc = 1 / (2 * pi * (1 - low));
  double sum = 0;
  auto add = [&](V w) {
    if (dot(s.n, w) <= 0) return;
    const V h = unit(s.v + w);
    const double nh = dot(s.n, h);
    sum += answer(s, w) / (by_disc + height(nh, s.a) * nh / (4 * dot(s.v, h)));
  };
  for (int i = 0; i < n; ++i)
    for (int j = 0; j < n; ++j) {
      const double u = (i + .5) / n, turn = 2 * pi * std::fmod((j + .5) / n + .618034 * i, 1.);
      const double c = 1 - (1 - low) * u, r = std::sqrt(1 - c * c);
      add(l * c + t * (r * std::cos(turn)) + b * (r * std::sin(turn)));
      const double tan2 = s.a * s.a * u / (1 - u), k = 1 / std::sqrt(1 + tan2), m = std::sqrt(tan2) * k;
      const V h = p * (m * std::cos(turn)) + q * (m * std::sin(turn)) + s.n * k;
      const V w = h * (2 * dot(s.v, h)) - s.v;
      if (dot(s.v, h) > 0 && dot(w, l) >= low) add(w);
    }
  return sum * by_disc / n / n;
}

struct Sky {
  double overhead, horizon, below;
  double operator()(V l) const { return l.z < 0 ? below : horizon + (overhead - horizon) * l.z; }
  // Its cosine-weighted mean round a normal at the sine z above the horizon.
  double even(double z) const {
    const double lens = (std::sqrt(1 - z * z) + z * (pi - std::acos(z))) / pi;
    return horizon * (1 + z) / 2 + (overhead - horizon) * 2 / 3 * lens + below * (1 - z) / 2;
  }
};

}  // namespace palladion::render::light::reference
