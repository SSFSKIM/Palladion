#include "palladion/scene/hashes.h"

#include <algorithm>

#include "palladion/eval/tables.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/leaf4.h"

namespace palladion::scene {

static_assert(sizeof(Vec2) == 8 && sizeof(Mat4) == 64, "points and matrices are hashed as stored");

Hash path32_hash(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Bytes* preimage, std::span<const float> widths) {
  Encoder e(kPath32Domain, preimage);
  e.count(verbs).raw(verbs.data(), verbs.size());
  e.count(points).raw(points.data(), points.size() * sizeof(Vec2));
  if (!widths.empty()) e.count(widths).raw(widths.data(), widths.size_bytes());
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
  e.u8(rule_byte(d));
  e.present(d.stroke.has_value());
  if (d.stroke) {
    if (d.place == Place::InView)
      e.raw(&d.width_in_view, sizeof d.width_in_view);
    else
      e.f32(d.stroke->width);
    e.u8(std::uint8_t(d.stroke->join)).u8(std::uint8_t(d.stroke->cap)).f32(d.stroke->miter_limit);
  }
  e.u8(paint_byte(d)).f32s(d.color).f32(d.opacity);
  if (d.brightness != 1) e.f32(d.brightness);
  if (d.gradient) {
    const Gradient& g = *d.gradient;
    e.hash(g.stops ? g.stops->hash : Hash{}).u8(spread_byte(g));
    e.raw(g.place.data(), sizeof g.place).raw(g.from.data(), sizeof g.from).raw(g.to.data(), sizeof g.to);
    e.raw(&g.from_radius, sizeof g.from_radius).raw(&g.to_radius, sizeof g.to_radius);
    if (g.grain.strength != 0) e.hash(g.grain.hash);
  }
  if (d.picture) {
    const PictureUse& u = *d.picture;
    e.hash(u.soft ? u.soft->hash : u.image).u8(picture_byte(u)).raw(u.place.data(), sizeof u.place);
    if (u.kept != 0) e.f32(u.kept);
  }
  if (d.field) e.hash(d.field->hash);
  if (d.form) e.hash(d.form->hash);
  if (d.shader) e.hash(d.shader->hash);
  if (d.edge) e.hash(d.edge->hash);
  if (d.rest) e.hash(d.rest->hash);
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
  Encoder e(c.direct ? "palladion.picture.direct.v1" : kPictureContentDomain, preimage);
  groups_parts(e, c.groups);
  e.hash(draw2_list_hash(kDraw2ListDomain, c.draws.size(),
                         [&](std::size_t r, std::uint8_t* out) { return encode_draw2(c.draws[r], out); }));
  return e.done();
}

Hash soft_picture_hash(const SoftPicture& p, Bytes* preimage) {
  Encoder e(kSoftPictureDomain, preimage);
  e.hash(p.content ? p.content->hash : Hash{}).raw(p.sigma.data(), sizeof p.sigma).u8(std::uint8_t(p.light)).present(p.alpha);
  if (!p.growth.even()) e.raw(p.growth.by.data(), sizeof p.growth.by).raw(p.growth.horizon.data(), sizeof p.growth.horizon);
  return e.done();
}

Hash stop_list_hash(const StopList& l, Bytes* preimage) {
  Encoder e(kStopListDomain, preimage);
  e.u8(std::uint8_t(l.interpolation)).u8(l.premultiplied ? 1 : 0).count(l.stops);
  for (const GradientStop& s : l.stops) e.f32(s.place).f32s(s.color);
  return e.done();
}

static bool names_output(const ValueColor& c) { return c.value == schema::SurfaceValue::Formula || (c.value == schema::SurfaceValue::Vertex && c.output != 0xFFFFFFFFu); }

static std::size_t bend_length(const Kernel& k) { return 32 + 8 + 4 * k.outputs.size() + 4 + 8 + 4 * k.params.size(); }
/// Of a surface that is bent: more follows of it.
static bool says_bent(const Draw3& d) { return d.kind == Draw3::Kind::Shape ? bent(*d.shape) : d.kind == Draw3::Kind::Kernel && !d.kernel.rest.empty(); }

constexpr std::size_t kMapBytes = 1 + 32 + 5 + 4 + sizeof(Affine2);
constexpr std::size_t kMarkBytes = 4 + 4 * (3 + 3 + 5 + 2 + 5) + 8;  // without its image and its places

std::size_t draw3_length(const Draw3& d) {
  std::size_t n = 8 + kDraw3Domain.size() + 1 + 32 + 8 + sizeof(Pose) * d.model.size() + 36 + 3;
  if (d.kind == Draw3::Kind::Shape) n += 8 + 32 * d.shape->samples.size() + 8 + (d.shape->at.size() + 1) * sizeof(Shape::At) + 4 + 1 + 4 + (bent(*d.shape) ? bend_length(d.shape->bend) : 0) + (d.shape->forms ? 64 + 8 + 8 * d.shape->uses.size() : 0);
  if (d.kind == Draw3::Kind::Shape && d.shape->skinned()) {
    n += 32 + 8;
    for (const auto& b : d.shape->bent) n += 8 + sizeof(float) * b->size();
  }
  if (d.kind == Draw3::Kind::Kernel) n += 8 + 4 * d.kernel.outputs.size() + 4 + 8 + 4 * d.kernel.params.size() + 8 + 16 + (d.kernel.bases[0] ? 8 + 32 + 1 : 0) + (d.kernel.texture_count ? 4 + 8 + 32 * d.kernel.textures.size() : 0) + (d.kernel.rest.empty() ? 0 : 8 + 4 * d.kernel.rest.size());
  if (d.color_by) n += 1 + 8 + 32 + 4 + (names_output(*d.color_by) ? 4 : 0) + (d.color_by->scale ? 2 + 12 + 8 + 4 * d.color_by->scale->edges.size() : 0);
  if (d.lines) n += 8 + 16 + 4 + 8;
  if (!d.maps.empty()) n += 8 + 4 + kMapBytes * d.maps.size();
  if (!d.cut_by.empty()) n += 8 + 4 * d.cut_by.size() + 1 + 12 + 4 + 8 + sizeof(CutterPlace) * d.exact.size() + (d.cut_shader ? 32 : 0) + (d.cut_light ? 12 : 0) + (d.in_body ? sizeof d.in_body->place + sizeof d.in_body->size : 0);
  if (!d.marks.empty()) n += 8 + 1 + 4;
  for (const DrawMark& m : d.marks) n += kMarkBytes + sizeof(CutterPlace) * m.into.size() + (m.mark->image ? kMapBytes : 0);
  if (d.shader) n += 32;
  if (d.inside_of) n += 4;
  if (!d.skin.is_zero()) n += 32;
  if (d.material.specular != 1) n += 4;
  if (d.material.throws != 1) n += 4;
  if (d.material.in_air != 0) n += 4;
  if (d.layers) n += sizeof(SurfaceLayers);
  if (d.copied) n += 32 + 4 + 8 + sizeof(Mat4) * d.copied->below.size() + 1 + (d.copied->looks ? 32 + sizeof d.copied->own : 0) + (d.copied->params.empty() ? 0 : 8 + sizeof(Copied::Param) * d.copied->params.size());
  if (d.clear) n += 9;
  return (n + 63) / 64 * 64;
}

void put_draw3(const Draw3& d, std::uint8_t* out) {
  static_assert(sizeof(Pose) == sizeof(Mat4) + sizeof(Vec3d), "a pose is its parts' bytes in order");
  std::uint8_t* q = out;
  const auto raw = [&q](const void* p, std::size_t n) {
    if (n) std::memcpy(q, p, n);
    q += n;
  };
  const auto put = [&raw](const auto& v) { raw(&v, sizeof v); };
  const auto vec = [&](const auto& v) { put(std::uint64_t(v.size())), raw(v.data(), sizeof(v[0]) * v.size()); };
  const auto byte = [&q](unsigned v) { *q++ = std::uint8_t(v); };
  const auto image = [&](const SurfaceMap& i) {
    byte(unsigned(i.kind)), put(i.image), byte(unsigned(i.wrap_u)), byte(unsigned(i.wrap_v)), byte(i.uv_set);
    byte(i.pixelated), byte(i.alpha), put(i.strength), put(i.to_image);
  };
  put(std::uint64_t(kDraw3Domain.size())), raw(kDraw3Domain.data(), kDraw3Domain.size());
  byte(unsigned(d.kind) | (d.kernel.texture_count ? 2u : 0u) | (says_bent(d) ? 128u : 0u));
  if (d.kind == Draw3::Kind::Mesh) {
    put(d.mesh);
  } else if (d.kind == Draw3::Kind::Shape) {
    static_assert(sizeof(Shape::At) == 12);
    const Shape& s = *d.shape;
    put(s.mesh), vec(s.samples), vec(s.at), put(s.middle), put(s.step), byte((s.carried ? 1u : 0u) | (s.skinned() ? 2u : 0u) | (s.forms ? 4u : 0u) | (s.slides ? 8u : 0u)), put(s.uv_area);
    if (s.skinned()) {
      put(s.skin), put(std::uint64_t(s.bent.size()));
      for (const auto& b : s.bent) vec(*b);
    }
    if (bent(s)) put(s.bend.kernel), vec(s.bend.outputs), put(s.bend.leaf_count), vec(s.bend.params);
    if (s.forms) put(s.forms->hash), put(s.told->hash), vec(s.uses);
  } else {
    const Kernel& k = d.kernel;
    put(k.kernel), vec(k.outputs), put(k.leaf_count), vec(k.params), put(k.u_samples), put(k.v_samples), put(k.domain);
    if (k.bases[0]) put(k.bases), put(k.patches ? k.patches->hash : Hash{}), byte(k.wide_cells);
    if (!k.rest.empty()) vec(k.rest);
    if (k.texture_count) {
      put(k.texture_count), put(std::uint64_t(k.textures.size()));
      for (const FrameTexture& t : k.textures) put(texture_hash(t));
    }
  }
  vec(d.model);
  const Material& m = d.material;
  put(m.base_color), put(m.metalness), put(m.roughness), put(m.emission);
  byte((d.translucent ? 1u : 0u) | (m.in_air != 0 ? 2u : 0u) | (d.marks.empty() ? 0u : 4u) | (d.clear ? 8u : 0u)), byte(unsigned(d.domain) | (d.shader ? 2u : 0u) | (d.cut_by.empty() ? 0u : 4u) | (d.inside_of ? 8u : 0u) | (m.specular != 1 ? 16u : 0u) | (m.throws != 1 ? 32u : 0u) | (d.layers ? 64u : 0u) | (d.skin.is_zero() ? 0u : 128u));
  byte((d.double_sided ? 1u : 0u) | (d.casts_shadows ? 2u : 0u) | (d.color_by ? 4u : 0u) | (d.maps.empty() ? 0u : 8u) | (d.glass ? 16u : 0u) |
       (d.lines ? 32u : 0u) | (d.vertex_colors ? 64u : 0u) | (d.copied ? 128u : 0u));
  if (const auto& c = d.color_by) {
    byte(unsigned(c->value) | (c->scale ? 16u : 0u)), put(c->low), put(c->high), put(c->stops ? c->stops->hash : Hash{}), put(c->share);
    if (names_output(*c)) put(c->output);
    if (c->scale) byte(c->scale->ratio), byte(c->scale->falls), put(c->scale->none), vec(c->scale->edges);
  }
  if (!d.maps.empty()) {
    put(std::uint64_t(d.maps.size())), put(d.cut);
    for (const SurfaceMap& i : d.maps) image(i);
  }
  if (const auto& l = d.lines) put(l->u), put(l->v), put(l->color), put(l->width), put(l->part);
  if (!d.cut_by.empty()) {
    vec(d.cut_by), byte((d.body ? 1u : 0u) | (d.cut_color ? 2u : 0u) | (d.cut_shader ? 4u : 0u) | (d.cut_light ? 8u : 0u) | (d.in_body ? 16u : 0u));
    put(d.cut_color.value_or(Vec3{})), put(d.joint), vec(d.exact);
    if (d.cut_shader) put(d.cut_shader->hash);
    if (d.cut_light) put(*d.cut_light);
    if (d.in_body) put(d.in_body->place), put(d.in_body->size);
  }
  if (!d.marks.empty()) {
    put(std::uint64_t(d.marks.size())), byte(d.sheet), put(d.shared_fade);
    for (const DrawMark& on : d.marks) {
      const Mark& m = *on.mark;
      byte(m.coat_roughens), byte((m.colors ? 1u : 0u) | (m.metals ? 2u : 0u) | (m.roughens ? 4u : 0u) | (m.glows ? 8u : 0u) | (m.coats ? 16u : 0u) | (m.sheer ? 32u : 0u) | (m.multiplies ? 64u : 0u) | (m.shades ? 128u : 0u));
      byte(unsigned(m.sides)), byte((on.from_scene ? 1u : 0u) | (m.image ? 2u : 0u));
      put(m.color), put(m.emission), put(m.opacity), put(m.metalness), put(m.roughness), put(m.coat), put(m.coat_roughness), put(m.size);
      put(m.near), put(m.far), put(m.soft), put(m.full), put(m.none), vec(on.into);
      if (m.image) image(*m.image);
    }
  }
  if (d.shader) put(d.shader->hash);
  if (d.inside_of) put(*d.inside_of);
  if (!d.skin.is_zero()) put(d.skin);
  if (m.specular != 1) put(m.specular);
  if (m.throws != 1) put(m.throws);
  if (m.in_air != 0) put(m.in_air);
  static_assert(sizeof(SurfaceLayers) == 32);  // no bytes between them
  if (d.layers) put(*d.layers);
  if (const auto& c = d.copied) {
    put(c->places->hash), put(c->child), vec(c->below), byte((c->looks ? 1u : 0u) | (c->params.empty() ? 0u : 2u) | (c->thins ? 4u : 0u));
    if (c->looks) put(c->looks->hash), put(c->own);
    if (!c->params.empty()) vec(c->params);
  }
  if (const auto& c = d.clear) put(c->ior), put(c->depth), byte(c->thin ? 1 : 0);
  std::memset(q, 0, draw3_length(d) - std::size_t(q - out));
}

Hash draw3_hash(const Draw3& d, Bytes* preimage) {
  Bytes b(draw3_length(d));
  put_draw3(d, b.data());
  const Hash h = ir::blake3(b);
  if (preimage) *preimage = std::move(b);
  return h;
}

Hash run3_hash(std::span<const Hash> draws, Bytes* preimage) {
  Encoder e(kRun3Domain, preimage);
  e.count(draws).hashes(draws);
  return e.done();
}

Hash card_content_hash(std::span<const Draw2> draws, std::span<const DrawGroup> groups, Bytes* preimage) {
  const Hash list = draw2_list_hash(kCardContentDomain, draws.size(), [&](std::size_t r, std::uint8_t* out) { return encode_draw2(draws[r], out); },
                                    groups.empty() ? preimage : nullptr);
  if (groups.empty()) return list;
  Encoder e(kCardGroupsDomain, preimage);
  groups_parts(e, groups);
  return e.hash(list).done();
}

Hash card_leaf(const Card& c, Bytes* preimage) {
  Encoder e(kCardDomain, preimage);
  e.count(c.plane).raw(c.plane.data(), sizeof(Mat4) * c.plane.size());
  e.u8(std::uint8_t(c.domain)).hash(c.content ? c.content->hash : Hash{});
  if (c.still) e.u8(1);  // else the bytes from before it
  if (const auto& l = c.layer) e.u8(2).f32(l->opacity).f32(l->brightness).u8(std::uint8_t(l->blend)).f32(l->nearest).u32(l->rank).u32(l->ground);
  return e.done();
}

Hash view_hash(const View& v, Bytes* preimage) {
  Encoder e(kViewDomain, preimage);
  e.f32s(v.background).f32s(v.frame_size).f32(v.exposure_ev100);
  e.count(v.steps);
  for (const CameraStep& s : v.steps)
    e.f32s(s.view_from_world).u8(std::uint8_t(s.projection)).f32(s.vertical_fov).f32(s.ortho_height).f32(s.near).f32(s.far);
  if (v.middle != Vec2{}) e.f32s(v.middle);
  if (std::ranges::any_of(v.steps, &CameraStep::lens))  // after the steps, whose number says that it follows
    for (const CameraStep& s : v.steps) e.f32(s.shift[0]).f32(s.shift[1]).f32(s.aperture).f32(s.focus);
  return e.done();
}

namespace {

/// Suns of the real one's width that cast, and one even sky, all of them still.
bool usual_light(const Scene3& s) {
  const auto usual = [](const Lamp& l) {
    return l.kind == schema::LightKind::Directional && l.angular_size == float(ir::kSunAngularSize) && l.casts_shadows &&
           l.width == 0 && l.height == 0 && !l.two_sided && l.value.steps.empty() && l.value.at(0).specular == 1 && l.value.at(0).diffuse == 1;
  };
  const SkyValue& sky = s.sky.at(0);
  return std::all_of(s.lamps.begin(), s.lamps.end(), usual) && s.sky.steps.empty() && s.fill.dark() && s.sent.places.empty() && s.sends == 1 && !s.picture &&
         ir::same_light(sky, SkyValue{sky.overhead, sky.overhead, sky.overhead});
}

}  // namespace

Hash cloud_hash(const Cloud& c, Bytes* preimage) {
  Encoder e(kCloudDomain, preimage);
  e.count(c.balls);
  for (const Cloud::Ball& b : c.balls) e.f32s(b.at).f32(b.radius).f32(b.flat).f32(b.thin);
  e.f32(c.billow).f32(c.floor).u8(c.ages);
  if (c.ages) e.f32s(c.low).f32s(c.high);
  if (c.billow > 0) {
    for (const Cloud::Ball& b : c.balls) e.f32(b.lumps).f32(b.torn).f32(b.sheet).f32s(b.moved);
    e.f32(c.lump).f32(c.soft).f32(c.torn).f32s(c.wind).f32s(c.seed);
  }
  return e.done();
}
namespace {
void put_density(Encoder& e, const Density& d) {
  e.u8(std::uint8_t(d.kind)).u8(d.covers).u8(std::uint8_t(d.domain)).f32s(d.color).f32(d.amount).f32s(d.shape).count(d.pose);
  for (const Pose& p : d.pose) e.f32s(p.turn).raw(p.at.data(), sizeof p.at);
  if (d.cloud) e.hash(d.cloud->hash).u8(d.lit).u64(d.lamps);
  if (d.shader) e.hash(d.shader->hash).u8(d.boxed).f32s(d.low).f32s(d.high);
}
}  // namespace
Hash clouds_hash(const Scene3& s) {
  Encoder e(kCloudsDomain, nullptr);
  e.raw(s.origin.data(), sizeof s.origin);
  for (const Density& d : s.densities)
    if (d.kind == Density::Kind::Cloud) put_density(e, d);
  return e.done();
}
Hash clouds_light_hash(const Scene3& s, std::size_t step) {
  Encoder e(kCloudsLightDomain, nullptr);
  std::uint64_t asked = 0;
  for (const Density& d : s.densities)
    if (d.kind == Density::Kind::Cloud && d.lit) asked |= d.lamps;
  // Light from suns alone is the same wherever a cloud stands: what others take of it is asked where it is shown (bodies.h, CloudLights).
  std::size_t suns = 0, lamps = 0;
  for (std::size_t k = 0; k < s.lamps.size(); ++k)
    if (asked >> k & 1) ++(s.lamps[k].kind == schema::LightKind::Directional ? suns : lamps);
  const bool placed = lamps || suns > 2;
  for (const Density& d : s.densities) {
    if (d.kind != Density::Kind::Cloud) continue;
    const Pose& p = d.pose.size() == 1 ? d.pose[0] : d.pose.at(step);
    e.hash(d.cloud->hash).u64(d.lamps).u8(d.lit).f32s(d.color).f32(d.amount).f32s(p.turn);
    if (placed) e.raw(p.at.data(), sizeof p.at);
  }
  // The lamps that some cloud asks for, by where they stand in the scene: a camera that goes about changes none of it.
  for (std::size_t k = 0; k < s.lamps.size(); ++k) {
    const Lamp& l = s.lamps[k];
    const LampValue& v = l.value.at(step);
    if (!(asked >> k & 1)) continue;
    e.u64(k).u8(std::uint8_t(l.kind)).f32s(v.direction).f32s(v.color).f32(v.strength);
    if (l.kind == schema::LightKind::Rectangle) e.f32(l.width).f32(l.height).u8(l.two_sided).raw(v.place.data(), 12 * sizeof(float));
    if (l.kind == schema::LightKind::Ball) e.f32(v.radius).f32(v.angle).f32(v.softness);
    if (l.kind == schema::LightKind::Directional) continue;
    const Vec3d at = lamp_place(s, l.kind == schema::LightKind::Ball ? v.at.data() : v.place.data() + 12);
    e.raw(at.data(), sizeof at);
  }
  const SkyValue& sky = s.sky.at(step);
  const FillValue& fill = s.fill.at(step);
  return e.f32s(sky.overhead).f32s(sky.horizon).f32s(sky.ground).f32s(fill.color).f32s(fill.mirrored).f32(fill.apart).done();
}
Hash density_hash(const Scene3& s, const Density& d) {
  Encoder e(kDensityDomain, nullptr);
  e.raw(s.origin.data(), sizeof s.origin);
  put_density(e, d);
  return e.done();
}
Hash cloud_shapes_hash(const Scene3& s) {
  Encoder e(kCloudShapesDomain, nullptr);
  for (const Density& d : s.densities)
    if (d.kind == Density::Kind::Cloud) e.hash(d.cloud->hash);
  return e.done();
}

Hash densities_hash(std::span<const Density> all, schema::Look look, Bytes* preimage) {
  Encoder e(kDensitiesDomain, preimage);
  e.u8(std::uint8_t(look)).count(all);
  for (const Density& d : all) put_density(e, d);
  return e.done();
}

Hash lines_hash(std::span<const Lines> all, schema::Look look, Bytes* preimage) {
  Encoder e(kLinesDomain, preimage);
  e.u8(std::uint8_t(look)).count(all);
  for (const Lines& l : all) {
    e.hash(l.places ? l.places->hash : Hash{}).present(bool(l.looks));
    if (l.looks) e.hash(l.looks->hash);
    for (const std::uint32_t v : l.values) e.u32(v);
    e.raw(l.origin.data(), sizeof l.origin).u8(l.color_width).u8(l.color_encoded).u32(l.rows);
    e.u8(l.dots).u8(l.closed).u8(l.covers).u8(l.in_space).u8(std::uint8_t(l.cap)).u8(std::uint8_t(l.domain));
    e.f32s(l.color).f32(l.opacity).f32(l.width).f32(l.most_smear).f32(l.blur).u8(std::uint8_t(l.glow));
    if (l.glow != schema::LineGlow::None) e.f32s(l.glow_color).f32(l.glow_size).f32(l.glow_strength);
    e.count(l.pose);
    for (const Pose& p : l.pose) e.f32s(p.turn).raw(p.at.data(), sizeof p.at);
    e.count(l.part).raw(l.part.data(), sizeof(Vec2) * l.part.size()).present(bool(l.copied));
    if (const auto& c = l.copied) e.hash(c->places ? c->places->hash : Hash{}).u32(c->child).count(c->below).raw(c->below.data(), sizeof(Mat4) * c->below.size());
  }
  return e.done();
}

namespace {
Hash uncut_scene_hash(const Scene3& s, Bytes* preimage) {
  PieceList list;
  for (const Scene3::Placed& p : s.runs) list.add(p.run->leaves);
  const Hash draws = list.done(kDraw3ListDomain);
  const Hash cards =
      list2_hash(kCardListDomain, s.cards.size(), [&](std::size_t i) -> const Hash& { return s.cards[i].leaf; });
  Encoder e(kScene3Domain, preimage);
  e.count(s.lamps);
  for (const Lamp& l : s.lamps) e.f32s(l.value.at(0).direction).f32s(l.value.at(0).color).f32(l.value.at(0).strength);
  e.f32s(s.sky.at(0).overhead);
  e.raw(s.origin.data(), sizeof s.origin).hash(draws).hash(cards);
  // Which lamps painted surfaces name, where they do.
  for (std::size_t k = 0; k < s.lamps.size(); ++k)
    if (s.lamps[k].named) e.u32(std::uint32_t(k)).u32(s.lamps[k].named);
  if (!usual_light(s)) {  // else the bytes from before the rest of it
    const std::size_t steps = light_steps(s).value_or(1);  // whoever takes light from outside asks this first
    e.u64(steps);
    for (std::size_t k = 0; k < steps; ++k) e.hash(light_step_hash(s, k));
  }
  if (!s.densities.empty()) e.hash(densities_hash(s.densities, s.air_look));  // the lights before it say how many hashes are theirs
  if (!s.lines.empty()) e.hash(lines_hash(s.lines, s.air_look));              // of another domain than the one before
  if (s.air_exposure != 1) e.hash(Encoder(kAirExposureDomain).f32(s.air_exposure).done());
  if (!s.lamps_of.empty()) {
    Encoder of(kDrawLampsDomain);
    of.count(s.draw_lamps);
    for (const ir::DrawLamps& r : s.draw_lamps) of.u64(r.lights).u64(r.casts);
    e.hash(of.count(s.lamps_of).raw(s.lamps_of.data(), s.lamps_of.size() * sizeof s.lamps_of[0]).done());
  }
  return e.done();
}

}  // namespace

Hash scene3_hash(const Scene3& s, Bytes* preimage) {
  if (s.cutters.empty()) return uncut_scene_hash(s, preimage);  // the bytes from before them
  const Hash whole = uncut_scene_hash(s, nullptr);
  Encoder e("palladion.scene.cutters.v1", preimage);
  e.hash(whole).count(s.cutters);
  for (const Cutter& c : s.cutters) e.u8(std::uint8_t(c.shape)).count(c.place).raw(c.place.data(), sizeof(Pose) * c.place.size()).count(c.exact).raw(c.exact.data(), sizeof(CutterPlace) * c.exact.size());
  return e.done();
}

Hash light_step_hash(const Scene3& s, std::size_t step, Bytes* preimage) {
  Encoder e(kLightStepDomain, preimage);
  e.count(s.lamps);
  for (const Lamp& l : s.lamps) {
    const LampValue& v = l.value.at(step);
    e.u8(std::uint8_t(l.kind)).f32(l.angular_size).f32(l.width).f32(l.height).u8(l.two_sided ? 1 : 0).u8(l.casts_shadows ? 1 : 0);
    e.f32s(v.direction).f32s(v.place).f32s(v.color).f32(v.strength);
    if (v.specular != 1 || v.diffuse != 1) e.raw("parts", 5).f32(v.specular).f32(v.diffuse);
    if (l.kind != schema::LightKind::Ball) continue;
    e.f32s(v.at).f32(v.radius).f32(v.angle).f32(v.softness).count(l.stands_in);
    for (const std::uint32_t d : l.stands_in) e.u32(d);
  }
  const SkyValue& sky = s.sky.at(step);
  e.f32s(sky.overhead).f32s(sky.horizon).f32s(sky.ground).f32s(s.fill.at(step).color);
  if (sky.apart != 0) e.raw("sky apart", 9).f32s(sky.mirrored[0]).f32s(sky.mirrored[1]).f32s(sky.mirrored[2]);
  if (s.fill.at(step).apart != 0) e.raw("fill apart", 10).f32s(s.fill.at(step).mirrored);
  if (s.sends != 1) e.raw("sends", 5).f32(s.sends);
  if (!s.sent.places.empty()) {
    e.count(s.sent.places).f32(s.sent.near);
    const ir::SentValue& v = s.sent.light.at(step);
    for (std::size_t k = 0; k < s.sent.places.size(); ++k) {
      e.f32s(s.sent.places[k]).f32(s.sent.reaches[k]);
      for (const auto& four : v.at[k]) e.f32s(four);
    }
  }
  if (s.picture) {
    e.raw("picture", 7).hash(s.picture->image).u8(s.picture->seen ? 1 : 0).count(s.picture->caps);
    for (const SkyPicture::Cap& c : s.picture->caps) e.f32s(c.direction).f32(c.half_angle).f32(c.level);
    const PictureValue& v = s.picture->value.at(step);
    e.f32s(v.color).f32s(v.turn);
    if (v.mirrored != v.color) e.f32s(v.mirrored);
  }
  return e.done();
}

Hash overlay_list_hash(std::span<const Draw2* const> draws, Bytes* preimage) {
  return draw2_list_hash(kDraw2ListDomain, draws.size(),
                         [&](std::size_t r, std::uint8_t* out) { return encode_draw2(*draws[r], out); }, preimage);
}

Hash overlay_step_hash(const std::optional<OverlayHeader>& header, const Hash& list, Bytes* preimage,
                       const std::optional<Vec3>& base, std::span<const DrawGroup> groups, bool over_scene, bool above) {
  Encoder e(kOverlayStepDomain, preimage);
  e.u8(std::uint8_t((header ? 1 : 0) | (base ? 2 : 0) | (groups.empty() ? 0 : 4) | (over_scene ? 8 : 0) | (above ? 16 : 0)));
  if (header) e.raw(header->transform.data(), sizeof header->transform).raw(&header->stroke_scale, sizeof(double));
  if (base) e.f32s(*base);
  if (!groups.empty()) groups_parts(e, groups);
  e.hash(list);
  return e.done();
}

void PieceList::end_piece(std::span<const Hash> leaves) {
  Encoder e(kLeafPieceDomain);
  pieces_.push_back(e.hashes(leaves).done());
}

void PieceList::add(std::span<const Hash> leaves) {
  count_ += leaves.size();
  for (std::size_t from = 0; from < leaves.size();) {
    std::size_t to = from;
    while (to < leaves.size() && !ends_piece(leaves[to])) ++to;
    const bool ends = to < leaves.size();
    const auto part = leaves.subspan(from, to + ends - from);
    if (ends && open_.empty()) {
      end_piece(part);
    } else {
      open_.insert(open_.end(), part.begin(), part.end());
      if (ends) end_piece(open_), open_.clear();
    }
    from = to + ends;
  }
}

void PieceList::add(const LeafStretch& s) {
  const std::span<const Hash> leaves = s.leaves;
  add(leaves.first(s.begin));  // to a cut, where there are pieces
  pieces_.insert(pieces_.end(), s.pieces.begin(), s.pieces.end());
  count_ += s.end - s.begin;
  add(leaves.subspan(s.end));
}

Hash PieceList::done(std::string_view domain, Bytes* preimage) {
  if (!open_.empty()) end_piece(open_), open_.clear();
  return list_root(domain, count_, pieces_, preimage);
}

void make_pieces(LeafStretch& s) {
  s.pieces.clear();
  const auto first = std::find_if(s.leaves.begin(), s.leaves.end(), ends_piece);
  s.begin = s.end = first == s.leaves.end() ? 0 : std::uint32_t(first - s.leaves.begin() + 1);
  for (std::uint32_t k = s.begin; k < s.leaves.size(); ++k) {
    if (!ends_piece(s.leaves[k])) continue;
    Encoder e(kLeafPieceDomain);
    s.pieces.push_back(e.hashes(std::span<const Hash>(s.leaves).subspan(s.end, k + 1 - s.end)).done());
    s.end = k + 1;
  }
}

Hash list_root(std::string_view domain, std::uint64_t leaves, std::span<const Hash> groups, Bytes* preimage) {
  Encoder e(domain, preimage);
  e.u64(leaves).count(groups).hashes(groups);
  return e.done();
}

Hash seen_layer_hash(const SeenLayer& l, Bytes* preimage) {
  Encoder e(kSeenLayerDomain, preimage);
  e.hash(l.content ? l.content->hash : Hash{}).count(l.seen);
  for (const OverlayHeader& m : l.seen) e.raw(m.transform.data(), sizeof m.transform).raw(&m.stroke_scale, sizeof(double));
  e.f32(l.z).f32(l.blur).f32(l.opacity).f32(l.brightness).u8(std::uint8_t(l.blend));
  if (l.rank) e.u32(l.rank).u32(l.ground).f32s(l.ends);
  return e.done();
}

Hash sections_digest(const Hash& view, const Hash& scene3, std::span<const Hash> overlay_steps, Bytes* preimage,
                     schema::Look look, std::span<const std::shared_ptr<const ShaderCall>> effects,
                     std::span<const SeenLayer> world, const Finish* finish, bool above_white) {
  Encoder e(kSectionsDomain, preimage);
  e.hash(view).hash(scene3).count(overlay_steps).hashes(overlay_steps);
  const bool finished = finish || above_white, more = !effects.empty() || !world.empty() || finished;
  if (look != schema::Look::Film || more) e.u8(std::uint8_t(look));
  if (more) {
    e.count(effects);
    for (const auto& c : effects) e.hash(c ? c->hash : Hash{});
  }
  if (!world.empty()) {
    e.count(world);
    for (const SeenLayer& l : world) e.hash(l.hash);
  }
  if (finished) {
    e.u8(above_white).present(finish != nullptr);
    if (finish) e.hash(finish->hash);
  }
  return e.done();
}

Hash finish_hash(const Finish& f, Bytes* preimage) {
  Encoder e(kFinishDomain, preimage);
  for (const float v : {f.bloom, f.bloom_from, f.halation, f.contrast, f.contrast_around, f.saturation, f.contrast_color}) e.f32(v);
  for (const auto& tint : {f.tint_darks, f.tint_lights})
    for (const float v : tint) e.f32(v);
  e.f32(f.grain).f32(f.exposure).f32(f.glare).f32(f.vignette).u64(std::uint64_t(f.time)).present(f.fixed != nullptr);
  if (f.fixed) e.hash(f.fixed->hash);
  return e.done();
}

Hash shader_program_hash(const Hash& source, std::string_view type_name, const Hash& module, std::string_view compiler,
                         const Hash& formulas, Bytes* preimage) {
  Encoder e(kShaderProgramDomain, preimage);
  e.hash(source).count(type_name).raw(type_name.data(), type_name.size());
  e.hash(module).count(compiler).raw(compiler.data(), compiler.size());
  if (!formulas.is_zero()) e.hash(formulas);
  return e.done();
}

std::uint32_t shader_seed(std::string_view type_name, Bytes* preimage) {
  Encoder e(kShaderSeedDomain, preimage);
  e.count(type_name).raw(type_name.data(), type_name.size());
  const Hash h = e.done();
  return std::uint32_t(h.bytes[0]) | std::uint32_t(h.bytes[1]) << 8 | std::uint32_t(h.bytes[2]) << 16 | std::uint32_t(h.bytes[3]) << 24;
}

Hash field_sample_hash(const FieldSample& s, const Hash& values, Bytes* preimage) {
  Encoder e(kFieldSampleDomain, preimage);
  e.hash(values).u8(s.bits).u8(s.width).u32(s.count[0]).u32(s.count[1]).u32(s.count[2]).u32(s.across);
  return e.done();
}

Hash made_field_hash(const MadeField& f, Bytes* preimage) {
  Encoder e(kMadeFieldDomain, preimage);
  e.hash(f.maker->hash).u8(std::uint8_t(f.kind)).f32s(f.least).f32s(f.greatest);
  return e.done();
}

Hash shader_call_hash(const ShaderCall& c, Bytes* preimage) {
  Encoder e(kShaderCallDomain, preimage);
  e.u8(std::uint8_t(c.point)).hash(c.program).count(c.values);
  for (const std::uint32_t v : c.values) e.u32(v);
  e.count(c.textures);
  for (const ShaderCall::Texture& t : c.textures) e.present(t.maker() != nullptr).hash(texture_hash(t));
  e.count(c.samplers);
  for (const ShaderCall::Sampler& s : c.samplers) e.present(s.smooth).u8(std::uint8_t(s.u)).u8(std::uint8_t(s.v));
  if (c.point == schema::ShaderPoint::DataTexel) e.u8(std::uint8_t(c.format)).u32(c.width).u32(c.height);
  if (c.point == schema::ShaderPoint::FrameFilter) e.u8(std::uint8_t(c.reach_unit)).f32(c.reach);
  if (c.point == schema::ShaderPoint::PaintedSurface) {
    e.count(c.lamps);
    for (const std::uint32_t l : c.lamps) e.u32(l);
  }
  if (!c.later.empty()) {
    e.count(c.later);
    for (const auto& row : c.later)
      for (const std::uint32_t v : row) e.u32(v);
  }
  return e.done();
}

Hash around_hash(const Around& a, Bytes* preimage) {
  Encoder e(kAroundDomain, preimage);
  e.count(a.keys);
  for (const KeyView& k : a.keys) e.hash(k.seen->digest).f32s(k.origin);
  e.f32(a.weight).count(a.still).raw(a.still.data(), a.still.size()).f32(a.sky ? a.reach : -a.reach).count(a.moving);
  for (const Around::Box& b : a.moving) e.u32(b.draw).f32s(b.lo).f32s(b.hi).f32(b.loose);
  return e.done();
}

Hash digest_with(const Hash& sections, const Around& a, Bytes* preimage) {
  Encoder e(kLitAroundDomain, preimage);
  e.hash(sections).hash(a.hash);
  return e.done();
}

}  // namespace palladion::scene
