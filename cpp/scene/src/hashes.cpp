#include "palladion/scene/hashes.h"

#include <algorithm>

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
  const bool shadowless = !d.casts_shadows && d.domain == schema::RadiometricDomain::SceneReferred;
  e.u8(d.translucent ? 1 : 0).u8(std::uint8_t(d.domain)).u8(std::uint8_t((d.double_sided ? 1 : 0) | (shadowless ? 2 : 0) | (d.glass ? 4 : 0)));
  if (const auto& c = d.color_by)  // absent: the bytes from before it
    e.u8(std::uint8_t(c->value)).f32(c->low).f32(c->high).hash(c->stops ? c->stops->hash : Hash{}).f32(c->share);
  if (d.color_by && d.color_by->value == schema::SurfaceValue::Formula) e.u32(d.color_by->output);
  if (!d.maps.empty()) {  // none: the bytes from before them. No SurfaceValue is 255
    e.u8(255).count(d.maps).f32(d.cut);
    for (const SurfaceMap& m : d.maps) {
      e.u8(std::uint8_t(m.kind)).hash(m.image).u8(std::uint8_t(m.wrap_u)).u8(std::uint8_t(m.wrap_v)).u8(m.uv_set);
      e.present(m.pixelated).present(m.alpha).f32(m.strength).raw(m.to_image.data(), sizeof(Affine2));
    }
  }
  if (const auto& l = d.lines)  // none: the bytes from before them, and no draw's go on with 254
    e.u8(254).u32(l->u).u32(l->v).f32s(l->color).f32(l->width).f32s(l->part);
  if (d.vertex_colors) e.u8(253);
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

namespace {

/// Suns of the real one's width that cast, and one even sky, all of them still.
bool usual_light(const Scene3& s) {
  const auto usual = [](const Lamp& l) {
    return l.kind == schema::LightKind::Directional && l.angular_size == float(ir::kSunAngularSize) && l.casts_shadows &&
           l.width == 0 && l.height == 0 && !l.two_sided && l.value.steps.empty();
  };
  const SkyValue& sky = s.sky.at(0);
  return std::all_of(s.lamps.begin(), s.lamps.end(), usual) && s.sky.steps.empty() && s.fill.dark() &&
         ir::same_light(sky, SkyValue{sky.overhead, sky.overhead, sky.overhead});
}

}  // namespace

Hash scene3_hash(const Scene3& s, Bytes* preimage) {
  const Hash draws =
      list2_hash(kDraw3ListDomain, s.draws.size(), [&](std::size_t i) -> const Hash& { return s.draws[i].leaf; });
  const Hash cards =
      list2_hash(kCardListDomain, s.cards.size(), [&](std::size_t i) -> const Hash& { return s.cards[i].leaf; });
  Encoder e(kScene3Domain, preimage);
  e.count(s.lamps);
  for (const Lamp& l : s.lamps) e.f32s(l.value.at(0).direction).f32s(l.value.at(0).color).f32(l.value.at(0).strength);
  e.f32s(s.sky.at(0).overhead);
  e.hash(draws).hash(cards);
  if (usual_light(s)) return e.done();  // the bytes from before the rest of it
  const std::size_t steps = light_steps(s).value_or(1);  // whoever takes light from outside asks this first
  e.u64(steps);
  for (std::size_t k = 0; k < steps; ++k) e.hash(light_step_hash(s, k));
  return e.done();
}

Hash light_step_hash(const Scene3& s, std::size_t step, Bytes* preimage) {
  Encoder e(kLightStepDomain, preimage);
  e.count(s.lamps);
  for (const Lamp& l : s.lamps) {
    const LampValue& v = l.value.at(step);
    e.u8(std::uint8_t(l.kind)).f32(l.angular_size).f32(l.width).f32(l.height).u8(l.two_sided ? 1 : 0).u8(l.casts_shadows ? 1 : 0);
    e.f32s(v.direction).f32s(v.place).f32s(v.color).f32(v.strength);
  }
  const SkyValue& sky = s.sky.at(step);
  e.f32s(sky.overhead).f32s(sky.horizon).f32s(sky.ground).f32s(s.fill.at(step).color);
  if (s.fill.at(step).lean != Vec3{}) e.f32s(s.fill.at(step).lean);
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

Hash sections_digest(const Hash& view, const Hash& scene3, std::span<const Hash> overlay_steps, Bytes* preimage,
                     schema::Look look, std::span<const std::shared_ptr<const ShaderCall>> effects) {
  Encoder e(kSectionsDomain, preimage);
  e.hash(view).hash(scene3).count(overlay_steps).hashes(overlay_steps);
  if (look != schema::Look::Film || !effects.empty()) e.u8(std::uint8_t(look));
  if (!effects.empty()) {
    e.count(effects);
    for (const auto& c : effects) e.hash(c ? c->hash : Hash{});
  }
  return e.done();
}

Hash shader_program_hash(const Hash& source, std::string_view type_name, const Hash& module, std::string_view compiler,
                         Bytes* preimage) {
  Encoder e(kShaderProgramDomain, preimage);
  e.hash(source).count(type_name).raw(type_name.data(), type_name.size());
  e.hash(module).count(compiler).raw(compiler.data(), compiler.size());
  return e.done();
}

std::uint32_t shader_seed(const Hash& source, std::string_view type_name, Bytes* preimage) {
  Encoder e(kShaderSeedDomain, preimage);
  e.hash(source).count(type_name).raw(type_name.data(), type_name.size());
  const Hash h = e.done();
  return std::uint32_t(h.bytes[0]) | std::uint32_t(h.bytes[1]) << 8 | std::uint32_t(h.bytes[2]) << 16 | std::uint32_t(h.bytes[3]) << 24;
}

Hash shader_call_hash(const ShaderCall& c, Bytes* preimage) {
  Encoder e(kShaderCallDomain, preimage);
  e.u8(std::uint8_t(c.point)).hash(c.program).count(c.values);
  for (const std::uint32_t v : c.values) e.u32(v);
  e.count(c.textures);
  for (const ShaderCall::Texture& t : c.textures) e.present(bool(t.made)).hash(t.made ? t.made->hash : t.image);
  e.count(c.samplers);
  for (const ShaderCall::Sampler& s : c.samplers) e.present(s.smooth).u8(std::uint8_t(s.u)).u8(std::uint8_t(s.v));
  if (c.point == schema::ShaderPoint::DataTexel) e.u8(std::uint8_t(c.format)).u32(c.width).u32(c.height);
  if (c.point == schema::ShaderPoint::FrameFilter) e.u8(std::uint8_t(c.reach_unit)).f32(c.reach);
  return e.done();
}

Hash around_hash(const Around& a, Bytes* preimage) {
  Encoder e(kAroundDomain, preimage);
  e.count(a.keys);
  for (const KeyView& k : a.keys) e.hash(k.seen->digest).f32s(k.origin);
  e.f32(a.weight).count(a.still).raw(a.still.data(), a.still.size()).f32(a.reach).count(a.moving);
  for (const Around::Box& b : a.moving) e.u32(b.draw).f32s(b.lo).f32s(b.hi).f32(b.loose);
  return e.done();
}

Hash digest_with(const Hash& sections, const Around& a, Bytes* preimage) {
  Encoder e(kLitAroundDomain, preimage);
  e.hash(sections).hash(a.hash);
  return e.done();
}

}  // namespace palladion::scene
