#include "palladion/eval/color_range.h"

#include <algorithm>
#include <cmath>

#include "palladion/eval/scene.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

constexpr std::uint32_t kGrid = 33;
constexpr std::int64_t kInstants = 61;

constexpr double kTail = .03;  // of the surface's area, at either end

struct Sample {
  double value, area;
};

/// The values below and above which kTail of the area lies.
std::pair<double, double> ends(std::vector<Sample>& samples) {
  double total = 0;
  for (const Sample& s : samples) total += s.area;
  if (!(total > 0) || !std::isfinite(total)) {
    for (Sample& s : samples) s.area = 1;
    total = double(samples.size());
  }
  if (samples.empty()) return {0, 0};
  std::sort(samples.begin(), samples.end(), [](const Sample& a, const Sample& b) { return a.value < b.value; });
  const auto beyond = [&](auto from, auto to) {
    double sum = 0;
    for (; from != to; ++from)
      if ((sum += from->area) >= kTail * total) return from->value;
    return samples.back().value;
  };
  return {beyond(samples.begin(), samples.end()), beyond(samples.rbegin(), samples.rend())};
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
  std::vector<std::vector<Sample>> shown(nodes.size()), hidden(nodes.size());

  const auto sample = [&](const NodePrep& p, const EvaluatedScene& scene, std::vector<Sample>& into) {
    const std::size_t component = std::size_t(p.color_by->value);
    const KernelInfo& k = p.kernel;
    const std::uint32_t nu = std::min(k.u_samples, kGrid), nv = std::min(k.v_samples, kGrid);
    for (std::uint32_t y = 0; y < nv; ++y)
      for (std::uint32_t x = 0; x < nu; ++x) {
        const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / (nu - 1),
                              k.domain[2] + (k.domain[3] - k.domain[2]) * y / (nv - 1)};
        Dual p3[3];
        p.surface->evaluate(Point{FrameGrid::seconds(scene.time), uv, scene.reads}, std::span<Dual>(p3, 3));
        const auto cross = [&](int a, int b) { return p3[a].d[0] * p3[b].d[1] - p3[b].d[0] * p3[a].d[1]; };
        const double area = std::hypot(cross(1, 2), cross(2, 0), cross(0, 1));
        if (std::isfinite(p3[component].v)) into.push_back({p3[component].v, std::isfinite(area) ? area : 0});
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
    std::vector<Sample>& values = shown[j].empty() ? hidden[j] : shown[j];
    if (!p.surface) {
      const auto* source = package.package()->composition()->nodes()->Get(nodes[j])->kind_as_Surface()->source_as_MeshResource();
      const auto* mesh = flatbuffers::GetRoot<schema::MeshData>(package.resource(source->data()->index()).data());
      for (std::uint32_t k = std::uint32_t(p.color_by->value); mesh->positions() && k < mesh->positions()->size(); k += 3)
        values.push_back({mesh->positions()->Get(k), 1});
    }
    const auto [low, high] = ends(values);
    out.push_back({nodes[j], low, high});
  }
  return out;
}

}  // namespace palladion::eval
