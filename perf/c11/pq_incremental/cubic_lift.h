// Test fixture for cubic.tsv, not a general PDL importer. These are eight
// consecutive recorded frames, deliberately used as one artificial exposure.
#pragma once
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/scene/description.h"

namespace palladion::pq {

inline std::shared_ptr<const scene::FrameDescription> math_group(const perf::pdl::File& f, std::uint32_t first) {
  if (first % 8 || first > 112 || f.frame_count != 120 || f.width != 1920 || f.height != 1080 ||
      f.draws.size() != 2337 || f.paths.size() != 2337 || f.n_groups != 196 || f.layers)
    throw std::invalid_argument("expected a W-math group starting at 0,8,...,112");

  scene::DescriptionBuilder builder;
  scene::View view;
  view.frame_size = {1920, 1080};
  view.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  builder.view(view);
  std::vector<std::shared_ptr<const scene::Path32>> paths(f.paths.size());
  for (auto frame = first; frame < first + 8; ++frame) {
    std::vector<scene::Draw2> draws;
    for (const auto& d : f.draws) {
      const auto& g = f.groups.at(frame * f.n_groups + d.group);
      const auto& color = f.solid.at(d.paint);
      if (d.local != curve::Affine{} || g.m != curve::Affine{} || d.opacity != 1 || color[3] != 255 ||
          (g.opacity != 0 && g.opacity != 1) || d.rule != render::tier0::FillRule::NonZero)
        throw std::invalid_argument("not the identity-placement W-math capture");
      if (g.opacity == 0) continue;
      auto& path = paths.at(d.path);
      if (!path) {
        const auto& src = f.paths.at(d.path);
        std::vector<std::uint8_t> verbs;
        std::vector<scene::Vec2> points;
        verbs.reserve(src.verbs().size());
        points.reserve(src.points().size());
        for (auto v : src.verbs()) verbs.push_back(static_cast<std::uint8_t>(v));
        for (auto p : src.points()) points.push_back({p.x, p.y});
        path = scene::make_path32(std::move(verbs), std::move(points));
      }
      scene::Draw2 draw;
      draw.geometry = scene::GeometryRef::generated(path);
      draw.transform = {1, 0, 0, -1, -960, 540};
      draw.color = {color[0] / 255.f, color[1] / 255.f, color[2] / 255.f, 1};
      draw.opacity = 1;
      draw.entity = d.node + 1;
      draws.push_back(std::move(draw));
    }
    builder.overlay_step(std::move(draws));
  }
  return builder.finish();
}

}  // namespace palladion::pq
