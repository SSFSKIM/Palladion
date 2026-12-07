// Test helpers: FrameSnapshots whose overlay section holds a few draws of every kind Tier 0 takes
// (inline and resource paths, fills of both rules, a stroke, opacity), in their one valid form
// (FD6: an empty Tier-1 section with the sentinel camera; validate_snapshot passes them).
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/schema.h"

namespace tier0_test {

namespace S = palladion::schema;

inline S::Hash256 test_hash(uint8_t b) {
  uint8_t bytes[32] = {b, 0x5a};
  return S::Hash256(flatbuffers::span<const uint8_t, 32>(bytes));
}

inline std::unique_ptr<S::Affine2f> affine2f(float a, float b, float c, float d, float e, float f) {
  const float m[6] = {a, b, c, d, e, f};
  return std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(m));
}

// Path verbs (S::PathVerb) and points, for inline paths and resources alike.
struct Outline {
  std::vector<uint8_t> verbs;
  std::vector<float> xy;
  Outline& move(float x, float y) { return add(0, {x, y}); }
  Outline& line(float x, float y) { return add(1, {x, y}); }
  Outline& quad(float cx, float cy, float x, float y) { return add(2, {cx, cy, x, y}); }
  Outline& cubic(float ax, float ay, float bx, float by, float x, float y) { return add(3, {ax, ay, bx, by, x, y}); }
  Outline& close() { return add(4, {}); }
  Outline& add(uint8_t v, std::initializer_list<float> p) {
    verbs.push_back(v);
    xy.insert(xy.end(), p);
    return *this;
  }
};

inline std::unique_ptr<S::Draw2DT> inline_draw(const Outline& o, std::array<float, 4> rgba, float opacity,
                                                uint32_t entity) {
  auto d = std::make_unique<S::Draw2DT>();
  d->entity = entity;
  S::InlinePathT g;
  g.verbs = o.verbs;
  for (size_t i = 0; i + 1 < o.xy.size(); i += 2) g.points.emplace_back(o.xy[i], o.xy[i + 1]);
  d->geometry.Set(std::move(g));
  d->transform = affine2f(1, 0, 0, 1, 0, 0);
  S::SolidPaintT paint;
  paint.color = std::make_unique<S::Vec4f>(rgba[0], rgba[1], rgba[2], rgba[3]);
  d->paint.Set(std::move(paint));
  d->opacity = opacity;
  return d;
}

// A snapshot with an empty Tier-1 section and the given overlay steps, and the PathData
// resources its draws name.
struct SnapshotScene {
  S::FrameSnapshotT f;
  std::map<std::vector<uint8_t>, std::vector<uint8_t>> resources;  // hash bytes -> PathData

  SnapshotScene(float frame_w, float frame_h) {
    f.view = std::make_unique<S::ViewSectionT>();
    f.view->background = std::make_unique<S::Vec3f>(0.25f, 0.25f, 0.25f);
    f.view->frame_size = std::make_unique<S::Vec2f>(frame_w, frame_h);
    f.view->exposure_ev100 = 0;
    auto cam = std::make_unique<S::CameraStepT>();
    const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    cam->view_from_world = std::make_unique<S::Mat4f>(flatbuffers::span<const float, 16>(id));
    f.view->steps.push_back(std::move(cam));
    f.tier1 = std::make_unique<S::Tier1SectionT>();
    f.tier1->environment = std::make_unique<S::Vec3f>();
    f.overlay = std::make_unique<S::OverlaySectionT>();
  }

  S::OverlayStepT& step() {
    f.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
    return *f.overlay->steps.back();
  }

  // A draw whose path is a PathData resource named `h`.
  std::unique_ptr<S::Draw2DT> resource_draw(uint8_t h, const Outline& o, std::array<float, 4> rgba, uint32_t entity) {
    S::PathDataT pd;
    pd.verbs = o.verbs;
    pd.points.assign(o.xy.begin(), o.xy.end());
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::PathData::Pack(fbb, &pd));
    S::Hash256 hh = test_hash(h);
    resources[std::vector<uint8_t>(hh.bytes()->begin(), hh.bytes()->end())] =
        std::vector<uint8_t>(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    auto d = inline_draw(o, rgba, 1, entity);
    S::PathGeometryT g;
    g.path = std::make_unique<S::Hash256>(hh);
    d->geometry.Set(std::move(g));
    return d;
  }

  std::span<const uint8_t> resource(const S::Hash256& h) const {
    return resources.at(std::vector<uint8_t>(h.bytes()->begin(), h.bytes()->end()));
  }

  std::vector<uint8_t> pack() const {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::FrameSnapshot::Pack(fbb, &f));
    return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
  }
};

// A step of four draws: a translucent rectangle, an even-odd star from a resource, a stroked open
// curve (round caps) and an opaque cubic blob; `t` moves them, so steps with different `t` differ.
inline void populate(SnapshotScene& s, S::OverlayStepT& step, float t) {
  step.draws.push_back(inline_draw(Outline().move(-4, -2).line(4, -2).line(4, 2).line(-4, 2).close(),
                                   {1, 0.2f, 0.1f, 0.8f}, 0.625f, 3));
  Outline star;
  star.move(0, 3);
  for (int k = 1; k < 5; ++k) {
    const float c[5][2] = {{0, 3}, {1.76f, -2.43f}, {-2.85f, 0.93f}, {2.85f, 0.93f}, {-1.76f, -2.43f}};
    star.line(c[k][0], c[k][1]);
  }
  star.close();
  auto d = s.resource_draw(9, star, {0.1f, 0.6f, 1, 1}, 4);
  d->transform = affine2f(0.9f, 0.1f, -0.1f, 0.9f, 2 + t, 0.5f);
  d->fill_rule = S::FillRule::EvenOdd;
  step.draws.push_back(std::move(d));
  auto st = inline_draw(Outline().move(-6, -3).cubic(-3, 4, 1, -4, 6 - t, 3), {0.9f, 0.9f, 0.2f, 1}, 0.75f, 5);
  st->stroke = std::make_unique<S::StrokeT>();
  st->stroke->width = 0.3f;
  st->stroke->cap = S::LineCap::Round;
  st->stroke->join = S::LineJoin::Round;
  step.draws.push_back(std::move(st));
  auto blob = inline_draw(Outline().move(-7, 1).cubic(-5, 4, -2, 0, -3, -1).quad(-6, -3, -7, 1).close(),
                          {0.3f, 1, 0.4f, 1}, 1, 6);
  blob->transform = affine2f(1, 0, 0, 1, t * 0.5f, 0);
  step.draws.push_back(std::move(blob));
}

}  // namespace tier0_test
