// Small frames for the tests of rays.h.
#pragma once
#include "cast.h"
#include "meshes.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::rays::test {

using view3d::raster_test::Meshes;

inline const Meshes& meshes() {
  static const Meshes m;
  return m;
}
inline regions::ResourceFn resources() {
  return [](const ir::Hash& h) { return meshes()(h); };
}

inline scene::Mat4 at(float x, float z = 0) { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, z, 1}; }
inline scene::Draw3 draw(const ir::Hash& mesh, std::vector<scene::Mat4> model, bool translucent = false) {
  scene::Draw3 d;
  d.mesh = mesh;
  d.model.assign(model.begin(), model.end());
  d.domain = schema::RadiometricDomain::SceneReferred;
  d.material.base_color = {.5f, .5f, .5f, translucent ? .25f : 1.f};
  d.translucent = translucent;
  d.casts_shadows = true;
  return d;
}
inline scene::Draw3 ring(U steps, float fast = .1f, U around = 33, U along = 17) {
  scene::Draw3 d = draw({}, {at(0, 3)});
  d.kind = scene::Draw3::Kind::Kernel;
  d.kernel = {meshes().ring, meshes().ring_outputs, 1, {}, around, along, {0, 1, 0, 1}};
  for (U k = 0; k < steps; ++k) d.kernel.params.push_back(fast * float(k));
  return d;
}
/// One that is over clusters where the device has them, its grid no whole number of them; or with holes.
inline scene::Draw3 dense_ring(U steps, float fast = .1f, bool torn = false, bool translucent = false, U around = 643, U along = 211) {
  scene::Draw3 d = ring(steps, fast, around, along);
  if (torn) d.kernel.kernel = meshes().torn, d.kernel.outputs = meshes().torn_outputs, d.kernel.domain = {.25f, 1.25f, 0, 1};  // begins in a hole
  d.translucent = translucent, d.material.base_color[3] = translucent ? .25f : 1.f;
  return d;
}
struct Look {
  float camera = 0, fill = .1f;
};
inline std::shared_ptr<const scene::FrameDescription> frame(std::vector<scene::Draw3> draws, Look look = {}) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  v.steps = {{at(look.camera, -9), schema::Projection::Perspective, .9f, 0, .1f, 100}};
  b.view(v);
  b.environment({look.fill, look.fill, look.fill});
  for (auto& d : draws) b.draw3(std::move(d));
  return b.finish();
}
inline std::shared_ptr<const exprnodes::Package> formulas(const std::shared_ptr<const scene::FrameDescription>& d) {
  return exprnodes::Package::open(resources(), exprnodes::surfaces_of({&d, 1}));
}

}  // namespace palladion::render::rays::test
