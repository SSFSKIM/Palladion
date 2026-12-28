// F's input for a frame description: display lists made here, independent of
// P, with N5's rules in their place where a draw has any: each stroke's
// outline, built afresh, and every draw's last map.
#pragma once
#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <bit>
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

// The end of chord j of n of a curve's side at distance r on its left. This is X1's own copy of what stroke_sides.h says
// for the executors, the same operations in the same order, a coordinate at a time.
// `leg`: from one control point to the next; `on`: where the curve starts.
struct SideCurve {
  curve::Point on;
  std::array<curve::Point, 3> leg;
};
inline curve::Point chord_of_side(const SideCurve& q, float r, uint32_t n, uint32_t j) {
  const auto over_root = [](float x) {
    float y = std::bit_cast<float>(0x5f375a86u - std::bit_cast<uint32_t>(x) / 2);
    for (int i = 0; i < 3; ++i) {
      const float hyy = (.5f * x * y) * y;
      y = y * (1.5f - hyy);
    }
    return y;
  };
  const float k = float(n), t = float(j) * over_root(k * k);
  struct Of { float at, once, twice; };  // the curve, a third of its derivative, and a third of its second
  const auto of = [&](float p0, float c, float h, float g) {
    const float e = h - c, a = (g - h) - e, b = e + e;
    return Of{p0 + ((a * t + 1.5f * b) * t + 3.f * c) * t, (a * t + b) * t + c, (a + a) * t + b};
  };
  const Of x = of(q.on.x, q.leg[0].x, q.leg[1].x, q.leg[2].x), y = of(q.on.y, q.leg[0].y, q.leg[1].y, q.leg[2].y);
  const float o = over_root(x.once * x.once + y.once * y.once), ux = x.once * o, uy = y.once * o;
  const float turns = (ux * y.twice - uy * x.twice) * o, goes = 3.f * (ux * x.once + uy * y.once);
  const float m = n < 4 ? (8.f * k) * k : (12.f * k) * (k - 1.f);
  const float off = r - std::clamp((turns * (goes - r * turns)) * over_root(m * m), -1.f, 1.f);
  return {x.at - uy * off, y.at + ux * off};
}
// Part `index` of 2^depth equal ones of it.
inline SideCurve part_of(const SideCurve& q, uint32_t depth, uint32_t index) {
  if (depth == 0) return q;
  const float w = std::ldexp(1.f, -int(depth)), s = float(index) * w, t = float(index + 1) * w;
  const auto each = [&](float at, float c, float h, float g) {
    const float e = h - c, a = (g - h) - e, b = e + e;
    const auto leg = [&](float from, float to) {
      const float u = c + (h - c) * from, v = h + (g - h) * from;
      return w * (u + (v - u) * to);
    };
    return std::array{at + ((a * s + 1.5f * b) * s + 3.f * c) * s, leg(s, s), leg(s, t), leg(t, t)};
  };
  const auto x = each(q.on.x, q.leg[0].x, q.leg[1].x, q.leg[2].x), y = each(q.on.y, q.leg[0].y, q.leg[1].y, q.leg[2].y);
  return {{x[0], y[0]}, {{{x[1], y[1]}, {x[2], y[2]}, {x[3], y[3]}}}};
}
// A stroke's outline in px, every side cut into its chords; but one that lies beyond an edge of a frame of width by height
// (0: none), with its padding, is one chord.
inline curve::Path cut_sides(const Outline& from, const LastMap& m, int width = 0, int height = 0) {
  const float right = float((width + 63) / 64 * 64 + 1), bottom = float((height + 3) / 4 * 4 + 1);
  const float s = m.a * m.a + m.b * m.b, h = .5f * s;
  float o = std::bit_cast<float>(0x5f375a86u - std::bit_cast<uint32_t>(s) / 2);
  for (int i = 0; i < 3; ++i) o = o * (1.5f - (h * o) * o);
  const float r = from.half * (s * o);
  std::vector<curve::Verb> verbs;
  std::vector<curve::Point> points;
  uint32_t at = 0;
  size_t side = 0;
  for (const auto v : from.path.verbs) {
    const auto verb = curve::Verb(v);
    if (side < from.sides.size() && from.sides[side].end == at && verb != curve::Verb::Close) {
      if (verb != curve::Verb::Line) throw std::logic_error("a side is no line");
      const auto& by = from.sides[side++];
      const auto& c = from.curves.at(by.curve);
      SideCurve whole;
      curve::Point last = whole.on = m.apply(c.p[by.back ? 3 : 0]);
      for (size_t k = 1; k < 4; ++k) {
        const curve::Point p = m.apply(c.p[by.back ? 3 - k : k]);
        whole.leg[k - 1] = {p.x - last.x, p.y - last.y}, last = p;
      }
      const SideCurve q = part_of(whole, c.depth, by.back ? (1u << c.depth) - 1 - c.index : c.index);
      std::array<curve::Point, 4> hull{q.on};
      for (size_t k = 0; k < 3; ++k) hull[k + 1] = {hull[k].x + q.leg[k].x, hull[k].y + q.leg[k].y};
      const auto all = [&](auto&& of) { return std::ranges::all_of(hull, of); };
      const bool away = width && (all([&](auto p) { return p.x + r < -1; }) || all([&](auto p) { return p.y + r < -1; }) ||
                        all([&](auto p) { return p.x - r > right; }) || all([&](auto p) { return p.y - r > bottom; }));
      for (uint32_t j = 1; j < c.chords && !away; ++j) {
        verbs.push_back(curve::Verb::Line);
        points.push_back(chord_of_side(q, r, c.chords, j));
      }
    }
    verbs.push_back(verb);
    const uint32_t n = verb == curve::Verb::Close ? 0 : verb == curve::Verb::Move ? 1 : uint32_t(verb);
    for (uint32_t k = 0; k < n; ++k) points.push_back(m.apply({from.path.points.at(at + k)[0], from.path.points[at + k][1]}));
    at += n;
  }
  if (side != from.sides.size()) throw std::logic_error("a side ends in no point of its outline");
  return curve::Path::from(verbs, points);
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
      lists.paths.push_back(cut_sides(build_sides(plan.key, path), plan.to_px, width, height));
      points += lists.paths.back().points().size();
      draw.path = &lists.paths.back();
      maps[s].push_back({});  // in px already
    }
    if (i != draws.size()) throw std::logic_error("the display list has other draws than the description");
  }
  return points;
}

}  // namespace palladion::render::coverage2d::testing
