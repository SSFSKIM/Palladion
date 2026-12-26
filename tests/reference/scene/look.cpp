#include "look.h"

#include <OpenColorIO/OpenColorIO.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <numbers>
#include <stdexcept>
#include <vector>

#include "palladion/ir/hash.h"

namespace OCIO = OCIO_NAMESPACE;

namespace palladion::reference::scene {

struct Look::View {
  OCIO::ConstCPUProcessorRcPtr cpu;
};

namespace {
struct Matrix {
  Vec rows[3];
  Vec operator()(const Vec& c) const { return {dot(rows[0], c), dot(rows[1], c), dot(rows[2], c)}; }
};
Matrix times(const Matrix& a, const Matrix& b) {
  Matrix out;
  for (int i = 0; i < 3; ++i) {
    const Vec& r = a.rows[i];
    out.rows[i] = b.rows[0] * r.x + b.rows[1] * r.y + b.rows[2] * r.z;
  }
  return out;
}
Matrix inverse(const Matrix& m) {
  const Vec a = cross(m.rows[1], m.rows[2]), b = cross(m.rows[2], m.rows[0]), c = cross(m.rows[0], m.rows[1]);
  const double d = dot(m.rows[0], a);
  return {{Vec{a.x, b.x, c.x} / d, Vec{a.y, b.y, c.y} / d, Vec{a.z, b.z, c.z} / d}};
}
/// To CIE XYZ, of primaries by their chromaticities, whose sum is D65's white at Y = 1.
Matrix to_xyz(double rx, double ry, double gx, double gy, double bx, double by) {
  const Matrix p{{{rx / ry, gx / gy, bx / by}, {1, 1, 1}, {(1 - rx - ry) / ry, (1 - gx - gy) / gy, (1 - bx - by) / by}}};
  const Vec white{0.3127 / 0.3290, 1, (1 - 0.3127 - 0.3290) / 0.3290}, much = inverse(p)(white);
  return {{p.rows[0] * much, p.rows[1] * much, p.rows[2] * much}};
}
const Matrix kSrgb = to_xyz(0.64, 0.33, 0.30, 0.60, 0.15, 0.06), kRec2020 = to_xyz(0.708, 0.292, 0.170, 0.797, 0.131, 0.046);
/// `film-2` on an ordinary screen, as C4's page "The look `film`, version 2" of 2026-12-25 writes it down.
double ease(double x) {
  const double u = std::clamp(x, 0.0, 1.0);
  return u * u * (3 - 2 * u);
}
/// AgX's curve for one channel, from light to light: `start` stops below which nothing is told apart, and the power that is laid on.
struct Curve {
  double start, power;
  double low(double x) const {
    const double t = std::clamp((std::log2(x) + start) / 16.499999, 0.0, 1.0);
    double p = 0;
    for (const double c : {-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857}) p = p * t + c;
    return std::pow(std::max(p, 0.0), power);
  }
  /// How steep it is at x, both in stops.
  double steep(double x) const {
    const double t = (std::log2(x) + start) / 16.499999;
    double p = 0, d = 0;
    for (const double c : {-17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857}) d = d * t + p, p = p * t + c;
    return power * d / p / (16.499999 * std::numbers::ln2);
  }
  /// And with a brighter screen: from a middle grey on it goes on to that screen's peak.
  double operator()(double x, double peak) const {
    constexpr double grey = 0.18;
    if (peak == 1 || x <= grey) return low(x);
    const double y0 = low(grey), z = std::pow(x / grey, steep(grey) / (1 - y0 / peak));
    return peak * z / (z + peak / y0 - 1);
  }
};
constexpr Curve kFilm{12.969008, 2.64}, kSoft{12.47393, 2.2};
template <class F>
Vec each(const Vec& c, F&& f) { return {f(c.x), f(c.y), f(c.z)}; }
const Matrix kInset{{{0.856627153315983, 0.0951212405381588, 0.0482516061458583}, {0.137318972929847, 0.761241990602591, 0.101439036467562}, {0.11189821299995, 0.0767994186031903, 0.811302368396859}}};
const Matrix kSaturation{{{1.141732, -0.128736, -0.012996}, {-0.038268, 1.051264, -0.012996}, {-0.038268, -0.128736, 1.167004}}};
const Matrix kOutset{{{0.899796955911611, 0.0871996192028351, 0.013003424885555}, {0.11142098895748, 0.875575586156966, 0.0130034248855548}, {0.11142098895748, 0.0871996192028349, 0.801379391839686}}};
const Matrix kFilmInto{{{0.627403895934699, 0.3292830383778838, 0.043313065687417183}, {0.069097289358232, 0.9195403950754588, 0.011362315566309173}, {0.016391438875150224, 0.08801330787722578, 0.8955952532476239}}};
const Matrix kFilmFrom = inverse(kFilmInto), kOut = times(inverse(kOutset), kSaturation);
Vec positive(const Vec& c) { return each(c, [](double x) { return std::max(x, 0.0); }); }
Vec held(const Vec& c, double peak) { return each(c, [&](double x) { return std::clamp(x, 0.0, peak); }); }
/// `soft-1`, by C4's page "The looks `vivid` and `soft`" of 2026-12-26, of light over Rec. 2020's primaries.
Vec soft_1(const Vec& light, double peak) {
  static const Matrix out = inverse(kOutset);
  const Vec x = each(kInset(positive(light)), [&](double x) { return std::pow(kSoft(std::max(x, 1e-10), peak), 1 / 2.2); });
  return held(kFilmFrom(each(positive(out(x)), [](double x) { return std::pow(x, 2.2); })), peak);
}
const Matrix kP3Into{{{0.822461968714362, 0.177538031285638, 0}, {0.033194198850962, 0.966805801149038, 0}, {0.01708263072112, 0.072397440663963, 0.910519928614917}}};
const Matrix kP3From = inverse(kP3Into);
Vec film_2(const Vec& light, double peak, bool wide) {
  const Vec v = each(kInset(positive(light)), [&](double x) { return std::pow(kFilm(std::max(x, 1e-10), peak), 1 / 2.2); });
  const Vec f = held(kFilmFrom(each(positive(kOut(v)), [](double x) { return std::pow(x, 2.2); })), peak);
  const Vec l = kFilmFrom(light), c = positive(l);
  const double m = std::max(largest(c), 1e-10), t = std::max(kFilm(m, peak), largest(f)), e = 0.06 * std::max(m - 1, 0.0);
  const Vec q = c / m, g = (q + (Vec{1, 1, 1} - q) * (e / (1 + e))) * t, root = each(q, [](double x) { return std::sqrt(x); });
  const double all = 0.75 - 0.25 * ease(m - 1), hold = ease((t - 0.12) / 0.43) * all;
  const double r = root.x, gr = root.y, b = root.z;
  const double hue = gr > r && r > b ? 2 - (r - b) / (gr - b) : (gr - b) / std::max(r - b, 1e-9);
  const double skin = ease((hue - 0.06) / 0.30) * ease((1.3 - hue) / 0.8) * ease(b / 0.2);
  const Vec kept = f + (g - f) * (hold * (1 - skin));
  const double past = std::max(-std::min({l.x, l.y, l.z}), 0.0) / m;
  if (!wide || !(past > 0)) return kept;
  return kept + (kP3From(positive(kP3Into(l))) / m - q) * (all * past / (past + 0.05) * t / (1 + e));
}
const Matrix kInto = times(inverse(kRec2020), kSrgb), kFrom = times(inverse(kSrgb), kRec2020);
}  // namespace

Vec to_rec2020(const Vec& c) { return kInto(c); }
Vec from_rec2020(const Vec& c) { return kFrom(c); }
double luminance(const Vec& c, Primaries p) { return p == Primaries::Srgb ? luminance(c) : dot(kRec2020.rows[1], c); }

Look::Look(const std::string& name, const std::string& config, Primaries of_light) : name_(name), of_light_(of_light) {
  definition_ = "light as it is";
  if (name == "vivid" || name == "soft") definition_ = name + "-1 of 2026-12-26-c4-vivid-soft.md at 1151c65010";
  if (name == "film-2") definition_ = "film-2 of 2026-12-25-c4-film-look.md at 8d51d9a321";
  if (name == "none" || name == "vivid" || name == "soft" || name == "film-2") return;
  if (name != "film") throw std::runtime_error("no look is called '" + name + "': film, film-2, vivid, soft, or none");
  const std::string view = "AgX film";
  unsetenv(OCIO::OCIO_OPTIMIZATION_FLAGS_ENVVAR);
  const auto cfg = OCIO::Config::CreateFromFile(config.c_str());
  // The view transform by itself: from scene-linear to display-linear light, both over Rec.709's primaries.
  const auto transform = cfg->getViewTransform(view.c_str());
  if (!transform) throw std::runtime_error("no view transform '" + view + "' in " + config);
  std::ifstream file(config, std::ios::binary);
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
  definition_ = view + " of " + config.substr(config.find_last_of('/') + 1) + " " + ir::blake3(bytes).hex().substr(0, 12);
  const auto made = std::make_shared<View>();
  made->cpu = cfg->getProcessor(transform->getTransform(OCIO::VIEWTRANSFORM_DIR_FROM_REFERENCE))
                   ->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32, OCIO::OPTIMIZATION_LOSSLESS);
  view_ = made;
}
Look::~Look() = default;
Look::Look(Look&&) noexcept = default;
Look::Look(const Look&) = default;
Look Look::with(double peak, double exposure, bool wide) const {
  if (peak != 1 && !has_peaks()) throw std::runtime_error("the look '" + name_ + "' for a brighter screen: no page says what it is");
  Look out(*this);
  out.peak_ = peak, out.exposure_ = exposure, out.wide_ = wide;
  return out;
}

