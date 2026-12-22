// Descriptions built with N1's description builder for the overlay node's tests (the plan's D13 multistep arm): held,
// every step different, non-adjacent repeats, absent steps, steps the bridge collapses with different entities, and
// draws of every kind the adapter reads (generated and resource geometry, fills of both rules, strokes of every cap
// and join, draws in view under a header, a stroke in view too thin to show).
#pragma once
#include <cmath>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/scene/description.h"

namespace palladion::render::overlay2d::test {

using scene::Draw2;
namespace S = palladion::schema;

/// PathData resources by hash, as a package holds them.
struct PathStore {
  std::map<std::array<std::uint8_t, 32>, std::vector<std::uint8_t>> bytes;
  ir::Hash add(const std::vector<std::uint8_t>& verbs, const std::vector<double>& points) {
    S::PathDataT t;
    t.verbs = verbs;
    t.points = points;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::PathData::Pack(b, &t));
    std::vector<std::uint8_t> v(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    ir::Hash h = ir::blake3(v);
    bytes[h.bytes] = std::move(v);
    return h;
  }
  std::span<const std::uint8_t> operator()(const ir::Hash& h) const {
    auto it = bytes.find(h.bytes);
    return it == bytes.end() ? std::span<const std::uint8_t>{} : std::span<const std::uint8_t>(it->second);
  }
};

constexpr std::uint8_t M = 0, L = 1, Q = 2, C = 3, Z = 4;

inline std::shared_ptr<const scene::Path32> star(float r = 1.f) {
  std::vector<scene::Vec2> p;
  for (int i = 0; i < 5; ++i) {
    const float a = float(i) * 4.f * 3.14159265f / 5.f;
    p.push_back({r * std::sin(a), r * std::cos(a)});
  }
  return scene::make_path32({M, L, L, L, L, Z}, p);
}
inline std::shared_ptr<const scene::Path32> wave() {
  return scene::make_path32({M, C, Q, L}, {{-2, 0}, {-1, 1.5f}, {0, -1.5f}, {1, 0}, {1.5f, 1}, {2, 0}, {2, -0.5f}});
}

inline Draw2 fill(scene::GeometryRef g, scene::Affine2 t, scene::Vec4 c, float opacity, std::uint32_t e,
                  S::FillRule rule = S::FillRule::NonZero) {
  Draw2 d;
  d.geometry = std::move(g);
  d.place = scene::Place::Direct;
  d.transform = t;
  d.color = c;
  d.opacity = opacity;
  d.fill_rule = rule;
  d.entity = e;
  return d;
}
inline Draw2 fill(std::shared_ptr<const scene::Path32> p, scene::Affine2 t, scene::Vec4 c, float opacity, std::uint32_t e,
                  S::FillRule rule = S::FillRule::NonZero) {
  return fill(scene::GeometryRef::generated(std::move(p)), t, c, opacity, e, rule);
}
inline Draw2 stroke(Draw2 d, float width, S::LineCap cap, S::LineJoin join) {
  d.stroke = scene::Stroke{width, join, cap, 4.0f};
  return d;
}
inline Draw2 in_view(Draw2 d, scene::Affine2d placement, double width_in_view = 0) {
  d.place = scene::Place::InView;
  d.transform = {};
  d.placement = placement;
  d.width_in_view = width_in_view;
  if (d.stroke) d.stroke->width = 0;
  return d;
}

inline scene::View view(float frame_w = 8.f, float frame_h = 4.5f) {
  scene::View v;
  v.frame_size = {frame_w, frame_h};
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}});
  return v;
}

