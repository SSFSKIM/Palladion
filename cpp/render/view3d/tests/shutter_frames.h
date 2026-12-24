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
  bool overlay = false, moving_overlay = false;  // the latter another one in each eighth of the shutter, however many steps
  bool glass = false;     // a transparent cube that stands still over the still draws, and one that crosses, turning
  bool display_glass = false;  // they are display-referred
  bool cards = false;     // a card of two shapes that stands still, and one that crosses
  bool shapes = false;    // two surfaces given as a formula that change their shape, one of them transparent, and a still one
  int deep = 0;           // so many more transparent cubes, one inside another, that cross
  float turn = 1.2f;      // radians, times `way`, of the crossing cube
  bool covered = false;   // a small still cube that the crossing one, going twice as far, hides in both views, not at its ends
  bool covered_shape = false;  // a small surface there that changes its shape and moves
  bool ortho = false;     // an orthographic camera with a long range, whose `pan` goes sideways: all of it moves alike
  bool valued = false;    // two still draws coloured by value, a lit cube by its height and a display-referred one by x
  bool dims = false;      // another light, from the front, that goes out over the shutter and changes its colour
  bool close = false;     // a slow wall, and right behind it a fast cube
  bool edges = false;     // nothing but solid things that creep past panes: a dark pane over a bright ground, a bright one over a dark
  int air = 0;            // a glow with a bright middle, a cloud and two mists: 1, still; 2, the first two go by
  bool shown_air = false;  // the glow and one mist are display-referred
  bool beside = false;    // a bright wall that goes right, from behind a dark still pane to beside it, and bars before both that go up
};