Vec Look::operator()(const Vec& given) const {
  if (exposure_ != 1) {
    Look own(*this);
    own.exposure_ = 1;
    return own(given * exposure_) / exposure_;
  }
  const Vec& light = given;
  if (name_ == "film-2" || name_ == "soft") {
    const Vec wide = of_light_ == Primaries::Srgb ? to_rec2020(light) : light;
    return name_ == "soft" ? soft_1(wide, peak_) : film_2(wide, peak_, wide_);
  }
  const Vec c = of_light_ == Primaries::Srgb ? light : from_rec2020(light);
  if (view_) {
    float rgb[3] = {float(c.x), float(c.y), float(c.z)};
    view_->cpu->applyRGB(rgb);
    return {rgb[0], rgb[1], rgb[2]};
  }
  return name_ == "vivid" ? held(pbr_neutral(positive(c), peak_), peak_) : c;
}

Vec pbr_neutral(Vec c, double white) {
  constexpr double start = 0.8 - 0.04, desaturation = 0.15;
  const double d = white - start;
  const double x = std::min({c.x, c.y, c.z}), offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
  c = c - Vec{offset, offset, offset};
  const double peak = std::max({c.x, c.y, c.z});
  if (peak < start) return c;
  const double now = white - d * d / (peak + d - start), g = 1 - 1 / (desaturation * (peak - now) + 1);
  return c * (now / peak) * (1 - g) + Vec{now, now, now} * g;
}

}  // namespace palladion::reference::scene