/// Every draw kind the adapter reads, in one step (entity base `e`, shifted by `dx`).
inline std::vector<Draw2> scene_draws(PathStore& res, std::uint32_t e, float dx = 0) {
  std::vector<Draw2> out;
  out.push_back(fill(star(1.2f), {1, 0, 0, 1, -2.f + dx, 0.5f}, {0.9f, 0.2f, 0.1f, 1}, 1, e + 1));
  out.push_back(fill(star(1.0f), {1, 0.2f, -0.2f, 1, -1.f + dx, -0.2f}, {0.1f, 0.6f, 0.9f, 0.7f}, 0.8f, e + 2,
                     S::FillRule::EvenOdd));
  out.push_back(stroke(fill(wave(), {0.8f, 0, 0, 0.8f, 0.5f + dx, 0.3f}, {1, 1, 0.2f, 1}, 1, e + 3), 0.08f,
                       S::LineCap::Round, S::LineJoin::Round));
  out.push_back(stroke(fill(star(0.6f), {1, 0, 0, 1, 2.2f + dx, -1.f}, {0.3f, 1, 0.3f, 0.5f}, 1, e + 4), 0.05f,
                       S::LineCap::Square, S::LineJoin::Miter));
  out.push_back(stroke(fill(wave(), {0.5f, 0, 0, 1.2f, -2.5f + dx, -1.2f}, {1, 1, 1, 1}, 0.6f, e + 5), 0.03f,
                       S::LineCap::Butt, S::LineJoin::Bevel));
  const ir::Hash r = res.add({M, L, Q, C, Z}, {0, 0, 1.5, 0, 2, 1, 1.5, 2, 0.5, 2, -0.5, 1, -0.2, 0.4});
  Draw2 resource = fill(scene::GeometryRef::resource(r), {0.9f, 0, 0, 0.9f, 0.8f + dx, -1.6f}, {0.5f, 0.2f, 0.8f, 1}, 1,
                        e + 6);
  out.push_back(resource);
  Draw2 resource_stroke = stroke(resource, 0.06f, S::LineCap::Round, S::LineJoin::Miter);
  resource_stroke.entity = e + 7;
  resource_stroke.transform = {0.9f, 0, 0, 0.9f, -0.8f + dx, 1.2f};
  out.push_back(resource_stroke);
  // Off the frame entirely: no command.
  out.push_back(fill(star(0.5f), {1, 0, 0, 1, 40.f, 40.f}, {1, 0, 0, 1}, 1, e + 8));
  // Zero alpha: left out by the builder.
  out.push_back(fill(star(0.5f), {1, 0, 0, 1, 0, 0}, {1, 0, 0, 0}, 1, e + 9));
  return out;
}

/// Draws in view (placed under the step's header).
inline std::vector<Draw2> view_draws(std::uint32_t e) {
  std::vector<Draw2> out;
  out.push_back(in_view(fill(star(0.8f), {}, {0.2f, 0.9f, 0.9f, 1}, 1, e + 1), {1, 0, 0, 1, 1.0, 0.25}));
  out.push_back(in_view(stroke(fill(wave(), {}, {0.9f, 0.5f, 0.1f, 1}, 0.9f, e + 2), 0, S::LineCap::Round,
                               S::LineJoin::Round),
                        {0.6, 0.1, -0.1, 0.6, -1.0, -0.5}, 0.07));
  // A stroke in view too thin to show after composing: no draw in the snapshot.
  out.push_back(in_view(stroke(fill(star(0.4f), {}, {1, 1, 1, 1}, 1, e + 3), 0, S::LineCap::Butt, S::LineJoin::Miter),
                        {1, 0, 0, 1, 0.2, 0.2}, 1e-50));
  return out;
}

inline scene::OverlayHeader header(double scale, double tx, double ty, double stroke_scale = 1) {
  return {{scale, 0, 0, scale, tx, ty}, stroke_scale};
}

struct Fixture {
  std::string name;
  std::shared_ptr<const scene::FrameDescription> d;
  std::uint32_t steps;  // the preset's shutter steps
};

