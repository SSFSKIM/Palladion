#include "palladion/scene/hashes.h"

#include "palladion/scene/encoder.h"

namespace palladion::scene {

static_assert(sizeof(Vec2) == 8 && sizeof(Mat4) == 64, "points and matrices are hashed as stored");

Hash path32_hash(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Bytes* preimage) {
  Encoder e(kPath32Domain, preimage);
  e.count(verbs).raw(verbs.data(), verbs.size());
  e.count(points).raw(points.data(), points.size() * sizeof(Vec2));
  return e.done();
}

Hash draw2_leaf(const Draw2& d, Bytes* preimage) {
  Encoder e(kDraw2Domain, preimage);
  e.u8(std::uint8_t(d.geometry.kind)).hash(d.geometry.hash).f32s(d.transform);
  e.present(d.scene_map.has_value());
  if (d.scene_map) e.f32s(*d.scene_map);
  e.u8(std::uint8_t(d.fill_rule));
  e.present(d.stroke.has_value());
  if (d.stroke) e.f32(d.stroke->width).u8(std::uint8_t(d.stroke->join)).u8(std::uint8_t(d.stroke->cap)).f32(d.stroke->miter_limit);
  e.u8(std::uint8_t(d.paint)).f32s(d.color).f32(d.opacity);
  return e.done();
}

Hash draw3_leaf(const Draw3& d, Bytes* preimage) {
  Encoder e(kDraw3Domain, preimage);
  e.u8(std::uint8_t(d.kind));
  if (d.kind == Draw3::Kind::Mesh) {
    e.hash(d.mesh);
  } else {
    const Kernel& k = d.kernel;
    e.hash(k.kernel);
    e.count(k.outputs);
    for (std::uint32_t o : k.outputs) e.u32(o);
    e.u32(k.leaf_count);
    e.count(k.params).raw(k.params.data(), 4 * k.params.size());
    e.u32(k.u_samples).u32(k.v_samples).f32s(k.domain);
  }
  e.count(d.model).raw(d.model.data(), sizeof(Mat4) * d.model.size());
  const Material& m = d.material;
  e.f32s(m.base_color).f32(m.metalness).f32(m.roughness).f32s(m.emission);
  e.u8(d.translucent ? 1 : 0).u8(std::uint8_t(d.domain)).u8(d.double_sided ? 1 : 0);
  return e.done();
}

Hash card_content_hash(std::span<const Draw2> draws, Bytes* preimage) {
  Encoder e(kCardContentDomain, preimage);
  e.count(draws);
  for (const Draw2& d : draws) e.hash(d.leaf);
  return e.done();
}

Hash card_leaf(const Card& c, Bytes* preimage) {
  Encoder e(kCardDomain, preimage);
  e.count(c.plane).raw(c.plane.data(), sizeof(Mat4) * c.plane.size());
  e.u8(std::uint8_t(c.domain)).hash(c.content ? c.content->hash : Hash{});
  return e.done();
}

Hash view_hash(const View& v, Bytes* preimage) {
  Encoder e(kViewDomain, preimage);
  e.f32s(v.background).f32s(v.frame_size).f32(v.exposure_ev100);
  e.count(v.steps);
  for (const CameraStep& s : v.steps)
    e.f32s(s.view_from_world).u8(std::uint8_t(s.projection)).f32(s.vertical_fov).f32(s.ortho_height).f32(s.near).f32(s.far);
  return e.done();
}

Hash scene3_hash(const Scene3& s, Bytes* preimage) {
  Encoder e(kScene3Domain, preimage);
  e.count(s.lights);
  for (const Light& l : s.lights) e.f32s(l.direction).f32s(l.color).f32(l.illuminance);
  e.f32s(s.environment);
  e.count(s.draws);
  for (const Draw3& d : s.draws) e.hash(d.leaf);
  e.count(s.cards);
  for (const Card& c : s.cards) e.hash(c.leaf);
  return e.done();
}

Hash overlay_step_hash(std::span<const Draw2* const> draws, Bytes* preimage) {
  Encoder e(kOverlayStepDomain, preimage);
  e.count(draws);
  for (const Draw2* d : draws) e.hash(d->leaf);
  return e.done();
}

Hash sections_digest(const Hash& view, const Hash& scene3, std::span<const Hash> overlay_steps, Bytes* preimage) {
  Encoder e(kSectionsDomain, preimage);
  e.hash(view).hash(scene3).count(overlay_steps);
  for (const Hash& h : overlay_steps) e.hash(h);
  return e.done();
}

}  // namespace palladion::scene
