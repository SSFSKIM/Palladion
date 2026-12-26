#include "palladion/eval/body_places.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include "palladion/eval/depth.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

using Point3 = BodyDepth::Point;

/// The same numbers from 0 to 1 at every build.
struct Random {
  const auto on_skin = [&] {
    const auto& [a, b, c] = all[std::min<std::size_t>(std::size_t(std::ranges::upper_bound(until, unit() * area) - until.begin()), all.size() - 1)];
    const double x = std::sqrt(unit()), y = unit();
    Point3 o;
    for (std::size_t k = 0; k < 3; ++k) o[k] = a[k] * (1 - x) + b[k] * (x * (1 - y)) + c[k] * (x * y);
    return o;
  };
  const auto take = [&](const Point3& p, double depth) { out.push_back({{float(p[0]), float(p[1]), float(p[2])}, float(depth)}); };
  if (inside) {
    // Between two places of the skin much lies within; next to one of them, near the skin.
    const BodyDepth body(all);
    static constexpr double kWay[] = {0.5, 0.002, 0.3, 0.05};
    for (std::size_t k = 0; out.size() < count && k < 8 * count; ++k) {
      const Point3 a = on_skin(), b = on_skin();
      Point3 at;
      for (std::size_t c = 0; c < 3; ++c) at[c] = a[c] + (b[c] - a[c]) * kWay[k % 4];
      if (const double depth = body.at(at); depth > 0) take(at, depth);
    }
    return out;
  }
  while (out.size() < count) take(on_skin(), 0);
  return out;
}

bool body_varies(const SceneEvaluator& scene, std::uint32_t first) {
  constexpr std::size_t kSize = std::size_t(schema::PropertyId::RestSize);
  const SceneEvaluator::Impl& e = impl_of(scene);
  return std::ranges::any_of(bounding(e, first), [&](std::uint32_t i) { return e.nodes[i].surface_varies || e.nodes[i].track[kSize] >= 0 || e.nodes[i].base[kSize].program; });
}

}  // namespace palladion::eval
