// F's input for a frame description: display lists made here, independent of
// P, with N5's rules in their place where a draw has any: each stroke's
// outline, built afresh, and every draw's last map.
#pragma once
#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "palladion/curve/stroke.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/tier0/overlay.h"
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

// A frame of solid paints as display lists: a draw's path under its map to
// pixels, its colour premultiplied by its opacity, its rule, its entity; a
// stroke as the outline that the stroker makes in pixels, within `tolerance`.
inline void tier0_lists(const scene::FrameDescription& f, int width, int height, const CpuResources& resources,
                        float tolerance, tier0::OverlayLists& out) {
  const float s = float(width) / f.view->frame_size[0];
  const curve::Affine view{s, 0, 0, -s, float(width) * .5f, float(height) * .5f};
  const auto affine = [](const scene::Affine2& m) { return curve::Affine{m[0], m[1], m[2], m[3], m[4], m[5]}; };
  constexpr curve::Cap kCaps[]{curve::Cap::Butt, curve::Cap::Round, curve::Cap::Square};         // by schema::LineCap
  constexpr curve::Join kJoins[]{curve::Join::Miter, curve::Join::Round, curve::Join::Bevel};  // by schema::LineJoin
  for (const auto& step : f.overlay) {
    auto& list = out.steps.emplace_back();
    list.width = width, list.height = height;
    if (step->base || !step->groups.empty()) throw std::invalid_argument("a list holds plain draws alone");
    for (const auto* record : step->draws) {
      const auto d = scene::composed_draw(*record, step->header);
      if (!d) continue;
      if (d->picture || d->gradient || d->blend != schema::BlendMode::Normal) throw std::invalid_argument("a list holds plain draws alone");
      const curve::Affine map = view * affine(d->transform);
      const float a = d->color[3] * d->opacity;
      tier0::Draw draw;
      draw.color = {d->color[0] * a, d->color[1] * a, d->color[2] * a, a};
      draw.entity = d->entity;
      const auto& path = out.paths.emplace_back(curve_path(local_path(d->geometry, resources)));
      draw.path = &path;
      if (d->stroke) {
        std::vector<curve::Point> pixels;
        for (const auto p : path.points()) pixels.push_back(map.apply(p));
        const curve::StrokeStyle style{d->stroke->width * s, kCaps[size_t(d->stroke->cap)], kJoins[size_t(d->stroke->join)], d->stroke->miter_limit};
        draw.path = &out.paths.emplace_back(curve::stroke_draw(path, affine(d->scene_map ? *d->scene_map : d->transform),
                                                               curve::Path::from(path.verbs(), pixels), style, tolerance));
      } else {
        draw.transform = map;
        draw.rule = d->fill_rule == schema::FillRule::EvenOdd ? tier0::FillRule::EvenOdd : tier0::FillRule::NonZero;
      }
      list.draws.push_back(draw);
    }
  }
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
        if (!far && !(map == plain_map(draw.transform))) throw std::logic_error("a fill's map is not its transform's");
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
