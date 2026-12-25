#include "look.h"

#include <OpenColorIO/OpenColorIO.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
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
const Matrix kInto = times(inverse(kRec2020), kSrgb), kFrom = times(inverse(kSrgb), kRec2020);
}  // namespace

Vec to_rec2020(const Vec& c) { return kInto(c); }
Vec from_rec2020(const Vec& c) { return kFrom(c); }
double luminance(const Vec& c, Primaries p) { return p == Primaries::Srgb ? luminance(c) : dot(kRec2020.rows[1], c); }

Look::Look(const std::string& name, const std::string& config, Primaries of_light) : name_(name), of_light_(of_light) {
  definition_ = name == "vivid" ? "Khronos PBR Neutral" : "light as it is";
  if (name == "none" || name == "vivid") return;
  const char* view = name == "film" ? "AgX film" : name == "soft" ? "AgX" : nullptr;
  if (!view) throw std::runtime_error("no look is called '" + name + "': film, vivid, soft, or none");
  unsetenv(OCIO::OCIO_OPTIMIZATION_FLAGS_ENVVAR);
  const auto cfg = OCIO::Config::CreateFromFile(config.c_str());
  // The view transform by itself: from scene-linear to display-linear light, both over Rec.709's primaries.
  const auto transform = cfg->getViewTransform(view);
  if (!transform) throw std::runtime_error("no view transform '" + std::string(view) + "' in " + config);
  std::ifstream file(config, std::ios::binary);
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
  definition_ = std::string(view) + " of " + config.substr(config.find_last_of('/') + 1) + " " + ir::blake3(bytes).hex().substr(0, 12);
  view_ = std::make_unique<View>();
  view_->cpu = cfg->getProcessor(transform->getTransform(OCIO::VIEWTRANSFORM_DIR_FROM_REFERENCE))
                   ->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32, OCIO::OPTIMIZATION_LOSSLESS);
}
Look::~Look() = default;
Look::Look(Look&&) noexcept = default;

Vec Look::operator()(const Vec& light) const {
  const Vec c = of_light_ == Primaries::Srgb ? light : from_rec2020(light);
  if (view_) {
    float rgb[3] = {float(c.x), float(c.y), float(c.z)};
    view_->cpu->applyRGB(rgb);
    return {rgb[0], rgb[1], rgb[2]};
  }
  return name_ == "vivid" ? pbr_neutral(c) : c;
}

Vec pbr_neutral(Vec c) {
  constexpr double start = 0.8 - 0.04, desaturation = 0.15, d = 1 - start;
  const double x = std::min({c.x, c.y, c.z}), offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
  c = c - Vec{offset, offset, offset};
  const double peak = std::max({c.x, c.y, c.z});
  if (peak < start) return c;
  const double now = 1 - d * d / (peak + d - start), g = 1 - 1 / (desaturation * (peak - now) + 1);
  return c * (now / peak) * (1 - g) + Vec{now, now, now} * g;
}

}  // namespace palladion::reference::scene
