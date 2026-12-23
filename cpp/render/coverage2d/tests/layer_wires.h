// A layer of a drawing as `pld-vector package --fit` writes a group of an SVG file: its draws in the frame's own space.
#pragma once
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/scene/pictures.h"
#include "wire_file.h"

namespace palladion::render::coverage2d::testing {
struct Layer {
  std::string name;
  WireFrame wire;
  std::vector<scene::Draw2> draws;
  std::vector<scene::DrawGroup> groups;
  double rate = 0;  // of the frame's width a second
};

// m after n; n takes a point first.
inline scene::Affine2d after(const scene::Affine2d& m, const scene::Affine2d& n) {
  return {m[0] * n[0] + m[2] * n[1], m[1] * n[0] + m[3] * n[1], m[0] * n[2] + m[2] * n[3],
          m[1] * n[2] + m[3] * n[3], m[0] * n[4] + m[2] * n[5] + m[4], m[1] * n[4] + m[3] * n[5] + m[5]};
}

inline Layer read_layer(const std::string& file) {
  Layer l;
  l.name = file.substr(file.rfind('/') + 1);
  l.name = l.name.substr(0, l.name.rfind('.'));
  l.wire = read_wire(file);
  const auto& step = *l.wire.frame->overlay.at(0);
  l.groups = step.groups;
  size_t blends = 0, paints[4]{}, images = 0;
  for (const auto* d : step.draws) {
    scene::Draw2 own = *d;
    if (d->place == scene::Place::Own) throw std::runtime_error("a draw with a map of its own");
    if (d->place == scene::Place::InView) {
      const auto& h = *step.header;
      const scene::Affine2d t = after(h.transform, d->placement);
      for (size_t k = 0; k < 6; ++k) own.transform[k] = float(t[k]);
      if (own.stroke) own.stroke->width = float(d->width_in_view * h.stroke_scale);
      own.place = scene::Place::Direct, own.placement = {}, own.width_in_view = 0;
    }
    blends += own.blend != schema::BlendMode::Normal;
    ++paints[size_t(own.paint)], images += own.picture && !own.picture->soft;
    l.draws.push_back(std::move(own));
  }
  std::printf("%-14s %4zu draws, %3zu groups, %zu draws blend otherwise; %zu solid, %zu linear, %zu radial, %zu blurred, %zu images\n", l.name.c_str(), l.draws.size(), l.groups.size(), blends,
              paints[0], paints[1], paints[2], paints[3] - images, images);
  return l;
}
}  // namespace palladion::render::coverage2d::testing
