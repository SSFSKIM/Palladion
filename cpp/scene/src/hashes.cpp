#include "palladion/scene/hashes.h"

#include "palladion/scene/encoder.h"
#include "palladion/scene/leaf4.h"

namespace palladion::scene {

static_assert(sizeof(Vec2) == 8 && sizeof(Mat4) == 64, "points and matrices are hashed as stored");

Hash path32_hash(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Bytes* preimage) {
  Encoder e(kPath32Domain, preimage);
  e.count(verbs).raw(verbs.data(), verbs.size());
  e.count(points).raw(points.data(), points.size() * sizeof(Vec2));
  return e.done();
}

namespace {

/// draw2.v2's parts after the domain, into `e`.
void draw2_parts(Encoder& e, const Draw2& d) {
  e.u8(std::uint8_t(d.geometry.kind)).hash(d.geometry.hash).u8(std::uint8_t(d.place));
  switch (d.place) {
    case Place::InView:
      e.raw(d.placement.data(), sizeof d.placement);
      break;
    case Place::Own:
      e.f32s(d.transform).f32s(d.scene_map ? *d.scene_map : Affine2{});
      break;
    default:
      e.f32s(d.transform);
      break;
  }
  e.u8(std::uint8_t(d.fill_rule));
  e.present(d.stroke.has_value());
  if (d.stroke) {
    if (d.place == Place::InView)
      e.raw(&d.width_in_view, sizeof d.width_in_view);
    else
      e.f32(d.stroke->width);
    e.u8(std::uint8_t(d.stroke->join)).u8(std::uint8_t(d.stroke->cap)).f32(d.stroke->miter_limit);
  }
  e.u8(paint_byte(d)).f32s(d.color).f32(d.opacity);
  if (d.gradient) {
    const Gradient& g = *d.gradient;
    e.hash(g.stops ? g.stops->hash : Hash{}).u8(std::uint8_t(g.spread));
    e.raw(g.place.data(), sizeof g.place).raw(g.from.data(), sizeof g.from).raw(g.to.data(), sizeof g.to);
    e.raw(&g.from_radius, sizeof g.from_radius).raw(&g.to_radius, sizeof g.to_radius);
  }
  if (d.picture) {
    const PictureUse& u = *d.picture;
    e.hash(u.soft ? u.soft->hash : u.image).u8(picture_byte(u)).raw(u.place.data(), sizeof u.place);
  }
}

void groups_parts(Encoder& e, std::span<const DrawGroup> groups) {
  e.count(groups);
  for (const auto& [first, last, mask_first, mask, clipped, isolate, blend, opacity] : groups)  // each field by name
    e.u32(first).u32(last).u32(mask_first).u8(std::uint8_t(mask)).present(clipped).present(isolate).u8(std::uint8_t(blend)).f32(opacity);
}

}  // namespace

Bytes draw2_encoding(const Draw2& d) {
  Bytes tap;
  Encoder e(kDraw2Domain, &tap);
  draw2_parts(e, d);
  e.done();
  tap.erase(tap.begin(), tap.begin() + std::ptrdiff_t(8 + kDraw2Domain.size()));
  return tap;
}

Hash draw2_hash(const Draw2& d, Bytes* preimage) {
  Encoder e(kDraw2Domain, preimage);
  draw2_parts(e, d);
  return e.done();
}

Hash picture_content_hash(const PictureContent& c, Bytes* preimage) {
  Encoder e(kPictureContentDomain, preimage);
  groups_parts(e, c.groups);
  e.hash(draw2_list_hash(kDraw2ListDomain, c.draws.size(),
                         [&](std::size_t r, std::uint8_t* out) { return encode_draw2(c.draws[r], out); }));
  return e.done();
}

Hash soft_picture_hash(const SoftPicture& p, Bytes* preimage) {
  Encoder e(kSoftPictureDomain, preimage);
  e.hash(p.content ? p.content->hash : Hash{}).raw(p.sigma.data(), sizeof p.sigma).u8(std::uint8_t(p.light)).present(p.alpha);
  return e.done();
}

Hash stop_list_hash(const StopList& l, Bytes* preimage) {
  Encoder e(kStopListDomain, preimage);
  e.u8(std::uint8_t(l.interpolation)).u8(l.premultiplied ? 1 : 0).count(l.stops);
  for (const GradientStop& s : l.stops) e.f32(s.place).f32s(s.color);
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
  return draw2_list_hash(kCardContentDomain, draws.size(),
                         [&](std::size_t r, std::uint8_t* out) { return encode_draw2(draws[r], out); }, preimage);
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
  const Hash draws =
      list2_hash(kDraw3ListDomain, s.draws.size(), [&](std::size_t i) -> const Hash& { return s.draws[i].leaf; });
  const Hash cards =
      list2_hash(kCardListDomain, s.cards.size(), [&](std::size_t i) -> const Hash& { return s.cards[i].leaf; });
  Encoder e(kScene3Domain, preimage);
  e.count(s.lights);
  for (const Light& l : s.lights) e.f32s(l.direction).f32s(l.color).f32(l.illuminance);
  e.f32s(s.environment);
  e.hash(draws).hash(cards);
  return e.done();
}

Hash overlay_list_hash(std::span<const Draw2* const> draws, Bytes* preimage) {
  return draw2_list_hash(kDraw2ListDomain, draws.size(),
                         [&](std::size_t r, std::uint8_t* out) { return encode_draw2(*draws[r], out); }, preimage);
}

Hash overlay_step_hash(const std::optional<OverlayHeader>& header, const Hash& list, Bytes* preimage,
                       const std::optional<Vec3>& base, std::span<const DrawGroup> groups) {
  Encoder e(kOverlayStepDomain, preimage);
  e.u8(std::uint8_t((header ? 1 : 0) | (base ? 2 : 0) | (groups.empty() ? 0 : 4)));
  if (header) e.raw(header->transform.data(), sizeof header->transform).raw(&header->stroke_scale, sizeof(double));
  if (base) e.f32s(*base);
  if (!groups.empty()) groups_parts(e, groups);
  e.hash(list);
  return e.done();
}

Hash list_root(std::string_view domain, std::uint64_t leaves, std::span<const Hash> groups, Bytes* preimage) {
  Encoder e(domain, preimage);
  e.u64(leaves).count(groups).hashes(groups);
  return e.done();
}

Hash sections_digest(const Hash& view, const Hash& scene3, std::span<const Hash> overlay_steps, Bytes* preimage) {
  Encoder e(kSectionsDomain, preimage);
  e.hash(view).hash(scene3).count(overlay_steps).hashes(overlay_steps);
  return e.done();
}

}  // namespace palladion::scene
