#include "palladion/eval/color_range.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

constexpr std::uint32_t kGrid = 33;
constexpr std::int64_t kInstants = 31;  // of one surface, whatever else the scene holds: a frame's own package holds less
constexpr std::int64_t kCuts = 61;      // of the scene, where what shows a surface moves or is a formula

constexpr double kTail = .03;  // of the surface's area, at either end

/// Of the surface's size: a range no wider is what rounding left of one number, in 64 bits here and in 32 on a GPU.
constexpr double kResidue = 8 * 0x1p-23;

struct Sample {
  double value, area;
};

/// The values below and above which kTail of the area lies; the least and the greatest where one value has all but
/// that, so that what rises from a flat sheet has a colour of its own.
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
  const std::pair<double, double> cut{beyond(samples.begin(), samples.end()), beyond(samples.rbegin(), samples.rend())};
  return cut.first < cut.second ? cut : std::pair{samples.front().value, samples.back().value};
}

using Frames = std::vector<std::pair<std::int64_t, std::int64_t>>;  // [first, end) each, ascending

/// The stretches of the scene's frames over each of which node `i` is shown throughout or not at all, as far as the clips
/// on what shows it and its ancestors say. Where a value there moves, or is a formula, it is looked at on an even grid.
Frames stretches(const SceneEvaluator::Impl& e, const FrameGrid& grid, std::int32_t i, std::int64_t frames) {
  std::vector<std::int64_t> cuts{0, frames};
  const auto finer = [&](std::int64_t from, std::int64_t until) {
    for (std::int64_t n = 1; n < kCuts; ++n)
      if (const std::int64_t at = n * frames / kCuts; at > from && at < until) cuts.push_back(at);
  };
  // The clips of a node with time of its own are not at the scene's instants.
  if (!e.domains.empty() && e.domain_of[std::size_t(i)] != 0) finer(0, frames);
  while (!e.domains.empty() && e.domain_of[std::size_t(i)] != 0) i = e.nodes[std::size_t(e.domains[e.domain_of[std::size_t(i)]].node)].parent;
  for (; i >= 0; i = e.nodes[std::size_t(i)].parent)
    for (const auto property : {schema::PropertyId::Visible, schema::PropertyId::Opacity}) {
      const NodePrep& p = e.nodes[std::size_t(i)];
      if (p.base[std::size_t(property)].program) finer(0, frames);
      const std::int32_t track = p.track[std::size_t(property)];
      if (track < 0) continue;
      const auto& plan = e.static_plan.tracks[std::size_t(track)];
      for (const std::int64_t t : plan.bounds) cuts.push_back(std::clamp<std::int64_t>(grid.frames_ceil(t), 0, frames));
      for (const auto& [from, until] : plan.moving) finer(grid.frame_at(from), grid.frame_at(until));
    }
  std::sort(cuts.begin(), cuts.end());
  cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
  Frames out;
  for (std::size_t n = 0; n + 1 < cuts.size(); ++n) out.push_back({cuts[n], cuts[n + 1]});
  return out;
}

