#include "effects.h"
#include "shaders.h"

namespace palladion::reference::scene {

int pixels_of_reach(double reach, bool in_pixels, double step) {
  const double pixels = in_pixels ? reach : reach / step;
  if (!std::isfinite(pixels)) throw Refused("an effect whose reach is no number");
  return int(std::clamp(std::ceil(pixels - 1e-4), 0.0, 16384.0));
}

EffectsAt effects_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t opens, int width, int height, int threads) {
  EffectsAt out;
  const schema::Composition& scene = *package.package()->composition();
  if (!scene.effects() || !scene.effects()->size()) return out;
  const eval::EvaluatedScene now = evaluator.evaluate(opens);
  Shaders::Kept kept;
  std::map<ir::Hash, std::shared_ptr<const Image>> images;
  Shaders shaders{*package.package(), now.nodes, now.nodes, package, kept, images, out.shaders, threads};
  struct One {
    std::shared_ptr<const Code> code;
    Code::Values values;
    std::uint32_t seed;
    int reach;
  };
  std::vector<One> all;
  const double units = scene.frame_size()->y();
  for (const std::uint32_t node : *scene.effects()) {
    if (now.nodes[node][PropertyId::Visible][0] == 0) continue;
    const schema::Shader& s = shaders.shader(node);
    if (s.point() != schema::ShaderPoint::FrameEffect && s.point() != schema::ShaderPoint::FrameFilter) throw Refused("an effect on the whole frame by a shader of another kind");
    const int reach = shaders.built(s).passes() || s.point() == schema::ShaderPoint::FrameEffect ? 0 : pixels_of_reach(now.nodes[node][PropertyId::ShaderReach][0], s.reach_unit() == schema::ReachUnit::Pixel, units / height);
    shaders.code(node);
    all.push_back({kept.codes.at({s.source()->index(), s.type_name()->str()}), shaders.values(node), shaders.seed(s), reach});
    out.names.push_back(s.type_name()->str());
  }
  if (all.empty()) return out;
  out.made = [all = std::move(all), width, height, units, threads](const std::vector<float>& light) {
    Pixels frame{.width = std::uint32_t(width), .height = std::uint32_t(height), .rgba = {}};
    if (light.size() != std::size_t(width) * std::size_t(height) * 3) throw std::runtime_error("an effect on a frame of another size than it was read for");
    for (std::size_t i = 0; i < light.size(); i += 3) frame.rgba.insert(frame.rgba.end(), {light[i], light[i + 1], light[i + 2], 1.0f});
    for (const One& one : all) frame = one.code->over(one.values, one.seed, frame, units, one.reach, threads);
    std::vector<float> made;
    made.reserve(light.size());
    for (std::size_t i = 0; i < frame.rgba.size(); i += 4) made.insert(made.end(), {frame.rgba[i], frame.rgba[i + 1], frame.rgba[i + 2]});
    return made;
  };
  return out;
}

}  // namespace palladion::reference::scene