inline std::shared_ptr<const scene::FrameDescription> shutter_frame(const Meshes& meshes, const Shutter& s, U width, U height) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f};
  v.frame_size = {8.f * float(width) / float(height), 8.f};
  std::vector<float> times;
  for (U k = 0; k < s.steps; ++k)
    if (s.only < 0 || int(k) == s.only) times.push_back(s.way * (float(k) + .5f) / float(s.steps));
  for (float t : s.pan ? times : std::vector{0.f}) {
    const float a = .12f * t;
    if (s.ortho) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, .6f * t, 0, -9, 1}, schema::Projection::Orthographic, 0, 8, .1f, 12000.f});
    else v.steps.push_back({{std::cos(a), 0, std::sin(a), 0, 0, 1, 0, 0, -std::sin(a), 0, std::cos(a), 0, 0, 0, -9, 1},
                            schema::Projection::Perspective, .9f, 0, .1f, 100.f});
  }
  b.view(v);
  if (s.dims) {
    scene::Lamp lamp;
    std::vector<scene::LampValue> each;
    for (U k = 0; k < s.steps; ++k) {
      const float left = 1 - float(k) / float(s.steps - 1);
      each.push_back(left > 0 ? scene::LampValue{{-.3f, .5f, 1}, {}, {1, .9f * left, .8f}, 6 * left} : scene::LampValue{});
    }
    lamp.value = scene::Within<scene::LampValue>::of(each);
    b.lamp(std::move(lamp));
  } else {
    b.light({{-.3f, -.5f, -1}, {1, .9f, .8f}, 3});
  }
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
  const auto overlays = [&] {
    if (s.overlay || s.moving_overlay)
      for (std::size_t k = 0; k < (s.moving_overlay ? times.size() : 1); ++k) {
        scene::Draw2 d;
        d.opacity = 1 - .01f * float(s.moving_overlay ? 8 * k / times.size() : 0);
        b.overlay_step({d});
      }
  };
  if (s.edges || s.beside) {
    // A box from its middle and half its sides, which goes up by `up` and right by `right` during the shutter.
    const auto box = [&](scene::Vec3 at, scene::Vec3 half, scene::Vec4 colour, float right = 0, float up = 0, bool glass = false) {
      scene::Draw3 d;
      d.mesh = meshes.cube;
      for (float t : times) d.model.push_back(scene::Mat4{half[0], 0, 0, 0, 0, half[1], 0, 0, 0, 0, half[2], 0, at[0] + right * t, at[1] + up * t, at[2], 1});
      if (right == 0 && up == 0) d.model.resize(1);
      d.domain = schema::RadiometricDomain::DisplayReferred;
      d.material = {colour, 0, .45f, {}};
      d.translucent = glass;
      b.draw3(d);
    };
    if (s.beside) {
      box({.6f, 0, 0}, {2.4f, 3, .1f}, {.95f, .95f, .9f, 1}, .6f);
      box({-1.325f, 0, 1}, {2, 3, .05f}, {.05f, .1f, .3f, .85f}, 0, 0, true);  // to 351.6 px across, just before a tile's end
      for (int k = 0; k < 9; ++k) box({0, -3.2f + .7f * float(k), 1.6f}, {4, .1f, .05f}, {.9f, .4f, .1f, 1}, 0, .7f);
      overlays();
      return b.finish();
    }
    for (const float side : {-1.f, 1.f}) {
      const bool bright = side < 0;
      box({side * 3.2f, 0, -1}, {2.8f, 3, .1f}, bright ? scene::Vec4{.95f, .95f, .9f, 1} : scene::Vec4{.02f, .02f, .03f, 1});
      box({side * 2.6f, 0, 1}, {1.8f, 2.2f, .05f}, bright ? scene::Vec4{.05f, .1f, .3f, .85f} : scene::Vec4{.9f, .95f, 1, .7f}, 0, 0, true);
      box({side * 2.4f, .8f, 1.4f}, {.5f, .4f, .1f}, bright ? scene::Vec4{.1f, .04f, .02f, 1} : scene::Vec4{.95f, .8f, .5f, 1}, .06f, .035f);
      for (int k = 0; k < 4; ++k)  // about a px wide, and at different places of it
        box({side * 2.6f, -.4f - .3307f * float(k), 1.2f}, {1.2f, .006f + .003f * float(k), .01f}, bright ? scene::Vec4{.1f, .04f, .02f, 1} : scene::Vec4{.95f, .8f, .5f, 1}, 0, .012f + .02f * float(k));
    }
    // Still, and at 640x360 from 128.5 to 207.5 px across and from 80.5 to 111.5 down: tiles that it fills but for half of
    // the pixels at their borders, so that these are all of the pane that the tiles see.
    box({-3.09944f, 1.71285f, 1.4f}, {.80545f, .31606f, .002f}, {.1f, .04f, .02f, 1});
    overlays();
    return b.finish();
  }
  put(meshes.cube, [](float) { return P{-3.2f, -1.6f, -.5f, .8f, .4f}; }, {.8f, .3f, .2f, 1});
  put(meshes.fan, [](float) { return P{-2.9f, .9f, .6f, 1.4f, .2f}; }, {.95f, .85f, .1f, 1}, !s.display);
  put(meshes.cube, [&](float t) { return P{1.2f + 1.1f * t, -.4f + .5f * t, .8f, .7f, .3f + s.turn * t}; }, {.2f, .7f, .4f, 1});
  put(meshes.cube, [](float t) { return P{7.6f - 1.8f * t, 2.3f, 0, .6f, .9f}; }, {.4f, .5f, .9f, 1});
  if (s.valued)
    for (const bool lit : {true, false}) {
      scene::Draw3 d;
      d.mesh = meshes.cube;
      d.model = {scene::Mat4{.5f, .2f, 0, 0, -.2f, .5f, .3f, 0, .1f, -.3f, .5f, 0, lit ? -5.f : -4.4f, lit ? 1.6f : -2.6f, .4f, 1}};
      d.domain = lit ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
      d.material = {{0, 0, 0, 1}, .1f, .45f, {}};
      d.color_by = scene::ValueColor{lit ? schema::SurfaceValue::Y : schema::SurfaceValue::X, -1, .7f,
                                     scene::make_stop_list({{0, {.9f, .1f, .1f, 1}}, {.4f, {.1f, .8f, .2f, 1}}, {1, {.2f, .3f, 1, 1}}},
                                                           schema::Interpolation::Linear, false)};
      b.draw3(d);
    }
  if (s.covered) put(meshes.cube, [](float) { return P{2.86f, .15f, -1.2f, .2f, .3f}; }, {.95f, .1f, .8f, 1});
  if (s.close) {
    put(meshes.cube, [](float t) { return P{1.5f + .1f * t, -1.8f, 2.f, .8f, 0}; }, {.9f, .9f, .9f, 1});
    put(meshes.cube, [](float t) { return P{-.5f + 2.6f * t, -1.9f, .9f, .4f, 0}; }, {.9f, .1f, .1f, 1});
  }
  if (s.covered_shape) {
    scene::Draw3 d;
    d.kind = scene::Draw3::Kind::Kernel;
    d.kernel = {meshes.ring, meshes.ring_outputs, 1, {}, 33, 17, {0, 1, 0, 1}};
    for (float t : times) d.kernel.params.push_back(.36f + .05f * t), d.model.push_back(scene::Mat4{.35f, 0, 0, 0, 0, .35f, 0, 0, 0, 0, .35f, 0, 2.86f, .05f + .2f * t, -1.2f, 1});
    d.domain = schema::RadiometricDomain::SceneReferred;
    d.material = {{.95f, .1f, .8f, 1}, .1f, .4f, {}};
    d.double_sided = true;
    b.draw3(d);
  }
  if (s.glass) {
    put(meshes.cube, [](float) { return P{-2.9f, -.5f, 1.6f, .8f, .3f}; }, {.5f, .5f, .7f, .4f}, !s.display_glass, true);
    put(meshes.cube, [](float t) { return P{-.2f + 1.3f * t, .9f, 1.7f, .6f, .3f + .8f * t}; }, {.9f, .5f, .2f, .45f}, !s.display_glass, true);
  }
  if (s.shapes)
    for (const auto& [x, y, z, glass, moves] : {std::tuple{1.f, -1.9f, 1.2f, false, true}, {2.6f, 1.1f, 1.8f, true, true}, {-3.f, 1.4f, 1.5f, false, false}}) {
      scene::Draw3 d;
      d.kind = scene::Draw3::Kind::Kernel;
      d.kernel = {meshes.ring, meshes.ring_outputs, 1, {}, 33, 17, {0, 1, 0, 1}};
      if (moves) for (float t : times) d.kernel.params.push_back(.4f + 1.5f * t);
      else d.kernel.params = {.4f};
      d.model = {scene::Mat4{1.3f, 0, 0, 0, 0, 1.f, .8f, 0, 0, -.8f, 1.f, 0, x, y, z, 1}};
      d.domain = schema::RadiometricDomain::SceneReferred;
      d.material = {{.3f, .6f, .8f, glass ? .5f : 1.f}, .1f, .4f, {}};
      d.double_sided = true;
      d.translucent = glass;
      b.draw3(d);
    }
  for (int k = 0; k < s.deep; ++k)
    put(meshes.cube, [k](float t) { return P{.2f + t, -1.5f, 1.5f, .9f - .8f * float(k) / 64, .2f}; }, {.4f, .8f, .9f, .04f}, true, true);
  if (s.cards) {
    const auto shape = [](float x) {
      scene::Draw2 d;
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 1, 1, 4}, {{x, 0}, {x + .5f, 0}, {x + .5f, .12f}, {x + .14f, .12f}, {x + .14f, .8f}, {x, .8f}}));
      d.transform = {1, 0, 0, 1, 0, 0};
      d.color = {.95f, .9f, .8f, 1};
      d.opacity = .9f;
      return d;
    };
    const auto card = [&](auto&& x) {
      std::vector<scene::Mat4> planes;
      for (float t : times) planes.push_back({1.2f, .2f, 0, 0, -.2f, 1.2f, 0, 0, 0, 0, 1, 0, x(t), .2f, 2.1f, 1});
      if (std::ranges::all_of(planes, [&](const auto& m) { return m == planes[0]; })) planes.resize(1);
      b.card(planes, schema::RadiometricDomain::DisplayReferred, {shape(0), shape(.65f)});
    };
    card([](float) { return -3.2f; });
    card([](float t) { return .6f + 1.2f * t; });
  }
  if (s.air) {
    using enum scene::Density::Kind;
    const auto air = [&](scene::Density::Kind kind, bool covers, scene::Vec3 colour, float amount, float a, auto&& at, scene::Vec3 size, bool shown = false) {
      scene::Density d;
      d.kind = kind, d.covers = covers, d.color = colour, d.amount = amount, d.shape = {a, 0};
      d.domain = shown ? schema::RadiometricDomain::DisplayReferred : schema::RadiometricDomain::SceneReferred;
      for (float t : times) {
        const scene::Vec3 p = at(s.air == 2 ? t : 0.f);
        scene::Pose q;
        q.turn = {size[0], 0, 0, 0, 0, size[1], 0, 0, 0, 0, size[2], 0, 0, 0, 0, 1};
        q.at = {p[0], p[1], p[2]};
        d.pose.push_back(q);
      }
      if (s.air == 1) d.pose.resize(1);
      static int number = 0; if (const char* e = std::getenv("PLD_ONLY_AIR")) if (number++ % 3 != std::atoi(e)) return;  // TEMP
      b.density(d);
    };
    air(Halo, false, {1.2f, .9f, .5f}, 1, .15f, [](float t) { return scene::Vec3{1.f - 1.2f * t, .4f, 1.f}; }, {1.6f, 1.6f, 1.6f}, s.shown_air);
    air(Ball, true, {.7f, .75f, .8f}, 1.4f, 0, [](float t) { return scene::Vec3{-1.8f + .8f * t, -.8f, 1.2f}; }, {1.5f, .9f, 1});
    air(Haze, true, {.4f, .45f, .5f}, .03f, 0, [](float) { return scene::Vec3{}; }, {1, 1, 1}, s.shown_air);
    scene::Density low;  // thickest at the ground
    low.kind = Haze, low.covers = true, low.color = {.5f, .4f, .3f}, low.amount = .15f, low.shape = {.6f, 0};
    scene::Pose up;
    up.turn = {1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1}, up.at = {0, -2.2, 0};
    low.pose = {up};
    b.density(low);
  }
  overlays();
  return b.finish();
}

}  // namespace palladion::render::view3d::raster_test
