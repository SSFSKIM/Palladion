// The description to Tier 0's display list (adapter.h). Each line of arithmetic below is
// tier0::overlay_lists' (cpp/render/tier0/src/overlay.cpp) for the same field of the snapshot's
// draw, which scene::composed_draw gives back from the description's record.
#include "palladion/render/overlay2d/adapter.h"

#include <algorithm>
#include <optional>
#include <stdexcept>

#include "palladion/curve/stroke.h"
#include "palladion/ir/schema.h"
#include "palladion/scene/compose.h"

namespace palladion::render::overlay2d {
namespace {

namespace S = palladion::schema;

[[noreturn]] void fail(const std::string& at, const std::string& what) { throw std::invalid_argument(at + ": " + what); }

curve::Path from_arrays(std::span<const std::uint8_t> verbs, std::span<const curve::Point> points, const std::string& at) {
  std::vector<curve::Verb> v;
  v.reserve(verbs.size());
  for (std::uint8_t b : verbs) {
    if (b > std::uint8_t(curve::Verb::Close)) fail(at, "unknown path verb " + std::to_string(b));
    v.push_back(curve::Verb(b));
  }
  try {
    return curve::Path::from(v, points);
  } catch (const std::invalid_argument& e) {
    fail(at, e.what());
  }
}

curve::Path path_data(std::span<const std::uint8_t> bytes, const std::string& at) {
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::PathData>(nullptr)) fail(at, "its PathData resource does not verify");
  const S::PathData* d = flatbuffers::GetRoot<S::PathData>(bytes.data());
  if (d->widths()) fail(at, "has a line whose width varies, which Tier 0 does not draw");
  std::span<const std::uint8_t> verbs;
  if (d->verbs()) verbs = {d->verbs()->data(), d->verbs()->size()};
  std::vector<curve::Point> pts;
  if (d->points()) {
    if (d->points()->size() % 2) fail(at, "its PathData has an odd number of coordinates");
    for (std::size_t i = 0; i + 1 < d->points()->size(); i += 2)
      pts.push_back({float(d->points()->Get(i)), float(d->points()->Get(i + 1))});
  }
  return from_arrays(verbs, pts, at);
}

curve::Affine affine(const scene::Affine2& m) { return {m[0], m[1], m[2], m[3], m[4], m[5]}; }

curve::Cap cap(S::LineCap c, const std::string& at) {
  switch (c) {
    case S::LineCap::Butt: return curve::Cap::Butt;
    case S::LineCap::Round: return curve::Cap::Round;
    case S::LineCap::Square: return curve::Cap::Square;
  }
  fail(at, "unknown line cap");
}

curve::Join join(S::LineJoin j, const std::string& at) {
  switch (j) {
    case S::LineJoin::Miter: return curve::Join::Miter;
    case S::LineJoin::Round: return curve::Join::Round;
    case S::LineJoin::Bevel: return curve::Join::Bevel;
  }
  fail(at, "unknown line join");
}

curve::Path transformed(const curve::Path& p, const curve::Affine& m) {
  std::vector<curve::Point> pts;
  pts.reserve(p.points().size());
  for (curve::Point q : p.points()) pts.push_back(m.apply(q));
  return curve::Path::from(p.verbs(), pts);
}

}  // namespace

std::shared_ptr<const curve::Path> PathCache::get(const ir::Hash& h, const Resources& resources, const std::string& at) {
  std::array<std::uint8_t, 32> key;
  std::copy(h.bytes.begin(), h.bytes.end(), key.begin());
  if (auto it = paths_.find(key); it != paths_.end()) return it->second;
  std::span<const std::uint8_t> bytes;
  if (resources) bytes = resources(h);
  auto p = std::make_shared<const curve::Path>(path_data(bytes, at));
  ++parses_;
  if (points_ + p->points().size() > max_points_) {
    paths_.clear();
    points_ = 0;
  }
  points_ += p->points().size();
  paths_.emplace(key, p);
  return p;
}

PathCache& thread_path_cache() {
  thread_local PathCache cache;
  return cache;
}

