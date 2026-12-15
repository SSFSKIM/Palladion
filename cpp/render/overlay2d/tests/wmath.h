// D20: a PDL v1 capture (W-math) as a run of N1 frame descriptions, one overlay step a frame.
//
// Each draw is a generated Path32 of the capture's local points, placed Direct, its colour the paint's (sRGB-encoded,
// straight alpha), its opacity the draw's times its group's (multiplied as the PDL replay multiplies them), its entity
// the node's index plus one, and its transform the capture's group and local transforms composed in binary64 under the
// inverse of today's pixel map at render scale 1, then rounded to float32. So today's pixel map times it matches the
// replay's device transform as nearly as float32 allows, and the pixels are not the replay's: every comparison starts
// both arms from these descriptions (the plan's D20).
//
// The frame size is the capture's canvas in its units, so one description serves every render scale (1080p at scale 1,
// 4K at 2): the output size is the preset's. The capture stays in the blob store; nothing derived from it is written.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/scene/description.h"

namespace palladion::render::overlay2d::test {

class PdlDescriptions {
 public:
  explicit PdlDescriptions(perf::pdl::File f) : f_(std::move(f)) {
    paths_.reserve(f_.paths.size());
    for (const curve::Path& p : f_.paths) {
      std::vector<std::uint8_t> verbs;
      verbs.reserve(p.verbs().size());
      for (curve::Verb v : p.verbs()) verbs.push_back(std::uint8_t(v));  // curve::Verb is schema::PathVerb's order
      std::vector<scene::Vec2> points;
      points.reserve(p.points().size());
      for (const curve::Point& q : p.points()) points.push_back({q.x, q.y});
      paths_.push_back(scene::make_path32(std::move(verbs), std::move(points)));
    }
    // Today's pixel map at scale 1 is (x, y) -> (x + w/2, h/2 - y) on the canvas in units; its inverse.
    const double w = perf::pdl::frame_width(f_, 1.f), h = perf::pdl::frame_height(f_, 1.f);
    unmap_ = {1, 0, 0, -1, -0.5 * w, 0.5 * h};
    frame_size_ = {float(w), float(h)};
  }

  std::uint32_t frames() const { return f_.frame_count; }
  int width(float scale) const { return perf::pdl::frame_width(f_, scale); }
  int height(float scale) const { return perf::pdl::frame_height(f_, scale); }
  std::size_t draws() const { return f_.draws.size(); }

  std::shared_ptr<const scene::FrameDescription> frame(std::uint32_t fr) const {
    if (fr >= f_.frame_count) throw std::out_of_range("pdl: no frame " + std::to_string(fr));
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = frame_size_;
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}});
    b.view(v);
    const perf::pdl::Group* g = &f_.groups[std::size_t(fr) * f_.n_groups];
    std::vector<scene::Draw2> draws;
    draws.reserve(f_.draws.size());
    for (const perf::pdl::DrawNode& d : f_.draws) {
      scene::Draw2 out;
      out.geometry = scene::GeometryRef::generated(paths_[d.path]);
      out.place = scene::Place::Direct;
      const D6 t = mul(unmap_, mul(of(g[d.group].m), of(d.local)));
      out.transform = {float(t[0]), float(t[1]), float(t[2]), float(t[3]), float(t[4]), float(t[5])};
      const auto& rgba = f_.solid[d.paint];
      out.color = {float(rgba[0]) / 255.f, float(rgba[1]) / 255.f, float(rgba[2]) / 255.f, float(rgba[3]) / 255.f};
      out.opacity = d.opacity * g[d.group].opacity;
      out.fill_rule = d.rule == tier0::FillRule::EvenOdd ? schema::FillRule::EvenOdd : schema::FillRule::NonZero;
      out.entity = d.node + 1;
      draws.push_back(std::move(out));
    }
    b.overlay_step(std::move(draws));
    return b.finish();
  }

 private:
  using D6 = std::array<double, 6>;  // [a b c d e f], curve::Affine's order
  static D6 of(const curve::Affine& m) { return {m.a, m.b, m.c, m.d, m.e, m.f}; }
  // x . y: y applied first.
  static D6 mul(const D6& x, const D6& y) {
    return {x[0] * y[0] + x[2] * y[1],        x[1] * y[0] + x[3] * y[1],
            x[0] * y[2] + x[2] * y[3],        x[1] * y[2] + x[3] * y[3],
            x[0] * y[4] + x[2] * y[5] + x[4], x[1] * y[4] + x[3] * y[5] + x[5]};
  }

  perf::pdl::File f_;
  std::vector<std::shared_ptr<const scene::Path32>> paths_;
  D6 unmap_{};
  scene::Vec2 frame_size_{};
};

}  // namespace palladion::render::overlay2d::test
