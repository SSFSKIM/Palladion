// Frames of a shutter of `steps` steps for the tests of engine.shutter: a room of still draws, a cube that crosses it,
// turning, and one that comes in from outside the frame.
#pragma once
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {

struct Shutter {
  U steps = 8;
  int only = -1;          // one step alone, as a held frame at that instant has it
  float way = 1;          // of the motion below
  bool display = false;   // one still draw is display-referred
  bool pan = false;       // the camera turns, and everything moves
  bool overlay = false, moving_overlay = false, glass = false;
  float turn = 1.2f;      // radians, times `way`, of the crossing cube
  bool covered = false;   // a small still cube that the crossing one, going twice as far, hides in both views, not at its ends
};

inline std::shared_ptr<const scene::FrameDescription> shutter_frame(const Meshes& meshes, const Shutter& s, U width, U height) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f};
  v.frame_size = {8.f * float(width) / float(height), 8.f};
  std::vector<float> times;
  for (U k = 0; k < s.steps; ++k)
    if (s.only < 0 || int(k) == s.only) times.push_back(s.way * float(k) / float(s.steps));
  for (float t : s.pan ? times : std::vector{0.f}) {
    const float a = .12f * t;
    v.steps.push_back({{std::cos(a), 0, std::sin(a), 0, 0, 1, 0, 0, -std::sin(a), 0, std::cos(a), 0, 0, 0, -9, 1},
                       schema::Projection::Perspective, .9f, 0, .1f, 100.f});
  }
  b.view(v);
  b.light({{-.3f, -.5f, -1}, {1, .9f, .8f}, 3});
  b.environment({.05f, .06f, .08f});
  const auto put = [&](const ir::Hash& mesh, auto&& place, scene::Vec4 colour, bool lit = true, bool glass = false) {
    scene::Draw3 d;
    d.mesh = mesh;
    const auto at = [&](float t) {
      const std::array<float, 5> p = place(t);  // x, y, z, size, turn
      const float c = std::cos(p[4]) * p[3], n = std::sin(p[4]) * p[3];
      return scene::Mat4{c, n, 0, 0, -n * .8f, c * .8f, .6f * p[3], 0, n * .6f, -c * .6f, .8f * p[3], 0, p[0], p[1], p[2], 1};
    };
    d.model = {at(times[0])};
    if (times.size() > 1 && at(times[1]) != at(times[0])) {
      d.model.clear();
      for (float t : times) d.model.push_back(at(t));
    }
    d.domain = lit ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
    d.material = {colour, lit ? .3f : 0.f, .45f, {}};
    d.double_sided = mesh == meshes.fan;
    d.translucent = glass;
    b.draw3(d);
  };
  using P = std::array<float, 5>;
  put(meshes.cube, [](float) { return P{-3.2f, -1.6f, -.5f, .8f, .4f}; }, {.8f, .3f, .2f, 1});
  put(meshes.fan, [](float) { return P{-2.9f, .9f, .6f, 1.4f, .2f}; }, {.95f, .85f, .1f, 1}, !s.display);
  put(meshes.cube, [&](float t) { return P{1.2f + 1.1f * t, -.4f + .5f * t, .8f, .7f, .3f + s.turn * t}; }, {.2f, .7f, .4f, 1});
  put(meshes.cube, [](float t) { return P{7.6f - 1.8f * t, 2.3f, 0, .6f, .9f}; }, {.4f, .5f, .9f, 1});
  if (s.covered) put(meshes.cube, [](float) { return P{2.86f, .15f, -1.2f, .2f, .3f}; }, {.95f, .1f, .8f, 1});
  if (s.glass) put(meshes.cube, [](float) { return P{0, 0, 2.f, .5f, .3f}; }, {.5f, .5f, .5f, .4f}, true, true);
  if (s.overlay || s.moving_overlay)
    for (std::size_t k = 0; k < (s.moving_overlay ? times.size() : 1); ++k) {
      scene::Draw2 d;
      d.opacity = 1 - .01f * float(k);
      b.overlay_step({d});
    }
  return b.finish();
}

}  // namespace palladion::render::view3d::raster_test
