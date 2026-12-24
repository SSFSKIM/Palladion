// Small frames whose shadows have a closed form: a floor, a plate above it, a lamp above that, seen from straight above.
#pragma once
#include <array>

#include "meshes.h"
#include "palladion/render/exprnodes/package.h"
#include "world.h"

namespace palladion::render::shadows::test {

inline const view3d::raster_test::Meshes& meshes() {
  static const view3d::raster_test::Meshes m;
  return m;
}
inline regions::ResourceFn resources() {
  return [](const ir::Hash& h) { return meshes()(h); };
}
inline std::shared_ptr<const exprnodes::Package> formulas(const std::shared_ptr<const scene::FrameDescription>& d) {
  return exprnodes::Package::open(resources(), exprnodes::surfaces_of({&d, 1}));
}

/// A box by its middle and half sizes.
struct Box {
  std::array<float, 3> at, half;
  float alpha = 1;
  bool casts = true;
  float speed = 0, rise = 0;  // along x and z, metres in the shutter
};
inline scene::Draw3 box(const Box& b, U steps = 1) {
  scene::Draw3 d;
  const auto along = [&](float v, U k) { return v * (float(k) + .5f) / float(steps); };
  d.mesh = meshes().cube;
  for (U k = 0; k < (b.speed != 0 || b.rise != 0 ? steps : 1); ++k)
    d.model.push_back(scene::Mat4{b.half[0], 0, 0, 0, 0, b.half[1], 0, 0, 0, 0, b.half[2], 0, b.at[0] + along(b.speed, k), b.at[1], b.at[2] + along(b.rise, k), 1});
  d.domain = schema::RadiometricDomain::SceneReferred;
  d.material.base_color = {.5f, .5f, .5f, b.alpha};
  d.translucent = b.alpha < 1;
  d.casts_shadows = b.casts;
  return d;
}
inline scene::Lamp sun(scene::Vec3 to, float angle, float lux = 3) {
  scene::Lamp l;
  l.angular_size = angle;
  l.value.values = {{to, {}, {1, 1, 1}, lux}};
  return l;
}
/// A panel at `height` over the origin that shines down.
inline scene::Lamp panel(float height, float width, float depth, float x = 0) {
  scene::Lamp l;
  l.kind = schema::LightKind::Rectangle;
  l.angular_size = 0;
  l.width = width, l.height = depth;
  l.value.values = {{{}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, height, 1}, {1, 1, 1}, 100}};
  return l;
}
/// Seen from straight above by an orthographic camera `tall` metres high, whose rows run along -y.
inline std::shared_ptr<const scene::FrameDescription> above(const std::vector<scene::Draw3>& draws, const std::vector<scene::Lamp>& lamps, float tall = 2) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  scene::CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -20, 1};
  c.projection = schema::Projection::Orthographic;
  c.ortho_height = tall, c.near = .1f, c.far = 100;
  v.steps = {c};
  b.view(v);
  for (const auto& l : lamps) b.lamp(l);
  for (auto d : draws) b.draw3(std::move(d));
  return b.finish();
}
/// Where a pixel's middle is on such a picture's floor.
inline std::array<double, 2> place(const Ask& ask, U x, U y, float tall = 2) {
  const double pixel = tall / ask.height;
  return {(x + .5 - ask.width / 2.) * pixel, (ask.height / 2. - y - .5) * pixel};
}

/// The share of a lamp's light at a point of the floor z = 0, summed over its points in double: `through` gives what is left
/// on the way from the point to one of the lamp's.
template <class F>
double summed(const CastLamp& l, std::array<double, 2> at, F&& through, int side = 256) {
  double got = 0, all = 0;
  for (int j = 0; j < side; ++j)
    for (int i = 0; i < side; ++i) {
      const double a = (2 * i + 1.) / side - 1, b = (2 * j + 1.) / side - 1;
      if (l.kind == 0 && a * a + b * b > 1) continue;
      double d[3], weight;
      for (int k = 0; k < 3; ++k) d[k] = l.u[k] * a * l.half_u + l.v[k] * b * l.half_v;
      if (l.kind == 0) {
        for (int k = 0; k < 3; ++k) d[k] -= l.away[k];
        weight = d[2] / std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
      } else {
        d[0] += l.at[0] - at[0], d[1] += l.at[1] - at[1], d[2] += l.at[2];
        const double square = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        weight = d[2] * std::abs(d[0] * l.away[0] + d[1] * l.away[1] + d[2] * l.away[2]) / (square * square);
      }
      all += weight, got += weight * through(d);
    }
  return got / all;
}
/// What a way from the floor's point at `at` meets of thin plates, each with two sides that take their part.
inline double left(const std::vector<Box>& plates, std::array<double, 2> at, const double (&d)[3]) {
  double out = 1;
  for (const Box& p : plates) {
    const double t = p.at[2] / d[2];
    if (std::abs(at[0] + d[0] * t - p.at[0]) < p.half[0] && std::abs(at[1] + d[1] * t - p.at[1]) < p.half[1]) out *= (1 - p.alpha) * (1 - p.alpha);
  }
  return out;
}

}  // namespace palladion::render::shadows::test
