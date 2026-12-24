// The overlay section to display lists (overlay.h).
#include "palladion/render/tier0/overlay.h"

#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

#include "palladion/curve/scene_map.h"
#include "palladion/curve/stroke.h"

namespace palladion::render::tier0 {
namespace {

namespace S = palladion::schema;

[[noreturn]] void fail(const std::string& at, const std::string& what) { throw std::invalid_argument(at + ": " + what); }

curve::Path from_arrays(std::span<const uint8_t> verbs, std::span<const curve::Point> points, const std::string& at) {
  std::vector<curve::Verb> v;
  v.reserve(verbs.size());
  for (uint8_t b : verbs) {
    if (b > uint8_t(curve::Verb::Close)) fail(at, "unknown path verb " + std::to_string(b));
    v.push_back(curve::Verb(b));
  }
  try {
    return curve::Path::from(v, points);
  } catch (const std::invalid_argument& e) {
    fail(at, e.what());
  }
}

curve::Path path_data(std::span<const uint8_t> bytes, const std::string& at) {
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::PathData>(nullptr)) fail(at, "its PathData resource does not verify");
  const S::PathData* d = flatbuffers::GetRoot<S::PathData>(bytes.data());
  if (d->widths()) fail(at, "has a line whose width varies, which Tier 0 does not draw");
  std::span<const uint8_t> verbs;
  if (d->verbs()) verbs = {d->verbs()->data(), d->verbs()->size()};
  std::vector<curve::Point> pts;
  if (d->points()) {
    if (d->points()->size() % 2) fail(at, "its PathData has an odd number of coordinates");
    for (size_t i = 0; i + 1 < d->points()->size(); i += 2)
      pts.push_back({float(d->points()->Get(i)), float(d->points()->Get(i + 1))});
  }
  return from_arrays(verbs, pts, at);
}

curve::Affine affine(const S::Affine2f& m) {
  return {m.m()->Get(0), m.m()->Get(1), m.m()->Get(2), m.m()->Get(3), m.m()->Get(4), m.m()->Get(5)};
}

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

void overlay_lists(const S::FrameSnapshot& snap, int width, int height, const PathResource& resource, float tolerance,
                   OverlayLists& out) {
  out.paths.clear();
  out.steps.clear();
  if (width <= 0 || height <= 0) fail("frame", "size must be positive");
  const S::ViewSection* view = snap.view();
  if (!view || !view->frame_size()) fail("view.frame_size", "absent");
  const float fw = view->frame_size()->x();
  if (!(std::isfinite(fw) && fw > 0)) fail("view.frame_size", "width must be positive and finite");
  if (snap.world() && snap.world()->layers() && snap.world()->layers()->size())
    fail("world", "holds layers in the world, which only the frame loop draws");
  const S::OverlaySection* ov = snap.overlay();
  if (!ov || !ov->steps() || ov->steps()->size() == 0) fail("overlay.steps", "absent or empty");

  const float s = float(width) / fw;
  const curve::Affine view_px{s, 0, 0, -s, float(width) * 0.5f, float(height) * 0.5f};
  std::map<std::array<uint8_t, 32>, const curve::Path*> resources;  // PathData parsed once per frame

  for (uint32_t si = 0; si < ov->steps()->size(); ++si) {
    DisplayList& list = out.steps.emplace_back();
    list.width = width;
    list.height = height;
    const S::OverlayStep* step = ov->steps()->Get(si);
    const std::string step_at = "overlay.steps[" + std::to_string(si) + "]";
    if (!step) fail(step_at, "absent");
    if (step->base()) fail(step_at, "lies on a base, for draws that blend, which Tier 0 does not draw");
    if (step->groups() && step->groups()->size()) fail(step_at, "holds groups of draws, which Tier 0 does not draw");
    if (!step->draws()) continue;
    for (uint32_t di = 0; di < step->draws()->size(); ++di) {
      const S::Draw2D* d = step->draws()->Get(di);
      const std::string at = step_at + ".draws[" + std::to_string(di) + "]";
      if (!d->transform()) fail(at, "has no transform");
      if (d->blend())
        fail(at, std::string("blends by ") + S::EnumNameBlendMode(*d->blend()) + "; Tier 0 draws Normal alone");
      const S::SolidPaint* paint = d->paint_as_SolidPaint();
      if (!paint && d->paint()) fail(at, "is painted by a gradient; Tier 0 draws solid paints only");
      if (!paint || !paint->color()) fail(at, "has no solid paint (Tier 0 draws solid paints only)");
      const S::Vec4f& c = *paint->color();
      for (float v : {c.x(), c.y(), c.z(), c.w(), d->opacity()})
        if (!(std::isfinite(v) && v >= 0 && v <= 1)) fail(at, "has a colour or opacity outside [0, 1]");

      const curve::Path* local = nullptr;
      if (const S::PathGeometry* g = d->geometry_as_PathGeometry()) {
        if (!g->path()) fail(at, "names no path resource");
        std::array<uint8_t, 32> key;
        for (size_t i = 0; i < 32; ++i) key[i] = g->path()->bytes()->Get(i);
        auto it = resources.find(key);
        if (it == resources.end()) {
          out.paths.push_back(path_data(resource(*g->path()), at));
          it = resources.emplace(key, &out.paths.back()).first;
        }
        local = it->second;
      } else if (const S::InlinePath* g = d->geometry_as_InlinePath()) {
        if (g->widths()) fail(at, "has a line whose width varies, which Tier 0 does not draw");
        std::span<const uint8_t> verbs;
        if (g->verbs()) verbs = {g->verbs()->data(), g->verbs()->size()};
        std::vector<curve::Point> pts;
        if (g->points())
          for (const S::Vec2f* p : *g->points()) pts.push_back({p->x(), p->y()});
        out.paths.push_back(from_arrays(verbs, pts, at));
        local = &out.paths.back();
      } else {
        fail(at, "has no geometry");
      }

      Draw draw;
      const curve::Affine to_px = view_px * affine(*d->transform());
      const float a = c.w() * d->opacity();
      draw.color = {c.x() * a, c.y() * a, c.z() * a, a};
      draw.entity = d->entity();
      if (const S::Stroke* st = d->stroke()) {
        curve::StrokeStyle style;
        style.width = st->width() * s;
        style.cap = cap(st->cap(), at);
        style.join = join(st->join(), at);
        style.miter_limit = st->miter_limit();
        try {
          // Joined where the pinned Manim joins, decided in frame units (curve::stroke_draw).
          out.paths.push_back(
              curve::stroke_draw(*local, curve::scene_map(*d), transformed(*local, to_px), style, tolerance));
        } catch (const std::exception& e) {
          fail(at, std::string("stroke: ") + e.what());
        }
        draw.path = &out.paths.back();
        draw.rule = FillRule::NonZero;  // the outline's own rule, whatever fill_rule says
      } else {
        draw.path = local;
        draw.transform = to_px;
        if (d->fill_rule() != S::FillRule::NonZero && d->fill_rule() != S::FillRule::EvenOdd) fail(at, "unknown fill rule");
        draw.rule = d->fill_rule() == S::FillRule::EvenOdd ? FillRule::EvenOdd : FillRule::NonZero;
      }
      list.draws.push_back(draw);
    }
  }
}

}  // namespace palladion::render::tier0