/// `count` frames spread evenly over those of `shown`, the first and the last among them.
std::vector<std::int64_t> spread(const Frames& shown, std::int64_t count) {
  std::int64_t total = 0;
  for (const auto& [from, until] : shown) total += until - from;
  count = std::min(count, total);
  std::vector<std::int64_t> out;
  std::size_t in = 0;
  std::int64_t before = 0;  // the frames of the stretches before `in`
  for (std::int64_t n = 0; n < count; ++n) {
    const std::int64_t at = count > 1 ? n * (total - 1) / (count - 1) : 0;
    while (at - before >= shown[in].second - shown[in].first) before += shown[in].second - shown[in].first, ++in;
    out.push_back(shown[in].first + at - before);
  }
  return out;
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
  const std::int64_t frames = std::max<std::int64_t>(evaluator->duration(), 1);
  std::vector<std::array<std::vector<Sample>, 4>> samples(nodes.size());  // of each coordinate, and of its own number

  const auto sample = [&](std::uint32_t node, const EvaluatedScene& scene, std::array<std::vector<Sample>, 4>& into) {
    const NodePrep& p = e.nodes[node];
    const KernelInfo& k = p.kernel;
    const auto [time, reads] = e.taken_by(node, scene);
    const std::uint32_t nu = std::min(k.u_samples, kGrid), nv = std::min(k.v_samples, kGrid);
    for (std::uint32_t y = 0; y < nv; ++y)
      for (std::uint32_t x = 0; x < nu; ++x) {
        const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / (nu - 1),
                              k.domain[2] + (k.domain[3] - k.domain[2]) * y / (nv - 1)};
        Dual p3[3];
        p.surface->evaluate(Point{FrameGrid::seconds(time), uv, reads}, std::span<Dual>(p3, 3));
        const auto cross = [&](int a, int b) { return p3[a].d[0] * p3[b].d[1] - p3[b].d[0] * p3[a].d[1]; };
        const double area = std::hypot(cross(1, 2), cross(2, 0), cross(0, 1));
        for (std::size_t c = 0; c < 3; ++c)
          if (std::isfinite(p3[c].v)) into[c].push_back({p3[c].v, std::isfinite(area) ? area : 0});
        if (!p.color_by->formula) continue;
        Dual number;
        p.color_by->formula->evaluate(Point{FrameGrid::seconds(time), uv, reads}, std::span<Dual>(&number, 1));
        if (std::isfinite(number.v)) into[3].push_back({number.v, std::isfinite(area) ? area : 0});
      }
  };
  // Each frame is evaluated once for all the surfaces that look at it.
  using Looks = std::map<std::int64_t, std::vector<std::size_t>>;
  const auto look = [&](const Looks& at, const auto& each) {
    for (const auto& [frame, of] : at) {
      const EvaluatedScene scene = evaluator->evaluate(evaluator->grid().frame_start(frame));
      for (const std::size_t j : of) each(j, frame, scene);
    }
  };
  std::vector<Frames> shown(nodes.size());
  Looks probes, instants;
  for (std::size_t j = 0; j < nodes.size(); ++j) {
    const NodePrep& p = e.nodes[nodes[j]];
    if (p.surface && !p.surface_varies) instants[0].push_back(j);
    if (!p.surface || !p.surface_varies) continue;
    shown[j] = stretches(e, evaluator->grid(), std::int32_t(nodes[j]), frames);
    for (const auto& [from, until] : shown[j]) probes[from + (until - from) / 2].push_back(j);
  }
  std::vector<Frames> seen(nodes.size());
  look(probes, [&](std::size_t j, std::int64_t frame, const EvaluatedScene& scene) {
    const EvaluatedNode& at = scene.nodes[nodes[j]];
    if (!at.visible || !(at.opacity > 0)) return;
    seen[j].push_back(*std::ranges::find_if(shown[j], [&](const auto& s) { return frame >= s.first && frame < s.second; }));
  });
  for (std::size_t j = 0; j < nodes.size(); ++j)
    if (!shown[j].empty())
      for (const std::int64_t frame : spread(seen[j].empty() ? shown[j] : seen[j], kInstants))
        instants[frame].push_back(j);
  look(instants, [&](std::size_t j, std::int64_t, const EvaluatedScene& scene) { sample(nodes[j], scene, samples[j]); });

  std::vector<ColorRangeBaked> out;
  for (std::size_t j = 0; j < nodes.size(); ++j) {
    const NodePrep& p = e.nodes[nodes[j]];
    if (!p.surface) {
      const auto* source = package.package()->composition()->nodes()->Get(nodes[j])->kind_as_Surface()->source_as_MeshResource();
      const auto* mesh = flatbuffers::GetRoot<schema::MeshData>(package.resource(source->data()->index()).data());
      for (std::uint32_t k = 0; mesh->positions() && k < mesh->positions()->size(); ++k)
        samples[j][k % 3].push_back({mesh->positions()->Get(k), 1});
      for (std::uint32_t k = 0; mesh->values() && k < mesh->values()->size(); ++k) samples[j][3].push_back({mesh->values()->Get(k), 1});
    }
    // A coordinate's rounding is of the surface's size, and that of its own number of the number's.
    std::array<std::pair<double, double>, 4> each;
    const std::size_t of = std::min<std::size_t>(std::size_t(p.color_by->value), 3);
    double size = 0;
    for (std::size_t c = of < 3 ? 0 : 3; c < (of < 3 ? 3 : 4); ++c) {
      each[c] = ends(samples[j][c]);
      size = std::max({size, std::fabs(each[c].first), std::fabs(each[c].second)});
    }
    auto [low, high] = each[of];
    if (!(high - low > kResidue * size)) low = high = low + (high - low) / 2;
    out.push_back({nodes[j], low, high});
  }
  return out;
}

