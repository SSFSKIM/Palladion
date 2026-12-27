// A painted card turning through glass under a moving camera. The last place repeats the first.
#pragma once
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
inline std::shared_ptr<const scene::FrameDescription> stepped_card(const Meshes& meshes, int only = -1, bool full = false, bool painted = true) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f}, v.frame_size = {160, 96};
  scene::Card card;
  card.domain = schema::RadiometricDomain::DisplayReferred;
  for (int k = 0; k < 8; ++k) {
    if (only >= 0 && k != only) continue;
    const float t = float(full ? k : k % 7), a = full ? 0 : .13f * t;
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, .5f * t, 0, -120, 1}, schema::Projection::Orthographic, 0, 96, .1f, 300.f});
    card.plane.push_back({std::cos(a), 0, std::sin(a), 0, 0, 1, 0, 0, -std::sin(a), 0, std::cos(a), 0, full ? 2 * t : t == 6 ? 200.f : 10 * t - 30, 0, 0, 1});
  }
  b.view(v);
  if (!full) {
    scene::Draw3 d;
    d.mesh = meshes.cube, d.model = {scene::Mat4{20, 0, 0, 0, 0, 44, 0, 0, 0, 0, 1, 0, 8, 0, 2, 1}};
    d.domain = schema::RadiometricDomain::DisplayReferred, d.material = {{.2f, .8f, .45f, .4f}, 0, 1, {}}, d.translucent = true;
    b.draw3(d);
  }
  scene::Draw2 d;
  const float x = full ? 120.f : 46.f, y = full ? 60.f : 38.f;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-x, -y}, {x, -y}, {x, y}, {-x, y}}));
  d.transform = {1, 0, 0, 1, 0, 0}, d.color = {.9f, .2f, .4f, 1}, d.opacity = 1;
  if (painted) {
    auto g = std::make_shared<scene::Gradient>();
    g->stops = scene::make_stop_list({{0, {1, .1f, .3f, 1}}, {1, {.1f, .4f, 1, 1}}}, schema::Interpolation::Encoded, false);
    g->from = {-x, 0}, g->to = {x, 0};
    d.paint = scene::PaintKind::Linear, d.gradient = std::move(g);
  }
  b.card(std::move(card), {d}, {});
  return b.finish();
}
}  // namespace palladion::render::view3d::raster_test
