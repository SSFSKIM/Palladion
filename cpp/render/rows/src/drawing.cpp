#include "palladion/render/rows/drawing.h"

#include <algorithm>
#include <stdexcept>

#include "palladion/render/shapes/groups.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::rows {

using U = std::uint32_t;

const Drawing& Drawings::find(const ir::Hash& hash) const {
  const auto at = std::ranges::find(work, hash, &Drawing::hash);
  if (at == work.end()) throw std::invalid_argument("no drawing in this frame with key " + hash.hex());
  return *at;
}

Drawing drawing_of(const scene::FrameDescription& frame, const scene::Lines& line) {
  Drawing out;
  out.made = line.made;
  out.place = line.values[scene::Lines::Place];
  const auto& m = *line.made;
  auto& layout = out.layout;
  layout.rows = m.rows;
  const auto steps = [&](std::size_t n) {
    if (!n || (n != 1 && layout.steps != 1 && n != layout.steps)) throw std::invalid_argument("row inputs at different shutter steps");
    if (n > 1) layout.steps = U(n);
  };
  steps(m.steps.size());
  const auto& world = *frame.scene3;
  if (!m.points.empty()) {
    const auto groups = shapes::groups_of(world);
    // A pose may be a shared member or have an offset inside a group of smaller meshes.
    // Only groups actually read are dependencies; order them by first use in Params.
    for (const auto& point : m.points) {
      const auto add = [&] {
        for (const auto& g : groups) {
          const auto i = std::ranges::find(g.members, point.draw, &shapes::Member::draw);
          if (i == g.members.end()) continue;
          const auto key = shapes::group_hash(world, g);
          const auto group = U(std::ranges::find(out.groups, key) - out.groups.begin());
          if (group == out.groups.size()) out.groups.push_back(key);
          steps(i->layout.steps);
          out.sources.push_back({group, i->offset, i->layout, point.reordered ? world.draw(point.draw).shape->mesh : ir::Hash{}});
          return;
        }
        throw std::invalid_argument("Points: no posed product for draw " + std::to_string(point.draw));
      };
      add();
    }
  }
  if (m.eye) {
    // Of a view of which a part is drawn, the whole one: what is made doesn't change as an inset slides off the screen.
    const scene::View& view = frame.view->whole ? *frame.view->whole : *frame.view;
    steps(view.steps.size());
    for (U k = 0; k < layout.steps; ++k) {
      const auto& step = m.steps[m.steps.size() == 1 ? 0 : k];
      const auto& camera = view.steps[view.steps.size() == 1 ? 0 : k];
      out.eyes.push_back(scene::row_eye(step.frame, world.origin, camera));
    }
    if (std::ranges::all_of(out.eyes, [&](const auto& eye) { return eye == out.eyes.front(); })) out.eyes.resize(1);
  }

  // Use the actual projection, not a view id, output size or colour. Neither a crop nor a resize
  // at the same aspect ratio changes it. No coordinates here are in pixels.
  scene::Encoder key("palladion.drawing.v1");
  key.u32(layout.rows).u32(layout.steps).u32(out.place).count(m.columns);
  for (U i = 0; i < m.columns.size(); ++i) {
    const auto& c = m.columns[i];
    bool keep = false;
    for (U field = 0; field < scene::Lines::kOf; ++field)
      if (line.from_shader(field) && i == line.values[field]) keep = true;
    key.u8(keep).u32(c.width).f32s(c.least).f32s(c.greatest);
    layout.kept.push_back(keep ? layout.words : UINT64_MAX);
    if (keep) layout.words += std::uint64_t(layout.rows) * layout.steps * c.width;
  }
  if (layout.words > UINT32_MAX) throw std::invalid_argument("Lines: over 2^32 numbers in the drawing at all shutter steps");
  key.count(out.groups).hashes(out.groups).count(out.sources);
  for (const auto& s : out.sources)
    key.u32(s.group).u64(s.offset).u32(s.layout.vertices).u32(s.layout.steps).u8(s.layout.valued).hash(s.order);
  key.count(m.steps);
  for (const auto& step : m.steps) {
    key.hash(step.call->hash).u32(step.call->seed);
    for (const auto& map : step.maps) key.f32s(map.to_row).f32s(map.normal_to_row);
  }
  key.count(out.eyes);
  for (const auto& eye : out.eyes) key.f32s(eye.projection).f32s(eye.from);
  out.hash = key.done();
  return out;
}

}  // namespace palladion::render::rows