std::optional<std::array<double, 6>> surface_extent(const ir::Container& package, const SceneEvaluator& scene, std::uint32_t node) {
  constexpr double kFar = std::numeric_limits<double>::infinity();
  std::array<double, 6> out{kFar, kFar, kFar, -kFar, -kFar, -kFar};
  const auto take = [&](std::size_t axis, double at) {
    if (std::isfinite(at)) out[axis] = std::min(out[axis], at), out[3 + axis] = std::max(out[3 + axis], at);
  };
  const SceneEvaluator::Impl& e = impl_of(scene);
  const NodePrep& p = e.nodes[node];
  if (p.surface) {
    const KernelInfo& k = p.kernel;
    const std::uint32_t nu = std::min(k.u_samples, kGrid), nv = std::min(k.v_samples, kGrid);
    const std::int64_t frames = std::max<std::int64_t>(scene.duration(), 1), looks = p.surface_varies ? std::min<std::int64_t>(frames, 9) : 1;
    for (std::int64_t n = 0; n < looks; ++n) {
      const EvaluatedScene now = scene.evaluate(scene.grid().frame_start(looks > 1 ? n * (frames - 1) / (looks - 1) : 0));
      const auto [time, reads] = e.taken_by(node, now);
      for (std::uint32_t y = 0; y < nv; ++y)
        for (std::uint32_t x = 0; x < nu; ++x) {
          const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / std::max(nu - 1, 1u), k.domain[2] + (k.domain[3] - k.domain[2]) * y / std::max(nv - 1, 1u)};
          Dual at[3];
          p.surface->evaluate(Point{FrameGrid::seconds(time), uv, reads}, std::span<Dual>(at, 3));
          for (std::size_t c = 0; c < 3; ++c) take(c, at[c].v);
        }
    }
  } else if (const auto* s = package.package()->composition()->nodes()->Get(node)->kind_as_Surface(); s && s->source_as_MeshResource()) {
    const auto* at = flatbuffers::GetRoot<schema::MeshData>(package.resource(s->source_as_MeshResource()->data()->index()).data())->positions();
    for (std::uint32_t k = 0; at && k < at->size(); ++k) take(k % 3, at->Get(k));
  }
  for (std::size_t c = 0; c < 3; ++c)
    if (!(out[c] <= out[3 + c])) return std::nullopt;
  return out;
}

std::vector<std::array<double, 12>> at_rest_in(const SceneEvaluator& scene, std::uint32_t node) {
  constexpr std::size_t kSize = std::size_t(schema::PropertyId::RestSize);
  const SceneEvaluator::Impl& e = impl_of(scene);
  const NodePrep& p = e.nodes[node];
  const ValueSource& base = p.base[kSize];
  if (p.track[kSize] < 0 && !base.program) return {at_rest_of(p.at_rest, base.values[0], base.values[1], base.values[2])};
  std::vector<std::array<double, 12>> out;
  const std::int64_t frames = std::max<std::int64_t>(scene.duration(), 1), looks = std::min<std::int64_t>(frames, 9);
  for (std::int64_t n = 0; n < looks; ++n) {
    const EvaluatedScene now = scene.evaluate(scene.grid().frame_start(looks > 1 ? n * (frames - 1) / (looks - 1) : 0));
    const auto& size = now.nodes[node][schema::PropertyId::RestSize];
    if (std::isfinite(size[0] + size[1] + size[2])) out.push_back(at_rest_of(p.at_rest, size[0], size[1], size[2]));
  }
  return out;
}

}  // namespace palladion::eval
