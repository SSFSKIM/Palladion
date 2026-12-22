// Test input bridge, not a path into the renderer. PDL has a top-left
// origin and N1 a centred origin. Round the translation to the *same*
// representable device value for the prototype and the judge as for P.
#pragma once

#include <algorithm>
#include <stdexcept>
#include <string>

#include "palladion/perf/pdl.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/oracle.h"

namespace palladion::render::coverage2d::corpus {
namespace pdl = palladion::perf::pdl;

struct Picture {
  t0::DisplayList list;       // the renderer's own, and the prototype's
  std::vector<LastMap> maps;  // N5's, a draw each
  std::shared_ptr<const scene::FrameDescription> frame;
};

struct Corpus {
  pdl::File source;
  std::vector<scene::GeometryRef> paths;

  explicit Corpus(const std::string& path) : source(pdl::read(path)) {
    for (const auto& p : source.paths) {
      std::vector<uint8_t> verbs;
      for (auto v : p.verbs()) verbs.push_back(uint8_t(v));
      std::vector<scene::Vec2> pts;
      for (auto xy : p.points()) pts.push_back({xy.x, xy.y});
      paths.push_back(scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(pts))));
    }
  }

  Picture picture(uint32_t frame, float scale) const {
    auto list = pdl::frame(source, frame, scale);
    const float w = float(list.width), h = float(list.height);
    std::vector<LastMap> maps;
    std::vector<scene::Draw2> values;
    values.reserve(list.draws.size());
    for (size_t i = 0; i < list.draws.size(); ++i) {
      auto& draw = list.draws[i];
      auto& t = draw.transform;
      const auto& node = source.draws[i];
      auto& d = values.emplace_back();
      d.transform = {t.a, -t.b, t.c, -t.d, t.e - .5f*w, .5f*h - t.f};
      t.e = d.transform[4] + .5f*w;
      t.f = .5f*h - d.transform[5];
      d.geometry = paths[node.path];
      d.color = source.solid[node.paint];
      d.opacity = node.opacity * source.groups[size_t(frame) * source.n_groups + node.group].opacity;
      d.entity = draw.entity;
      if (draw.rule == t0::FillRule::EvenOdd) d.fill_rule = schema::FillRule::EvenOdd;
      maps.push_back(fill_map(d, std::nullopt, 1, list.width, list.height));
    }
    scene::DescriptionBuilder db;
    scene::View view;
    view.frame_size = {w, h};
    db.view(std::move(view));
    db.overlay_step(std::move(values));
    return {std::move(list), std::move(maps), db.finish()};
  }
};

inline void compare(const CpuStep& step, const Output& ref) {
  auto v = step.view();
  if (v.width != ref.width || v.height != ref.height || v.index.size() != ref.index.size())
    throw std::runtime_error("wrong extent or directory");
  for (size_t i = 0; i < v.index.size(); ++i) {
    if (v.index[i].key != ref.index[i].key) throw std::runtime_error("key mismatch tile " + std::to_string(i));
    if (canonical(v.tile(i)) != canonical(ref.view().tile(i)))
      throw std::runtime_error("canonical mismatch tile " + std::to_string(i));
  }
  auto result = step.finish();
  if (result.pixels != ref.pixels || result.entity != ref.entity)
    throw std::runtime_error("Y5 or opening ID mismatch");
}
}  // namespace palladion::render::coverage2d::corpus