/// The multistep arm's fixtures and the one-step ones.
inline std::vector<Fixture> fixtures(PathStore& res) {
  std::vector<Fixture> out;
  const auto one = [&](std::string name, std::vector<std::vector<Draw2>> steps, std::uint32_t n,
                       std::vector<std::optional<scene::OverlayHeader>> headers = {}) {
    scene::DescriptionBuilder b;
    b.view(view());
    for (std::size_t k = 0; k < steps.size(); ++k)
      b.overlay_step(std::move(steps[k]), k < headers.size() ? headers[k] : std::nullopt);
    out.push_back({std::move(name), b.finish(), n});
  };
  one("one-step", {scene_draws(res, 10)}, 1);
  one("held", {scene_draws(res, 10)}, 8);
  {
    std::vector<std::vector<Draw2>> s;
    for (int k = 0; k < 8; ++k) s.push_back(scene_draws(res, 100 * std::uint32_t(k), 0.1f * float(k)));
    one("every-step-different", std::move(s), 8);
  }
  {
    std::vector<std::vector<Draw2>> s;
    for (int k = 0; k < 8; ++k) s.push_back(scene_draws(res, 10, k % 3 == 1 ? 0.5f : 0.f));
    one("repeats-a-b-a", std::move(s), 8);
  }
  {
    std::vector<std::vector<Draw2>> s;
    for (int k = 0; k < 8; ++k) s.push_back(k == 0 || k == 4 ? std::vector<Draw2>{} : scene_draws(res, 10, 0.05f * float(k)));
    one("absent-opening-and-middle", std::move(s), 8);
  }
  {
    // In view under headers that differ in the last bits of binary64 only: equal after composing, so the bridge stores
    // one step and keeps the first step's entities; the description keeps eight, with other entities.
    std::vector<std::vector<Draw2>> s;
    std::vector<std::optional<scene::OverlayHeader>> h;
    for (int k = 0; k < 8; ++k) {
      s.push_back(view_draws(1000 + 10 * std::uint32_t(k)));
      h.push_back(header(1.25, 0.5 + 1e-15 * double(k), -0.25));
    }
    one("collapsed-by-the-bridge", std::move(s), 8, h);
  }
  {
    std::vector<std::vector<Draw2>> s;
    std::vector<std::optional<scene::OverlayHeader>> h;
    for (int k = 0; k < 8; ++k) {
      auto v = view_draws(20);
      auto d = scene_draws(res, 40, 0.02f * float(k));
      v.insert(v.end(), d.begin(), d.end());
      s.push_back(std::move(v));
      h.push_back(header(1.0 + 0.05 * k, 0.1 * k, 0.0, 1.0 + 0.05 * k));
    }
    one("camera-moving", std::move(s), 8, h);
  }
  {
    // A mixed frame: the overlay over a 3D section (a light and an environment), so today's graph holds engine.view3d.
    scene::DescriptionBuilder b;
    b.view(view());
    b.light({{0, 0, -1}, {1, 1, 1}, 1000.f});
    b.environment({0.1f, 0.1f, 0.1f});
    b.overlay_step(scene_draws(res, 10));
    out.push_back({"mixed-3d", b.finish(), 1});
  }
  {
    // D8: present steps whose draws leave no command (off the frame, or of zero alpha): a section with no command,
    // which still resolves every wide tile to zero records and zero ids. One step alone, and as the opening and a
    // middle step of eight.
    const auto nothing = [](std::uint32_t e) {
      return std::vector<Draw2>{fill(star(0.5f), {1, 0, 0, 1, 40.f, 40.f}, {1, 0, 0, 1}, 1, e + 1),
                                fill(star(0.7f), {1, 0, 0, 1, 0.f, 0.f}, {1, 1, 1, 0}, 1, e + 2)};
    };
    one("draws-nothing", {nothing(10)}, 1);
    std::vector<std::vector<Draw2>> s;
    for (int k = 0; k < 8; ++k) s.push_back(k == 0 || k == 4 ? nothing(10) : scene_draws(res, 10, 0.05f * float(k)));
    one("draws-nothing-opening-and-middle", std::move(s), 8);
  }
  return out;
}

}  // namespace palladion::render::overlay2d::test