void display_list(const scene::OverlayStep& step, std::uint32_t index, const scene::Vec2& frame_size, int width,
                  int height, const Resources& resources, PathCache& cache, float tolerance, StepList& out) {
  out.paths.clear();
  out.held.clear();
  out.list.width = width;
  out.list.height = height;
  out.list.draws.clear();
  out.list.draws.reserve(step.draws.size());
  const float s = float(width) / frame_size[0];
  const curve::Affine view_px{s, 0, 0, -s, float(width) * 0.5f, float(height) * 0.5f};
  const std::string step_at = "overlay.steps[" + std::to_string(index) + "]";
  if (step.base) fail(step_at, "lies on a base, for draws that blend, which Tier 0 does not draw");
  if (std::ranges::any_of(step.draws, [](const scene::Draw2* d) { return d->brightness != 1; })) fail(step_at, "holds a draw with a brightness, which Tier 0 does not draw");
  if (!step.groups.empty()) fail(step_at, "holds groups of draws, which Tier 0 does not draw");
  std::uint32_t di = 0;  // the draw's index in the snapshot's step, after composing
  for (const scene::Draw2* record : step.draws) {
    std::optional<scene::Draw2> composed;
    if (record->place == scene::Place::InView) {
      composed = scene::composed_draw(*record, step.header);
      if (!composed) continue;  // a stroke in view that does not show: to_snapshot writes no draw
    }
    const scene::Draw2& d = composed ? *composed : *record;
    const std::string at = step_at + ".draws[" + std::to_string(di++) + "]";
    if (d.picture) fail(at, "is painted by a picture; Tier 0 draws solid paints only");
    if (d.form) fail(at, "is painted by a form; Tier 0 draws solid paints only");
    if (d.field) fail(at, "is painted by a field; Tier 0 draws solid paints only");
    if (d.edge) fail(at, "has a soft edge; Tier 0 draws hard ones only");
    if (d.gradient) fail(at, "is painted by a gradient; Tier 0 draws solid paints only");
    if (d.blend != schema::BlendMode::Normal)
      fail(at, std::string("blends by ") + schema::EnumNameBlendMode(d.blend) + "; Tier 0 draws Normal alone");

    const curve::Path* local = nullptr;
    if (d.geometry.kind == scene::GeometryRef::Kind::Resource) {
      out.held.push_back(cache.get(d.geometry.hash, resources, at));
      local = out.held.back().get();
    } else {
      std::vector<curve::Point> pts;
      if (d.geometry.path) {
        if (!d.geometry.path->widths.empty()) fail(at, "has a line whose width varies, which Tier 0 does not draw");
        pts.reserve(d.geometry.path->points.size());
        for (const scene::Vec2& p : d.geometry.path->points) pts.push_back({p[0], p[1]});
        out.paths.push_back(from_arrays(d.geometry.path->verbs, pts, at));
      } else {
        out.paths.push_back(from_arrays({}, pts, at));
      }
      local = &out.paths.back();
    }

    tier0::Draw draw;
    const curve::Affine to_px = view_px * affine(d.transform);
    const float a = d.color[3] * d.opacity;
    draw.color = {d.color[0] * a, d.color[1] * a, d.color[2] * a, a};
    draw.entity = d.entity;
    if (d.stroke) {
      curve::StrokeStyle style;
      style.width = d.stroke->width * s;
      style.cap = cap(d.stroke->cap, at);
      style.join = join(d.stroke->join, at);
      style.miter_limit = d.stroke->miter_limit;
      // curve::scene_map's rule on the snapshot's draw: its scene_map where it has one, else its transform.
      const curve::Affine to_scene = affine(d.scene_map ? *d.scene_map : d.transform);
      try {
        out.paths.push_back(curve::stroke_draw(*local, to_scene, transformed(*local, to_px), style, tolerance));
      } catch (const std::exception& e) {
        fail(at, std::string("stroke: ") + e.what());
      }
      draw.path = &out.paths.back();
      draw.rule = tier0::FillRule::NonZero;
    } else {
      draw.path = local;
      draw.transform = to_px;
      draw.rule = d.fill_rule == S::FillRule::EvenOdd ? tier0::FillRule::EvenOdd : tier0::FillRule::NonZero;
    }
    out.list.draws.push_back(draw);
  }
}

}  // namespace palladion::render::overlay2d
