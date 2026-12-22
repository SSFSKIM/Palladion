#include "palladion/eval/color_range.h"

#include <algorithm>
#include <cmath>

#include "palladion/eval/scene.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

constexpr std::uint32_t kGrid = 33;
constexpr std::int64_t kInstants = 61;

std::pair<double, double> percentiles(std::vector<double>& values) {
  if (values.empty()) return {0, 0};
  const auto at = [&](double share) {
    const auto k = std::ptrdiff_t(std::llround(share * double(values.size() - 1)));
    std::nth_element(values.begin(), values.begin() + k, values.end());
    return values[std::size_t(k)];
  };
  const double low = at(.02);
  return {low, at(.98)};
}

}  // namespace

std::vector<std::uint32_t> plan_color_ranges(const schema::ScenePackage& package) {
  std::vector<std::uint32_t> out;
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i)
    if (const auto* s = nodes->Get(i)->kind_as_Surface(); s && s->color_by() && s->color_by()->automatic()) out.push_back(i);
  return out;
}

std::optional<std::vector<ColorRangeBaked>> bake_color_ranges(const ir::Container& package,
                                                              const std::vector<std::uint32_t>& nodes,
                                                              ir::Diagnostics& diagnostics) {
  const auto evaluator = SceneEvaluator::create(package, diagnostics);
  if (!evaluator) return std::nullopt;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  const std::int64_t frames = std::max<std::int64_t>(evaluator->duration(), 1), count = std::min(frames, kInstants);
  std::vector<std::vector<double>> shown(nodes.size()), hidden(nodes.size());

  const auto sample = [&](const NodePrep& p, const EvaluatedScene& scene, std::vector<double>& into) {
    const std::size_t component = std::size_t(p.color_by->value);
    const KernelInfo& k = p.kernel;
    const std::uint32_t nu = std::min(k.u_samples, kGrid), nv = std::min(k.v_samples, kGrid);
    for (std::uint32_t y = 0; y < nv; ++y)
      for (std::uint32_t x = 0; x < nu; ++x) {
        const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / (nu - 1),
                              k.domain[2] + (k.domain[3] - k.domain[2]) * y / (nv - 1)};
        double xyz[3];
        p.surface->evaluate(Point{FrameGrid::seconds(scene.time), uv, scene.reads}, std::span<double>(xyz, 3));
        if (std::isfinite(xyz[component])) into.push_back(xyz[component]);
      }
  };
  const bool moving = std::any_of(nodes.begin(), nodes.end(), [&](std::uint32_t i) { return e.nodes[i].surface_varies; });
  for (std::int64_t n = 0; n < (moving ? count : 1); ++n) {
    const std::int64_t frame = count > 1 ? n * (frames - 1) / (count - 1) : 0;
    const EvaluatedScene scene = evaluator->evaluate(evaluator->grid().frame_start(frame));
    for (std::size_t j = 0; j < nodes.size(); ++j) {
      const NodePrep& p = e.nodes[nodes[j]];
      if (!p.surface || (n && !p.surface_varies)) continue;
      const EvaluatedNode& at = scene.nodes[nodes[j]];
      sample(p, scene, at.visible && at.opacity > 0 ? shown[j] : hidden[j]);
    }
  }

  std::vector<ColorRangeBaked> out;
  for (std::size_t j = 0; j < nodes.size(); ++j) {
    const NodePrep& p = e.nodes[nodes[j]];
    std::vector<double>& values = shown[j].empty() ? hidden[j] : shown[j];
    if (!p.surface) {
      const auto* source = package.package()->composition()->nodes()->Get(nodes[j])->kind_as_Surface()->source_as_MeshResource();
      const auto* mesh = flatbuffers::GetRoot<schema::MeshData>(package.resource(source->data()->index()).data());
      for (std::uint32_t k = std::uint32_t(p.color_by->value); mesh->positions() && k < mesh->positions()->size(); k += 3)
        values.push_back(mesh->positions()->Get(k));
    }
    const auto [low, high] = percentiles(values);
    out.push_back({nodes[j], low, high});
  }
  return out;
}

}  // namespace palladion::eval
