// F's input for a frame description: overlay_lists' display lists, reached
// through the snapshot and so independent of P, with N5's rules in place of
// the renderer's own: each stroke's outline, built afresh, and every draw's
// last map.
#pragma once
#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d::testing {

inline curve::Path curve_path(const scene::Path32& p) {
  std::vector<curve::Verb> verbs;
  std::vector<curve::Point> points;
  for (auto v : p.verbs) verbs.push_back(curve::Verb(v));
  for (auto q : p.points) points.push_back({q[0], q[1]});
  return curve::Path::from(verbs, points);
}

inline scene::Path32 local_path(const scene::GeometryRef& g, const CpuResources& resources) {
  if (g.path) return *g.path;
  const auto* d = flatbuffers::GetRoot<schema::PathData>(resources(g.hash).data());
  scene::Path32 out;
  if (!d->verbs() || !d->points()) return out;
  out.verbs.assign(d->verbs()->begin(), d->verbs()->end());
  for (uint32_t i = 0; i + 1 < d->points()->size(); i += 2)
    out.points.push_back({float(d->points()->Get(i)), float(d->points()->Get(i + 1))});
  return out;
}

// Today's renderer.
inline void tier0_lists(const scene::FrameDescription& f, int width, int height, const CpuResources& resources,
                        float tolerance, tier0::OverlayLists& out) {
  const auto bytes = scene::to_snapshot(f);
  tier0::overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), width, height,
                       [&](const schema::Hash256& h) {
                         ir::Hash hash;
                         std::copy_n(h.bytes()->data(), hash.bytes.size(), hash.bytes.data());
                         return resources(hash);
                       }, tolerance, out);
}

// N5's rules in its place; `maps` is per step. Returns the outlines' points.
inline size_t n5_lists(const scene::FrameDescription& f, int width, int height, const CpuResources& resources,
                       float tolerance, tier0::OverlayLists& lists, std::vector<std::vector<LastMap>>& maps) {
  StrokePlan plan;
  const float px = float(width) / f.view->frame_size[0];
  size_t points = 0;
  maps.assign(f.overlay.size(), {});
  for (size_t s = 0; s < f.overlay.size(); ++s) {
    const auto& step = *f.overlay[s];
    auto& draws = lists.steps.at(s).draws;
    size_t i = 0;
    for (const auto* d : step.draws) {
      if (!scene::composed_shows(*d, step.header)) continue;
      auto& draw = draws.at(i++);
      if (!d->stroke) {
        const auto map = maps[s].emplace_back(fill_map(*d, step.header, px, width, height));
        const bool far = std::max(std::fabs(draw.transform.e), std::fabs(draw.transform.f)) > 4096;
        if (!far && !(map == plain_map(draw.transform))) throw std::logic_error("a fill's map is not the renderer's");
        continue;
      }
      const auto path = local_path(d->geometry, resources);
      plan_stroke(*d, step.header, path, px, width, height, tolerance, plan);
      lists.paths.push_back(curve_path(build_outline(plan.key, path)));
      points += lists.paths.back().points().size();
      draw.path = &lists.paths.back();
      maps[s].push_back(plan.to_px);
    }
    if (i != draws.size()) throw std::logic_error("the display list has other draws than the description");
  }
  return points;
}

}  // namespace palladion::render::coverage2d::testing
