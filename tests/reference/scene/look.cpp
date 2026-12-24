#include "look.h"

#include <OpenColorIO/OpenColorIO.h>

#include <cstdlib>
#include <stdexcept>

namespace OCIO = OCIO_NAMESPACE;

namespace palladion::reference::scene {

struct Look::View {
  OCIO::ConstCPUProcessorRcPtr cpu;
};

Look::Look(const std::string& name, const std::string& config) : name_(name) {
  if (name == "none" || name == "vivid") return;
  const char* view = name == "film" ? "AgX film" : name == "soft" ? "AgX" : nullptr;
  if (!view) throw std::runtime_error("no look is called '" + name + "': film, vivid, soft, or none");
  unsetenv(OCIO::OCIO_OPTIMIZATION_FLAGS_ENVVAR);
  const auto cfg = OCIO::Config::CreateFromFile(config.c_str());
  // The view transform by itself: from scene-linear to display-linear light, both over Rec.709's primaries.
  const auto transform = cfg->getViewTransform(view);
  if (!transform) throw std::runtime_error("no view transform '" + std::string(view) + "' in " + config);
  view_ = std::make_unique<View>();
  view_->cpu = cfg->getProcessor(transform->getTransform(OCIO::VIEWTRANSFORM_DIR_FROM_REFERENCE))
                   ->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32, OCIO::OPTIMIZATION_LOSSLESS);
}
Look::~Look() = default;
Look::Look(Look&&) noexcept = default;

Vec Look::operator()(const Vec& c) const {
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
