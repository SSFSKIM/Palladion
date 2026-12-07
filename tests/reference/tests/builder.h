// In-memory PDL v1 display lists for the tests, and their serialisation.
#pragma once
#include <array>
#include <cstring>
#include <vector>

#include "palladion/reference/pdl.h"

namespace palladion::reference::test {

struct B {
  pdl::DisplayList d;
  B(float w, float h, uint8_t bg = 0) {
    d.width = w;
    d.height = h;
    d.frame_count = 1;
    d.fps = 60;
    d.n_groups = 1;
    d.background[0] = d.background[1] = d.background[2] = bg;
    d.background[3] = 255;
    d.groups.push_back({pdl::Affine{}, 1.f});
  }
  uint32_t path(const std::vector<uint8_t>& v, const std::vector<std::array<float, 2>>& p) {
    pdl::Path P{uint32_t(d.verbs.size()), uint32_t(v.size()), uint32_t(d.points.size() / 2), uint32_t(p.size()), {0, 0, 0, 0}};
    d.verbs.insert(d.verbs.end(), v.begin(), v.end());
    for (auto& q : p) {
      d.points.push_back(q[0]);
      d.points.push_back(q[1]);
    }
    d.paths.push_back(P);
    return uint32_t(d.paths.size() - 1);
  }
  uint32_t poly(const std::vector<std::array<float, 2>>& p) {
    std::vector<uint8_t> v{pdl::MoveTo};
    for (size_t i = 1; i < p.size(); ++i) v.push_back(pdl::LineTo);
    v.push_back(pdl::Close);
    return path(v, p);
  }
  uint32_t rect(float x0, float y0, float x1, float y1) { return poly({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}); }
  uint32_t solid(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    pdl::Paint p{};
    p.kind = pdl::Solid;
    p.rgba[0] = r;
    p.rgba[1] = g;
    p.rgba[2] = b;
    p.rgba[3] = a;
    d.paints.push_back(p);
    return uint32_t(d.paints.size() - 1);
  }
  int draw(uint32_t path, uint32_t paint, float opacity = 1, uint32_t rule = 0, pdl::Affine local = {}) {
    pdl::Node n{};
    n.type = pdl::Draw;
    n.path = path;
    n.paint = paint;
    n.fill_rule = rule;
    n.local = local;
    n.opacity = opacity;
    d.nodes.push_back(n);
    return int(d.nodes.size() - 1);
  }
  int push(float opacity) {
    pdl::Node n{};
    n.type = pdl::PushLayer;
    n.layer_opacity = opacity;
    d.nodes.push_back(n);
    return int(d.nodes.size() - 1);
  }
  void pop() {
    pdl::Node n{};
    n.type = pdl::PopLayer;
    d.nodes.push_back(n);
  }

  std::vector<uint8_t> bytes() const {
    std::vector<uint8_t> o;
    auto u32 = [&](uint32_t v) { o.insert(o.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); };
    auto f32 = [&](float v) { o.insert(o.end(), reinterpret_cast<uint8_t*>(&v), reinterpret_cast<uint8_t*>(&v) + 4); };
    auto aff = [&](const pdl::Affine& m) { f32(m.a); f32(m.b); f32(m.c); f32(m.d); f32(m.e); f32(m.f); };
    o.insert(o.end(), {'P', 'D', 'L', '1'});
    u32(1); f32(d.width); f32(d.height); u32(d.frame_count); f32(d.fps);
    u32(uint32_t(d.verbs.size())); u32(uint32_t(d.points.size() / 2)); u32(uint32_t(d.paths.size()));
    u32(uint32_t(d.stops.size())); u32(uint32_t(d.paints.size())); u32(uint32_t(d.nodes.size())); u32(d.n_groups);
    u32(0);
    o.insert(o.end(), d.background, d.background + 4);
    u32(0);
    o.insert(o.end(), d.verbs.begin(), d.verbs.end());
    while (o.size() % 4) o.push_back(0);
    for (float v : d.points) f32(v);
    for (auto& p : d.paths) { u32(p.verb_start); u32(p.verb_count); u32(p.point_start); u32(p.point_count); for (float b : p.bbox) f32(b); }
    for (auto& s : d.stops) { f32(s.offset); o.insert(o.end(), s.rgba, s.rgba + 4); }
    for (auto& p : d.paints) {
      u32(p.kind); o.insert(o.end(), p.rgba, p.rgba + 4); for (float g : p.geom) f32(g); aff(p.xform);
      u32(p.stop_start); u32(p.stop_count); u32(p.spread); u32(0);
    }
    for (auto& n : d.nodes) {
      size_t start = o.size();
      u32(n.type);
      if (n.type == pdl::Draw) {
        u32(n.path); u32(n.paint); u32(n.fill_rule); u32(n.group); aff(n.local); f32(n.opacity); u32(n.flags); f32(n.stroke_width);
      } else if (n.type == pdl::PushLayer) {
        u32(n.group); f32(n.layer_opacity); u32(n.filter); f32(n.sigma); f32(n.dx); f32(n.dy);
        o.insert(o.end(), n.shadow_rgba, n.shadow_rgba + 4); u32(n.clip_path); u32(n.clip_rule); aff(n.clip_local);
      }
      o.resize(start + 64, 0);
    }
    for (auto& g : d.groups) { aff(g.m); f32(g.opacity); }
    return o;
  }
};

}  // namespace palladion::reference::test
