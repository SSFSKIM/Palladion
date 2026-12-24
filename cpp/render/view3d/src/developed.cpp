#include "palladion/render/view3d/developed.h"

#include <algorithm>
#include <cmath>

namespace palladion::render::view3d {
namespace {
using V3 = std::array<double, 3>;
using M3 = std::array<V3, 3>;  // rows

// The numbers of cpp/render/frame/colour/agx.ocio, which says whose they are (colour/NOTICE.md there).
constexpr M3 kTo2020{{{0.627403895934699, 0.3292830383778838, 0.043313065687417183},
                      {0.069097289358232, 0.9195403950754588, 0.011362315566309173},
                      {0.016391438875150224, 0.08801330787722578, 0.8955952532476239}}};
constexpr M3 kInset{{{0.856627153315983, 0.0951212405381588, 0.0482516061458583},
                     {0.137318972929847, 0.761241990602591, 0.101439036467562},
                     {0.11189821299995, 0.0767994186031903, 0.811302368396859}}};
constexpr M3 kFilm{{{1.141732, -0.128736, -0.012996}, {-0.038268, 1.051264, -0.012996}, {-0.038268, -0.128736, 1.167004}}};
constexpr M3 kFromOutset{{{0.899796955911611, 0.0871996192028351, 0.013003424885555},
                          {0.11142098895748, 0.875575586156966, 0.0130034248855548},
                          {0.11142098895748, 0.0871996192028349, 0.801379391839686}}};
constexpr double kGamma = 2.2;

constexpr V3 operator*(const M3& m, const V3& v) {
  V3 out{};
  for (std::size_t r = 0; r < 3; ++r) out[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2];
  return out;
}
constexpr M3 inverse(const M3& m) {
  M3 out{};
  const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                     m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c) {
      const std::size_t a = (c + 1) % 3, b = (c + 2) % 3, p = (r + 1) % 3, q = (r + 2) % 3;
      out[r][c] = (m[a][p] * m[b][q] - m[a][q] * m[b][p]) / det;
    }
  return out;
}
constexpr M3 kFrom2020 = inverse(kTo2020), kFromInset = inverse(kInset), kFromFilm = inverse(kFilm), kOutset = inverse(kFromOutset);
template <class F>
V3 each(V3 v, F f) {
  for (double& x : v) x = f(x);
  return v;
}

struct Agx {
  double low, high, power;  // stops
  bool film;
  static Agx of(Developer d) {
    return d == Developer::AgxFilm ? Agx{-12.969008, 3.530991, 1.2, true} : Agx{-12.47393, 4.026069, 1, false};
  }
  double curve(double x) const {
    double y = 0;
    for (const double c : {-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857}) y = y * x + c;
    return std::pow(std::max(y, 0.), power);
  }
  // It rises but for its first hundredth, below what 8 bits show.
  double back(double y) const {
    double lo = .02, hi = 1;
    for (int k = 0; k < 50; ++k) {
      const double mid = (lo + hi) / 2;
      (curve(mid) < y ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
  }
};

constexpr double kStart = .8 - .04, kFade = .15;  // Khronos PBR Neutral's (shaders/frame/pbr_neutral.slang)
V3 neutral(V3 c) {
  c = each(c, [](double v) { return std::max(v, 0.); });
  const double x = std::min({c[0], c[1], c[2]}), off = x < .08 ? x - 6.25 * x * x : .04;
  c = each(c, [&](double v) { return v - off; });
  const double peak = std::max({c[0], c[1], c[2]});
  if (peak < kStart) return c;
  const double d = 1 - kStart, shown = 1 - d * d / (peak + d - kStart), white = 1 - 1 / (kFade * (peak - shown) + 1);
  return each(c, [&](double v) { return v * shown / peak * (1 - white) + shown * white; });
}
V3 not_neutral(V3 c) {
  const double shown = std::min(std::max({c[0], c[1], c[2]}), .995);  // white itself is the light of no end
  if (shown >= kStart) {
    const double d = 1 - kStart, peak = d * d / (1 - shown) - d + kStart, white = 1 - 1 / (kFade * (peak - shown) + 1);
    c = each(c, [&](double v) { return std::max(std::min(v, shown) - shown * white, 0.) / (1 - white) * peak / shown; });
  }
  const double x = std::min({c[0], c[1], c[2]});  // 6.25 y^2 of what was the least part y
  const double off = x < 6.25 * .08 * .08 ? std::sqrt(x / 6.25) - x : .04;
  return each(c, [&](double v) { return v + off; });
}
}  // namespace

Developer developer(std::string_view t) {
  return t == "Khronos PBR Neutral" ? Developer::Neutral : t == "AgX" ? Developer::Agx : t == "AgX film" ? Developer::AgxFilm : Developer::None;
}

V3 developed(Developer by, V3 light) {
  const auto shown = [](const V3& c) { return each(c, [](double v) { return std::clamp(v, 0., 1.); }); };
  if (by == Developer::None) return shown(light);
  if (by == Developer::Neutral) return shown(neutral(light));
  const Agx a = Agx::of(by);
  V3 c = kInset * each(kTo2020 * light, [](double v) { return std::max(v, 0.); });
  c = each(c, [&](double v) { return a.curve(std::clamp((std::log2(std::max(v, 1e-10)) - a.low) / (a.high - a.low), 0., 1.)); });
  if (a.film) c = kFilm * c;
  return shown(kFrom2020 * each(kOutset * c, [](double v) { return std::pow(std::max(v, 0.), kGamma); }));
}

V3 light_of(Developer by, V3 colour) {
  colour = each(colour, [](double v) { return std::clamp(v, 0., 1.); });
  if (by == Developer::None) return colour;
  if (by == Developer::Neutral) return not_neutral(colour);
  const Agx a = Agx::of(by);
  V3 c = kFromOutset * each(kTo2020 * colour, [](double v) { return std::pow(v, 1 / kGamma); });
  if (a.film) c = kFromFilm * c;
  c = each(c, [&](double v) { return std::exp2(a.low + (a.high - a.low) * a.back(v)); });
  return each(kFrom2020 * each(kFromInset * c, [](double v) { return std::max(v, 0.); }), [](double v) { return std::max(v, 0.); });
}

}  // namespace palladion::render::view3d
