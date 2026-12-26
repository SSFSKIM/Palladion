// The exact renderer's `Hair`, word for word from tests/reference/scene/lobe.{h,cpp} at origin/c9/exact-3d-lobes, but for the
// ways it takes by chance, which no test here asks for; `along` and `about` are open here, so that each part can be held by
// itself. This file goes when that branch lands: then strand_gpu_test.cpp includes lobe.h and vec.h.
#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace palladion::reference::scene {

inline constexpr double kPi = std::numbers::pi;
inline const double kNarrowest = std::sqrt(0.002);  // the roughness under which no lobe is narrower

struct Vec {
  double x = 0, y = 0, z = 0;
  double operator[](int k) const { return k == 0 ? x : k == 1 ? y : z; }
};
inline Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec operator*(const Vec& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline Vec operator*(const Vec& a, const Vec& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

/// A thread (Chiang, Bitterli, Tappan and Burley 2016, as pbrt-v4's HairBxDF has it) seen from one direction at one place across
/// it, in the frame whose x runs along it to its tip and whose z is the surface's normal. It takes light from all round.
class Hair {
 public:
  struct Made {
    Vec color;             // over light's primaries, as it was written: held to its range here
    double roughness = 0;  // along the thread and about it
    double tilt = 0;       // of its scales, radians
    double specular = 1;   // times what its outside mirrors
  };
  Hair(const Made& made, const Vec& v);
  /// f |cos| of what its outside throws back, and of what went into it and comes out.
  Vec outside(const Vec& l) const { return shares_[0] * (along(0, l) * about(0, l)); }
  Vec inside(const Vec& l) const;
  /// How much of a white light it sends back, by channel, over 0 to 3 passes: A_p.
  const Vec& share(int p) const { return shares_[p]; }

  double along(int p, const Vec& l) const;  // M_p
  double about(int p, const Vec& l) const;  // N_p

 private:
  Vec shares_[4];
  double sin_[4], cos_[4];  // of the viewer's angle, leant for each of the passes
  double wide_[4];          // v_p
  double round_, trim_;     // s, and what of a logistic lies within a turn
  double from_[3];          // the angle about the thread at which each of the passes is brightest
};

/// e^-x I0(x), x from 0.
inline double bessel_i0e(double x) {
  if (x < 18) {
    double sum = 1, term = 1;
    for (int k = 1; term > sum * 1e-17; ++k) term *= x * x / (4.0 * k * k), sum += term;
    return sum * std::exp(-x);
  }
  // Hankel's series far out: its terms fall until about the 2x-th.
  double sum = 1, term = 1;
  for (int k = 1; k < 32 && term > 1e-17; ++k) term *= (2.0 * k - 1) * (2.0 * k - 1) / (8 * x * k), sum += term;
  return sum / std::sqrt(2 * kPi * x);
}

namespace {
double logistic(double x, double s) {
  const double e = std::exp(-std::fabs(x) / s);
  return e / (s * (1 + e) * (1 + e));
}
double logistic_below(double x, double s) { return 1 / (1 + std::exp(-x / s)); }
/// Of light that meets glass of index `eta` from the air, at an angle of cosine `cos`, what is thrown back.
double fresnel(double cos, double eta) {
  const double c = std::clamp(cos, 0.0, 1.0), t = std::sqrt(1 - (1 - c * c) / (eta * eta));
  const double a = (eta * c - t) / (eta * c + t), b = (c - eta * t) / (c + eta * t);
  return (a * a + b * b) / 2;
}
}  // namespace

inline Hair::Hair(const Made& made, const Vec& v) {
  constexpr double kIndex = 1.55;
  const double b = std::clamp(made.roughness, kNarrowest, 1.0), b2 = b * b;
  const double least = 0.726 * b + 0.812 * b2 + 3.7 * std::pow(b, 20);
  wide_[0] = least * least, wide_[1] = 0.25 * wide_[0], wide_[2] = wide_[3] = 4 * wide_[0];
  round_ = std::sqrt(kPi / 8) * (0.265 * b + 1.194 * b2 + 5.372 * std::pow(b, 22));
  trim_ = logistic_below(kPi, round_) - logistic_below(-kPi, round_);

  const double sin_o = std::clamp(v.x, -1.0, 1.0), cos_o = std::hypot(v.y, v.z);
  const double h = cos_o > 0 ? std::clamp(-v.y / cos_o, -1.0, 1.0) : 0;  // n · (e × t)
  const double lean[4] = {-2 * made.tilt, made.tilt, 4 * made.tilt, 0};
  for (int p = 0; p < 4; ++p) {
    sin_[p] = sin_o * std::cos(lean[p]) + cos_o * std::sin(lean[p]);
    cos_[p] = std::fabs(cos_o * std::cos(lean[p]) - sin_o * std::sin(lean[p]));
  }
  const double sin_t = sin_o / kIndex, cos_t = std::sqrt(1 - sin_t * sin_t);
  const double sin_gt = h * cos_o / std::sqrt(kIndex * kIndex - sin_o * sin_o), cos_gt = std::sqrt(1 - sin_gt * sin_gt);
  const double gamma_o = std::asin(h), gamma_t = std::asin(sin_gt), phi = cos_o > 0 ? std::atan2(v.z, v.y) : 0;
  for (int p = 0; p < 3; ++p) from_[p] = phi + 2 * p * gamma_t - 2 * gamma_o + p * kPi;

  // What a channel loses on one way through, and what is thrown back where it goes in, and at each wall within.
  const double q = 5.969 + b * (-0.215 + b * (2.532 + b * (-10.73 + b * (5.574 + b * 0.245))));
  const double back = std::min(std::max(made.specular, 0.0) * fresnel(cos_o * std::sqrt(1 - h * h), kIndex), 1.0);
  const auto pass = [&](double c) {
    const double root = std::log(std::clamp(c, 0.001, 1.0)) / q;
    return std::exp(-root * root * 2 * cos_gt / cos_t);
  };
  const Vec t{pass(made.color.x), pass(made.color.y), pass(made.color.z)};
  shares_[0] = Vec{1, 1, 1} * back, shares_[1] = t * ((1 - back) * (1 - back)), shares_[2] = shares_[1] * t * back;
  const auto rest = [&](double second, double through) { return through * back < 1 ? second * back * through / (1 - through * back) : 0; };
  shares_[3] = {rest(shares_[2].x, t.x), rest(shares_[2].y, t.y), rest(shares_[2].z, t.z)};
}

inline double Hair::along(int p, const Vec& l) const {
  // e^(-sin sin / v) I0(cos cos / v) / (2 v sinh(1 / v)), its large powers taken together.
  const double cos_i = std::hypot(l.y, l.z), v = wide_[p], a = cos_i * cos_[p] / v;
  return std::exp(a - (l.x * sin_[p] + 1) / v) * bessel_i0e(a) / (v * -std::expm1(-2 / v));
}

inline double Hair::about(int p, const Vec& l) const {
  if (p == 3) return 1 / (2 * kPi);
  return logistic(std::remainder(std::atan2(l.z, l.y) - from_[p], 2 * kPi), round_) / trim_;
}

inline Vec Hair::inside(const Vec& l) const { return shares_[1] * (along(1, l) * about(1, l)) + shares_[2] * (along(2, l) * about(2, l)) + shares_[3] * (along(3, l) * about(3, l)); }

}  // namespace palladion::reference::scene
