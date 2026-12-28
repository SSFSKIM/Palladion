// Frames of a shutter of `steps` steps for the tests of engine.shutter: a room of still draws, a cube that crosses it,
// turning, and one that comes in from outside the frame.
#pragma once
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {

struct Shutter {
  U steps = 8;  // each in the middle of its part of the shutter
  U overlays = 0;         // of `moving_overlay`, where they are not as many as the steps
  int only = -1;          // one step alone, as a held frame at that instant has it
  float way = 1;          // of the motion below
  float from = 0, to = 1;  // the part of the shutter that the steps are of
  bool display = false;   // one still draw is display-referred
  bool pan = false;       // the camera turns, and everything moves
  bool overlay = false, moving_overlay = false;  // the latter another one in each eighth of the shutter, however many steps
  bool glass = false;     // a transparent cube that stands still over the still draws, and one that crosses, turning
  bool display_glass = false;  // they are display-referred
  bool cards = false;     // a card of two shapes that stands still, and one that crosses
  bool wall = false;      // right behind them, in their plane, a still wall
  bool shapes = false;    // two surfaces given as a formula that change their shape, one of them transparent, and a still one
  int deep = 0;           // so many more transparent cubes, one inside another, that cross
  float turn = 1.2f;      // radians, times `way`, of the crossing cube
  bool covered = false;   // a small still cube that the crossing one, going twice as far, hides in both views, not at its ends
  bool covered_shape = false;  // a small surface there that changes its shape and moves
  bool ortho = false;     // an orthographic camera with a long range, whose `pan` goes sideways: all of it moves alike
  bool upward = false;    // or down, and all of it goes up
  bool valued = false;    // two still draws coloured by value, a lit cube by its height and a display-referred one by x
  bool dims = false;      // another light, from the front, that goes out over the shutter and changes its colour
  bool close = false;     // a slow wall, and right behind it a fast cube
  bool edges = false;     // nothing but solid things that creep past panes: a dark pane over a bright ground, a bright one over a dark
  bool ground = false;    // nothing but a still wall that fills the picture, with small cubes on it
  bool wires = false;     // nothing but upright and level wires, .8 to 2.2 px thick at 1080 rows, that cross a still wall slantwise
  bool together = false;  // and the wall goes with them, but for 2 px: so near that they count as one motion, and too far to be read as one
  bool fence = false;     // nothing but rows of upright bars .7 to 2.3 px thick at 1080 rows and 4 to .36 px apart, and a wall behind, that all go by about as fast
  bool sends = false;     // and they send that light, brighter, under the look; the bars go sideways by about their distance
  bool beside = false;    // a bright wall that goes right, from behind a dark still pane to beside it, and bars before both that go up
  bool veils = false;     // nothing but bright still bars, and three see-through boxes before them that cross each other
  bool ring_veil = false;  // and a see-through surface that changes its shape as it goes another way
  bool haze = false;      // mist in the air
  int appears = 0;        // nothing but a wall and what is hidden by a scale of 0: a line that is drawn on (1), or is complete in the shutter's midst (2); or a thing that shrinks to nothing in it (3)
};

inline std::shared_ptr<const scene::FrameDescription> shutter_frame(const Meshes& meshes, const Shutter& s, U width, U height) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {.13f, .27f, .41f};
  v.frame_size = {8.f * float(width) / float(height), 8.f};
  std::vector<float> times;
  for (U k = 0; k < s.steps; ++k)
    if (s.only < 0 || int(k) == s.only) times.push_back(s.way * (s.from + (s.to - s.from) * (float(k) + .5f) / float(s.steps)));
  for (float t : s.pan || s.fence ? times : std::vector{0.f}) {
    const float a = .12f * t;
    if (s.fence) {  // 2 px right and 3.6 down, or .9 left and .7 up
      const float right = (s.sends ? -.9f : 2) * t / 1118, down = (s.sends ? -.7f : 3.6f) * t / 1118;
      v.steps.push_back({{1, 0, right, 0, 0, 1, -down, 0, -right, down, 1, 0, 9 * right, -9 * down, -9, 1}, schema::Projection::Perspective, .9f, 0, .1f, 100.f});
    } else if (s.ortho) v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, s.upward ? 0 : .6f * t, s.upward ? -.6f * t : 0, -9, 1}, schema::Projection::Orthographic, 0, 8, .1f, 12000.f});
    else v.steps.push_back({{std::cos(a), 0, std::sin(a), 0, 0, 1, 0, 0, -std::sin(a), 0, std::cos(a), 0, 0, 0, -9, 1},
                            schema::Projection::Perspective, .9f, 0, .1f, 100.f});
  }
  b.view(v);
  if (s.haze) b.density({scene::Density::Kind::Haze, true, schema::RadiometricDomain::SceneReferred, {.4f, .5f, .7f}, .04f, {}, {{}}, {}});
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
      for (std::size_t k = 0, n = !s.moving_overlay ? 1 : s.overlays ? s.overlays : times.size(); k < n; ++k) {
        scene::Draw2 d;
        d.opacity = 1 - .01f * float(8 * k / n);
        b.overlay_step({d});
      }
  };
  if (s.fence) {
    const auto shown = [&](const ir::Hash& mesh, const std::vector<scene::Mat4>& model, scene::Vec4 colour) {
      scene::Draw3 d;
      d.mesh = mesh;
      d.model.assign(model.begin(), model.end());
      d.domain = s.sends ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
      d.material = s.sends ? scene::Material{{0, 0, 0, 1}, 0, 1, {4 * colour[0] * colour[0], 4 * colour[1] * colour[1], 4 * colour[2] * colour[2]}} : scene::Material{colour, 0, .45f, {}};
      d.double_sided = true;
      b.draw3(d);
    };
    std::vector<scene::Mat4> goes;  // the camera goes past them: the nearest bars go 3.7 px less to the right
    for (float t : times) goes.push_back({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -.09f * t, .022f * t, -18, 1});
    shown(meshes.fence, goes, {.3f, .16f, .1f, 1});
    shown(meshes.cube, {scene::Mat4{90, 0, 0, 0, 0, 60, 0, 0, 0, 0, .1f, 0, 0, 0, -86, 1}}, {.95f, .65f, .3f, 1});
    overlays();
    return b.finish();
  }
  if (s.edges || s.beside || s.wires || s.appears || s.veils) {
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
    if (s.wires) {
      box({0, 0, -.02f}, {16, 10, .01f}, {.05f, .07f, .12f, 1}, s.together ? .25f : 0, s.together ? .25f : 0);
      for (int k = 0; k < 8; ++k) {
        const float half = (.4f + .1f * float(k)) / 135;
        box({-3, -3.1f + .7713f * float(k), .2f}, {2.5f, half, .001f}, {.95f, .85f, .5f, 1}, s.together ? .262f : .13f, s.together ? .262f : .37f);
        box({1.1f + .7713f * float(k), 0, .1f}, {half, 3, .001f}, {.6f, .8f, .95f, 1}, s.together ? .262f : .37f, s.together ? .262f : .13f);
      }
      overlays();
      return b.finish();
    }
    if (s.appears) {
      // From its start on, as large as `size` says at an instant: twice `half` times it, slantwise.
      const auto from = [&](scene::Vec3 start, scene::Vec3 half, scene::Vec4 colour, auto&& size) {
        scene::Draw3 d;
        d.mesh = meshes.cube;
        for (float t : times) {
          const scene::Vec3 by = size(t);
          const float x = half[0] * by[0], y = half[1] * by[1], z = half[2] * by[2];
          d.model.push_back(scene::Mat4{.9f * x, .436f * x, 0, 0, -.436f * y, .9f * y, 0, 0, 0, 0, z, 0, start[0] + .9f * x, start[1] + .436f * x, start[2], 1});
        }
        d.domain = schema::RadiometricDomain::DisplayReferred;
        d.material = {colour, 0, .45f, {}};
        b.draw3(d);
      };
      const auto all = [](bool there) { return there ? scene::Vec3{1, 1, 1} : scene::Vec3{}; };
      constexpr float kLong = .3f;  // of a stretch, as python's Curve3D(points) has them: whole, or as long as the line has come
      box({0, 0, -.5f}, {16, 10, .1f}, {.05f, .07f, .12f, 1});
      if (s.appears == 3) {  // the matrix without a size says where it goes
        put(meshes.cube, [](float t) { return P{3, 1.6f, 0, std::max(0.f, .5f * (1 - t / .8f)), .4f}; }, {.6f, .8f, .95f, 1}, false);
        overlays();
        return b.finish();
      }
      const bool complete = s.appears == 2;
      const auto end = [&](float t) { return complete ? (t < .62f ? 2.514f + .3f * t : 9.f) : .8f + .7f * t; };
      for (int k = 0; k < 9; ++k)
        from({-3 + .9f * kLong * float(k), -2 + .436f * kLong * float(k), 0}, {kLong / 2, .05f, .05f}, {.95f, .85f, .5f, 1}, [&](float t) {
          const float part = std::min((end(t) - kLong * float(k)) / kLong, 1.f);
          return part > 0 && end(t) < 9 ? scene::Vec3{part, 1, 1} : scene::Vec3{};
        });
      from({-3, -2, 0}, {kLong * 4.5f, .05f, .05f}, {.95f, .85f, .5f, 1}, [&](float t) { return all(end(t) >= 9); });
      overlays();
      return b.finish();
    }
    if (s.veils) {
      box({0, 0, -.2f}, {16, 10, .01f}, {.03f, .04f, .08f, 1});
      for (int k = 0; k < 12; ++k) box({-3.85f + .7f * float(k), 0, 0}, {.05f, 2.6f, .01f}, {.95f, .9f, .7f, 1});
      put(meshes.cube, [](float t) { return P{-1.4f + 1.1f * t, .5f, 1, 1.1f, .1f}; }, {.9f, .4f, .2f, .5f}, true, true);
      put(meshes.cube, [](float t) { return P{.7f, -1 + .9f * t, 1.9f, .8f, .5f}; }, {.2f, .6f, .9f, .45f}, true, true);
      box({1.f, .3f, 2.9f}, {.7f, .5f, .05f}, {.2f, .8f, .3f, .4f}, -1.f, .3f, true);
      if (s.ring_veil) {
        scene::Draw3 d;
        d.kind = scene::Draw3::Kind::Kernel;
        d.kernel = {meshes.ring, meshes.ring_outputs, 1, {}, 33, 17, {0, 1, 0, 1}};
        for (float t : times) d.kernel.params.push_back(.4f + .6f * t), d.model.push_back(scene::Mat4{1.1f, 0, 0, 0, 0, 1.1f, 0, 0, 0, 0, 1.1f, 0, -1.2f - .8f * t, -.4f + .5f * t, 2.4f, 1});
        d.domain = schema::RadiometricDomain::SceneReferred;
        d.material = {{.8f, .3f, .7f, .5f}, .1f, .4f, {}};
        d.double_sided = true, d.translucent = true;
        b.draw3(d);
      }
      overlays();
      return b.finish();
    }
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
  if (s.ground) {
    scene::Draw3 d;
    d.mesh = meshes.cube;
    d.model = {scene::Mat4{16, 0, 0, 0, 0, 10, 0, 0, 0, 0, .1f, 0, 0, 0, -2, 1}};
    d.domain = schema::RadiometricDomain::DisplayReferred;
    d.material = {{.08f, .1f, .16f, 1}, 0, .45f, {}};
    b.draw3(d);
    for (int y = -9; y <= 9; ++y)
      for (int x = -16; x <= 16; ++x)
        put(meshes.cube, [=](float) { return P{.8f * float(x) + .3f * float(y % 3), .7f * float(y), 0, .18f, .2f * float(x + y)}; }, {.95f, .5f + .1f * float(x % 5), .5f - .05f * float(y), 1}, false);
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
    const float z = s.wall ? 2.f : 2.1f;
    if (s.wall) {
      scene::Draw3 d;
      d.mesh = meshes.cube;
      d.model = {scene::Mat4{4, 0, 0, 0, 0, 1.5f, 0, 0, 0, 0, .5f, 0, -.5f, .5f, 1.5f, 1}};
      d.domain = schema::RadiometricDomain::DisplayReferred;
      d.material = {{.1f, .3f, .2f, 1}, 0, .45f, {}};
      b.draw3(d);
    }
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
      for (float t : times) planes.push_back({1.2f, .2f, 0, 0, -.2f, 1.2f, 0, 0, 0, 0, 1, 0, x(t), .2f, z, 1});
      if (std::ranges::all_of(planes, [&](const auto& m) { return m == planes[0]; })) planes.resize(1);
      b.card(planes, schema::RadiometricDomain::DisplayReferred, {shape(0), shape(.65f)});
    };
    card([](float) { return -3.2f; });
    card([](float t) { return .6f + 1.2f * t; });
  }
  overlays();
  return b.finish();
}

}  // namespace palladion::render::view3d::raster_test
