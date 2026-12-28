#include "layers.h"

#include "order.h"

namespace palladion::reference::layers {

using mix::stretch;

Plane plane_of(const World& world, const WorldLayer& of) {
  const WorldLayer* top = &of;
  while (of.leans() && top->ground) top = &world.layers[*top->ground];
  Plane plane = *of.plane;
  plane.seen = top->plane->seen;
  return plane;
}

Ready laid(const Ready& picture, const Affine& back, int width, int height) {
  Picture p;
  p.width = width;
  p.height = height;
  p.above_white = picture.picture.above_white;
  p.groups = picture.picture.groups;
  p.draws = picture.picture.draws;
  for (Draw& d : p.draws) d.paint.to_gradient = after(d.paint.to_gradient, back), d.to_edge = after(d.to_edge, back);
  const std::vector<Region>& regions = picture.picture.regions;
  p.regions.resize(regions.size());  // only what fills them is asked for
  for (std::size_t r = 0; r < regions.size(); ++r) p.regions[r].stroke = regions[r].stroke, p.regions[r].even_odd = regions[r].even_odd;
  return Ready(std::move(p), 0, &picture);
}

std::vector<area::Edge> laid(const Region& region, const Affine& to, const Affine& back, int width, int height, int level) {
  std::array<double, 4> box{INFINITY, INFINITY, -INFINITY, -INFINITY};
  for (int k = 0; k < 4; ++k) {
    const P2 q = on(back, {k & 1 ? width + 1.0 : -1.0, k >> 1 ? height + 1.0 : -1.0});
    box = {std::min(box[0], q.x), std::min(box[1], q.y), std::max(box[2], q.x), std::max(box[3], q.y)};
  }
  return outline::edges(region, area::chord_tolerance(level) / stretch(to), box, [&](std::vector<P2>& q) {
    for (P2& p : q) p = on(to, p);
  });
}

Set::Set(const World& world) {
  const int width = world.width, height = world.height;
  for (const WorldLayer& of : world.layers) {
    const auto refuse = [&](const char* what) { throw Refused("node " + std::to_string(of.node) + ": " + what); };
    if (of.blend != Blend::Normal && of.blend != Blend::Plus && of.blend != Blend::Multiply)
      refuse("a layer in the world that blends otherwise than by Normal, Plus or Multiply");
    const WorldLayer* top = &of;
    for (std::size_t steps = 0; top->ground; ++steps) {
      if (*top->ground >= world.layers.size() || !world.layers[*top->ground].leans() || steps > world.layers.size()) refuse("it stands or lies on what is no plane");
      top = &world.layers[*top->ground];
    }
    if (of.ground && !of.leans() && of.blend == Blend::Multiply) refuse("it stands on a ground and blends by Multiply");
  }
  by_plane = drawings(world);
  const auto empty = [](const WorldLayer& of) { return of.picture->draws.empty() || !(of.opacity > 0); };
  const auto sheet = [&](const WorldLayer& of) {
    const Plane plane = plane_of(world, of);
    const bool ends_softly = std::any_of(of.picture->draws.begin(), of.picture->draws.end(), [](const Draw& d) { return d.edge != nullptr; });
    return Slant::Sheet{std::make_shared<const Ready>(*of.picture, area::chord_tolerance(0) / (ends_softly ? Slant::largest(plane, width, height) : 1)), plane,
                        1, 1, Blend::Normal, adds_light(*of.picture)};
  };
  const auto lean = [&](const std::vector<Slant::Sheet>& sheets, Layer l) {
    l.slant = std::make_unique<Slant>(sheets, width, height, l.through);
    if (!l.slant->seen()) return;
    l.moves = l.slant->moves();
    l.moments = l.slant->moments();
    planes = true;
    layers.push_back(std::move(l));
  };
  each.resize(world.layers.size());
  const auto alone = [&](const WorldLayer& of, Slant::Sheet sheet) {
    sheet.opacity = of.opacity, sheet.brightness = of.brightness, sheet.blend = of.blend;
    each[std::size_t(&of - world.layers.data())] = std::move(sheet);
  };
  for (std::size_t d = 0; d < by_plane.size(); ++d) {
    std::vector<Slant::Sheet> sheets;
    std::vector<const WorldLayer*> of;
    for (const std::size_t k : by_plane[d])
      if (const WorldLayer& layer = world.layers[k]; !empty(layer)) of.push_back(&layer), sheets.push_back(sheet(layer)), alone(layer, sheets.back());
    if (of.empty()) continue;
    const auto one = [&](bool through) {
      Layer l;
      l.of = of.front(), l.index = world.layers.size() + d, l.alone = of.size() == 1, l.through = through;
      return l;
    };
    for (std::size_t k = 0; of.size() > 1 && k < of.size(); ++k) sheets[k].opacity = of[k]->opacity, sheets[k].brightness = of[k]->brightness, sheets[k].blend = of[k]->blend;
    lean(sheets, one(false));
    if (of.size() > 1 && std::any_of(of.begin(), of.end(), [](const WorldLayer* l) { return l->blend == Blend::Multiply; })) lean(sheets, one(true));
  }
  for (const WorldLayer& of : world.layers) {
    if (empty(of) || of.leans()) continue;
    Layer l;
    l.of = &of;
    l.index = std::size_t(&of - world.layers.data());
    if (of.plane) {
      const Slant::Sheet on = sheet(of);
      alone(of, on);
      lean({on}, std::move(l));
      continue;
    }
    const auto back = inverse(of.seen[1]);
    if (!back) {
      if (of.seen[0] == of.seen[1] && of.seen[1] == of.seen[2]) continue;  // seen edge on
      throw Refused("node " + std::to_string(of.node) + ": a layer in the world that turns through its own edge");
    }
    l.moves = !(of.seen[0] == of.seen[1] && of.seen[1] == of.seen[2]);
    l.plus = adds_light(*of.picture);
    l.blurred = blurred_part(of.blur);
    l.ready = std::make_shared<const Ready>(*of.picture, area::chord_tolerance(0) / std::max(1.0, stretch(of.seen[1])));
    alone(of, {l.ready, {}, 1, 1, Blend::Normal, l.plus});
    if (l.moves)
      for (int k = 0; k < 4; ++k) {
        const P2 q = on(*back, {k & 1 ? double(width) : 0.0, k >> 1 ? double(height) : 0.0});
        double way = 0;
        P2 at = on(seen_at(of, 0), q);
        for (int s = 1; s <= 16; ++s) {
          const P2 next = on(seen_at(of, s / 16.0), q);
          way += std::hypot(next.x - at.x, next.y - at.y);
          at = next;
        }
        l.fast = std::max(l.fast, way);
      }
    if (l.blurred > 0) {
      const double cell = std::exp2(std::round(std::log2(std::clamp(of.blur / 4, 0.125, of.blur < 12 ? 0.5 : 1.0))));
      const double large = stretch(of.seen[1]);
      l.lit = std::make_unique<Lit>(l.ready, cell / large, area::chord_tolerance(0) / large, l.plus);
      l.points = of.blur < 2 ? 4 : of.blur < 6 ? 2 : 1;
    }
    if (l.moves) {
      const double apart = l.blurred < 1 ? 0.5 : std::max(0.5, of.blur / 6);  // pixels, between two moments
      l.moments = std::max(2, int(std::ceil(l.fast / apart)));
    }
    layers.push_back(std::move(l));
  }
  for (const Layer& l : layers) moments = std::max(moments, l.moments), moves = moves || l.moves;
}

}  // namespace palladion::reference::layers
