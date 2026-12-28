// The hashes of the plan's Contracts section (NX2): each one's preimage restated here from the
// table, independently of hashes.cpp, and its bytes and hash pinned by golden values committed
// with this test (tests/data/golden_leaves.txt); the leaf of four's framing is leaf4_test.cpp's. A change to either is an epoch change that goes
// through the composite's writer, never a golden regenerated to pass.
//
// PLD_SCENE_WRITE_GOLDENS=<file> writes the goldens this build computes, for a new kind only.
#include <blake3.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <random>
#include <sstream>
#include <string>

#include "palladion/scene/hashes.h"
#include "palladion/scene/leaf4.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"

namespace palladion::scene {
namespace {

namespace S = palladion::schema;

/// The contract's parts, written out longhand.
class Pre {
 public:
  explicit Pre(std::string_view domain) {
    u64(domain.size());
    for (char c : domain) b_.push_back(std::uint8_t(c));
  }
  Pre& u8(std::uint8_t v) {
    b_.push_back(v);
    return *this;
  }
  Pre& u32(std::uint32_t v) {
    for (int k = 0; k < 4; ++k) b_.push_back(std::uint8_t(v >> (8 * k)));
    return *this;
  }
  Pre& u64(std::uint64_t v) {
    for (int k = 0; k < 8; ++k) b_.push_back(std::uint8_t(v >> (8 * k)));
    return *this;
  }
  Pre& f32(float v) {
    std::uint32_t bits;
    std::memcpy(&bits, &v, 4);
    return u32(bits);
  }
  Pre& f64(double v) {
    std::uint64_t bits;
    std::memcpy(&bits, &v, 8);
    return u64(bits);
  }
  template <class A>
  Pre& f32s(const A& a) {
    for (float v : a) f32(v);
    return *this;
  }
  Pre& hash(const Hash& h) {
    b_.insert(b_.end(), h.bytes.begin(), h.bytes.end());
    return *this;
  }
  const Bytes& bytes() const { return b_; }

 private:
  Bytes b_;
};

Hash filled(std::uint8_t first) {
  Hash h;
  for (std::size_t k = 0; k < 32; ++k) h.bytes[k] = std::uint8_t(first + 3 * k);
  return h;
}

std::string hex(const Bytes& b) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (std::uint8_t x : b) {
    s.push_back(d[x >> 4]);
    s.push_back(d[x & 15]);
  }
  return s;
}

// ---- One record of each kind ------------------------------------------------------------------

const std::vector<std::uint8_t> kVerbs = {0, 1, 2, 3, 4};
const std::vector<Vec2> kPoints = {{0.5f, -1.25f}, {2, 3}, {-0.0f, 7.75f}, {1e-30f, -2}, {4, 4}, {5, 6}, {0.5f, -1.25f}};

Draw2 resource_draw() {
  Draw2 d;
  d.geometry = GeometryRef::resource(filled(7));
  d.transform = {1.5f, 0.25f, -0.5f, 2, 10, -20};
  d.fill_rule = S::FillRule::EvenOdd;
  d.color = {0.25f, 0.5f, 0.75f, 1};
  d.opacity = 0.5f;
  d.entity = 99;  // beside the record, in no hash
  return d;
}

Draw2 generated_draw() {
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32(kVerbs, kPoints));
  d.place = Place::Own;
  d.transform = {1, 0, 0, 1, 3.25f, -1};
  d.scene_map = Affine2{2, 0, 0, 2, 6.5f, -2};
  d.stroke = Stroke{0.125f, S::LineJoin::Round, S::LineCap::Square, 4};
  d.color = {1, 0, 0, 0.75f};
  d.opacity = 1;
  return d;
}

/// A stroke in view: its placement in the group's coordinates and its width without the group's
/// factor, both binary64, values no binary32 holds.
Draw2 in_view_draw() {
  Draw2 d;
  d.geometry = GeometryRef::resource(filled(40));
  d.place = Place::InView;
  d.placement = {1.0 / 3, -0.1, 0.2, 2.0 / 3, 1e-9 + 5, -7.000000001};
  d.stroke = Stroke{0, S::LineJoin::Miter, S::LineCap::Butt, 10};
  d.width_in_view = 0.04 / 3;
  d.color = {0, 0.5f, 1, 1};
  d.opacity = 0.875f;
  return d;
}

/// The whole of a blurred picture with a group and a draw of its own.
Draw2 picture_draw() {
  Draw2 inside = generated_draw();
  inside.place = Place::Direct;
  inside.scene_map.reset();
  auto content = std::make_shared<PictureContent>();
  content->draws = {resource_draw(), inside};
  content->groups = {{.first = 0, .last = 2, .opacity = 0.5f}};
  content->hash = picture_content_hash(*content);
  auto soft = std::make_shared<SoftPicture>();
  soft->content = content;
  soft->sigma = {1.0 / 7, 0.3};
  soft->light = S::Interpolation::Linear;
  soft->hash = soft_picture_hash(*soft);
  auto use = std::make_shared<PictureUse>();
  use->soft = soft;
  use->place = {1.0 / 3, 0.1, -0.1, 0.7, 11, -1e-9};
  Draw2 d = in_view_draw();
  d.geometry = GeometryRef::whole();
  d.stroke.reset();
  d.width_in_view = 0;
  d.paint = PaintKind::Picture;
  d.color = {0, 0, 0, 0.625f};
  d.picture = use;
  return d;
}

/// A stroke in view painted by a radial gradient, blending by SoftLight (7), every number of it its own.
Draw2 gradient_draw() {
  Draw2 d = in_view_draw();
  d.paint = PaintKind::Radial;
  d.color = {0, 0, 0, 0.625f};
  d.blend = S::BlendMode::SoftLight;
  auto g = std::make_shared<Gradient>();
  g->stops = make_stop_list({{0.25f, {0.125f, 0.25f, 0.5f, 1}}, {0.75f, {1, 0.75f, 0.0625f, 0.5f}}},
                            S::Interpolation::OkLab, true);
  g->spread = S::Spread::Repeat;
  g->place = {1.0 / 3, 0.1, -0.2, 0.7, 1e-9 + 3, -4.000000001};
  g->from = {0.1, -0.3};
  g->to = {1.0 / 7, 2.0 / 7};
  g->from_radius = 0.05;
  g->to_radius = 1.0 / 9;
  d.gradient = std::move(g);
  return d;
}

/// A light between two places of a lamp on a shape at rest, with grain at its edge and every number its own.
Draw2 field_draw() {
  Draw2 d = in_view_draw();
  d.stroke.reset();
  d.width_in_view = 0;
  d.paint = PaintKind::Field;
  d.color = {0, 0, 0, 0.625f};
  FieldUse f;
  f.stops = make_stop_list({{0.25f, {0.125f, 0.25f, 0.5f, 1}}, {0.75f, {1, 0.75f, 0.0625f, 0.5f}}}, S::Interpolation::OkLab, true);
  f.from = -0.7;
  f.to = 1.0 / 7;
  f.place = {1.0 / 3, 0.1, -0.2, 0.7, 1e-9 + 3, -4.000000001};
  f.width = 2.1;
  f.height = 1.3;
  f.offset = -0.01;
  f.softness = 0.03;
  f.sets = {{filled(11), 1, 2, 0.3, -0.4, 0.6, 0.05}, {filled(12), 0, FieldSet::kNone, -0.7, -1.1, 1.2, 0}};
  f.keeps_width = false;
  f.grain = filled(13);
  f.grain_place = {0.5, 0.01, -0.02, 0.6, 7, 8.1};
  f.grain_strength = 1.0 / 9;
  f.grain_u = schema::Spread::Reflect, f.grain_v = schema::Spread::Repeat;
  d.field = make_field(std::move(f));
  d.rest = make_rest(make_rest_net({{0, 0}, {1, 0.5f}, {-0.25f, 2}, {1.5f, 2.5f}}, {0, 1, 2, 1, 3, 2}),
                     {{0.125f, 0}, {1.25f, 0.5f}, {-0.5f, 2}, {1.5f, 3}}, {0.9, 0.1, -0.1, 0.9, 1.0 / 3, 2});
  return d;
}

/// An arm with a swell and a picture of heights under two lights, with strokes.
Draw2 form_draw() {
  Draw2 d = field_draw();
  d.paint = PaintKind::Form;
  const auto stops = d.field->stops;
  d.field = nullptr;
  FormPiece arm{.from = {0.1, 0.2, 0.3, 0.4}, .to = {1.0 / 3, -0.2, 0.25, 0.35}, .flat = 0.7};
  FormPiece bump{.shape = FormPiece::Shape::Swell, .from = {0.5, 0.25, -0.1, 0.2}};
  FormPiece hand{.shape = FormPiece::Shape::Picture, .from = {0, 0, 0.6, 0}, .picture = filled(21), .channel = 2,
                 .place = {0.8, 0.1, -0.1, 0.8, 1.0 / 9, 2}, .width = 1.7, .height = 0.9, .low = -0.2, .high = 0.4};
  FormUse f;
  f.form = make_form(0.05, {hand, arm, bump});
  f.place = {1.0 / 3, 0.1, -0.2, 0.7, 1e-9 + 3, -4.000000001};
  f.base = {0.25f, 0.5f, 0.75f, 0.875f};
  f.lights.resize(2);
  f.lights[0] = {stops, -0.7, 1.0 / 7, false, true, {1.5, -0.5, 2.25}, 0.2, 0.3, 1.9, 0.55, 6.5, 0.1, 0.6, -0.45};
  f.lights[1].stops = stops, f.lights[1].far = true, f.lights[1].lamp = {0.8, -0.52, 0.1};
  f.strokes = filled(22);
  f.strokes_u = schema::Spread::Repeat, f.strokes_v = schema::Spread::Reflect;
  f.strokes_place = {0.5, 0.01, -0.02, 0.6, 7, 8.1};
  f.stroke_reach = 0.4, f.stroke_share = 0.55;
  f.lights[1].on_base = true, f.lights[1].factor = {1.4, 0.9, 1.0 / 3}, f.lights[1].sheen = 0.08;
  auto under = std::make_shared<FormSurface>();
  under->paint = PaintKind::Picture, under->color = {0, 0, 0, 0.75f}, under->at_rest = true;
  auto image = std::make_shared<PictureUse>();
  image->image = filled(23), image->place = {0.5, 0, 0, -0.5, 1, 2}, image->wrap_u = schema::Spread::Repeat;
  under->picture = image;
  f.surface = under, f.shade = {0.3, 0.2, 1.0 / 7}, f.shade_sheen = 0.16;
  f.casters = {{make_form(0, {arm}), {0.9, 0.2, -0.1, 1.1, 0.3, 1.0 / 7}, 0.4, 0.875}};
  f.shadow_reach = 1.25, f.shadow_softness = 0.05, f.shadow_lift = 1.0 / 9, f.shadow_spread = 0.125, f.lights[0].shadowed = 0.6;
  d.form = make_form_use(std::move(f));
  return d;
}

OverlayHeader header() { return {{0.5, 0.125, -0.25, 0.5, 1.0 / 7, -3.5}, 0.3}; }

Mat4 translation(float x, float y, float z) { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1}; }

Draw3 mesh_draw() {
  Draw3 d;
  d.kind = Draw3::Kind::Mesh;
  d.mesh = filled(40);
  d.model = {translation(0, 0, -5), translation(1, 0, -5)};
  d.material = {{0.5f, 0.5f, 0.5f, 0.5f}, 0.25f, 0.75f, {1, 2, 3}};
  d.translucent = true;
  d.domain = S::RadiometricDomain::SceneReferred;
  d.double_sided = true;
  d.casts_shadows = true;
  d.entity = 3;
  return d;
}

Draw3 kernel_draw() {
  Draw3 d;
  d.kind = Draw3::Kind::Kernel;
  d.kernel = {filled(80), {7, 8, 9}, 2, {0.5f, 1.5f}, 33, 17, {0, 1, -2, 2}};
  d.model = {translation(0, 2, -4)};
  d.material = {{1, 1, 1, 1}, 0, 0, {0, 0, 0}};
  d.domain = S::RadiometricDomain::DisplayReferred;
  return d;
}

View view() {
  View v;
  v.background = {0.1f, 0.2f, 0.3f};
  v.frame_size = {14.2222f, 8};
  v.exposure_ev100 = -0.263f;
  v.steps.push_back({translation(0, 0, -10), S::Projection::Perspective, 0.6f, 0, 0.1f, 100});
  v.steps.push_back({translation(0.5f, 0, -10), S::Projection::Orthographic, 0, 8, 0.25f, 50});
  return v;
}

struct World {
  Draw2 a = resource_draw(), b = generated_draw(), c = in_view_draw(), g = gradient_draw(), p = picture_draw(), f = field_draw(), o = form_draw();
  Draw3 m = mesh_draw(), k = kernel_draw();
  Card card;
  View v = view();
  Scene3 s;
  World() {
    auto content = std::make_shared<CardContent>();
    content->draws = {a, b};
    content->hash = card_content_hash(content->draws);
    card.plane = {translation(0, 0, -3), translation(0, 1, -3)};
    card.domain = S::RadiometricDomain::DisplayReferred;
    card.content = content;
    card.entity = 4;
    card.leaf = card_leaf(card);
    v.hash = view_hash(v);
    s.lamps.resize(2);  // suns as any package before the lamps' kinds has them
    s.lamps[0].value.values = {{{0, 0, 1}, {}, {1, 0.9f, 0.8f}, 1000}};
    s.lamps[1].value.values = {{{1, 0, 0}, {}, {0.5f, 0.5f, 0.5f}, 20}};
    const Vec3 even = {0.01f, 0.02f, 0.03f};
    s.sky.values = {{even, even, even}};
    s.origin = {0.25, -3, 1e6 + 1.0 / 3};
    s.add(make_run3({m, k}));
    s.add(make_run3({k}));
    s.cards = {card};
    s.hash = scene3_hash(s);
  }
};

// ---- The contract restated ---------------------------------------------------------------------

Pre path32_pre(const std::vector<std::uint8_t>& verbs, const std::vector<Vec2>& points) {
  Pre p("palladion.scene.path32.v1");
  p.u64(verbs.size());
  for (auto v : verbs) p.u8(v);
  p.u64(points.size());
  for (const Vec2& q : points) p.f32(q[0]).f32(q[1]);
  return p;
}

Pre stop_list_pre(const StopList& l) {
  Pre p("palladion.scene.stop-list.v1");
  p.u8(std::uint8_t(l.interpolation)).u8(l.premultiplied).u64(l.stops.size());
  for (const GradientStop& s : l.stops) p.f32(s.place).f32s(s.color);
  return p;
}

Hash list_of(std::span<const Draw2> draws);

Pre picture_content_pre(const PictureContent& c) {
  Pre p("palladion.scene.picture-content.v1");
  p.u64(c.groups.size());
  for (const DrawGroup& g : c.groups)
    p.u32(g.first).u32(g.last).u32(g.mask_first).u8(std::uint8_t(g.mask)).u8(g.clipped).u8(g.isolate).u8(std::uint8_t(g.blend)).f32(g.opacity);
  p.hash(list_of(c.draws));
  return p;
}

Pre soft_picture_pre(const SoftPicture& s) {
  Pre p("palladion.scene.soft-picture.v1");
  p.hash(ir::blake3(picture_content_pre(*s.content).bytes())).f64(s.sigma[0]).f64(s.sigma[1]).u8(std::uint8_t(s.light)).u8(s.alpha);
  if (!s.growth.even())
    for (const double v : {s.growth.by[0], s.growth.by[1], s.growth.by[2], s.growth.horizon[0], s.growth.horizon[1]}) p.f64(v);
  return p;
}

Pre field_pre(const FieldUse& f) {
  Pre p("palladion.scene.field.v1");
  p.hash(ir::blake3(stop_list_pre(*f.stops).bytes())).f64(f.from).f64(f.to);
  for (double v : f.place) p.f64(v);
  p.f64(f.width).f64(f.height).f64(f.offset).f64(f.softness).u64(f.sets.size());
  for (const FieldSet& s : f.sets)
    p.hash(s.picture).u8(s.distance).u8(s.softness).f64(s.weight).f64(s.low).f64(s.high).f64(s.softness_high);
  p.u8(f.keeps_width).hash(f.grain);
  if (f.grain == Hash{}) return p;
  p.u8(std::uint8_t(f.grain_u)).u8(std::uint8_t(f.grain_v));
  for (double v : f.grain_place) p.f64(v);
  p.f64(f.grain_strength);
  return p;
}

Pre form_pre(const Form& f) {
  Pre p("palladion.scene.form.v1");
  p.f64(f.melt).u64(f.pieces.size());
  for (const FormPiece& s : f.pieces) {
    p.u8(std::uint8_t(s.shape));
    for (double v : s.from) p.f64(v);
    for (double v : s.to) p.f64(v);
    p.f64(s.flat);
    if (s.shape != FormPiece::Shape::Picture) continue;
    p.hash(s.picture).u8(s.channel);
    for (double v : s.place) p.f64(v);
    p.f64(s.width).f64(s.height).f64(s.low).f64(s.high);
  }
  return p;
}

Pre draw2_pre(const Draw2& d);
Pre form_use_pre(const FormUse& f) {
  Pre p("palladion.scene.form-use.v1");
  p.hash(ir::blake3(form_pre(*f.form).bytes()));
  for (double v : f.place) p.f64(v);
  p.f32s(f.base).u64(f.lights.size());
  for (const FormLight& l : f.lights) {
    p.hash(ir::blake3(stop_list_pre(*l.stops).bytes())).u8(std::uint8_t(l.far + 2 * l.add + 4 * l.on_base));
    for (double v : l.lamp) p.f64(v);
    p.f64(l.from).f64(l.to).f64(l.at).f64(l.softness).f64(l.gain).f64(l.cut).f64(l.reach).f64(l.rim_from).f64(l.rim_to).f64(l.grain);
    if (l.on_base) p.f64(l.factor[0]).f64(l.factor[1]).f64(l.factor[2]).f64(l.sheen);
  }
  p.hash(f.strokes);
  if (f.strokes != Hash{}) {
    p.u8(std::uint8_t(f.strokes_u)).u8(std::uint8_t(f.strokes_v));
    for (double v : f.strokes_place) p.f64(v);
    p.f64(f.stroke_reach).f64(f.stroke_share);
    if (f.torn != 0) p.f64(f.torn);
  }
  const auto shadow = [&] {
    if (f.casters.empty()) return;
    p.u64(f.casters.size());
    for (const FormCaster& c : f.casters) {
      p.hash(c.picture ? Hash{} : ir::blake3(form_pre(*c.form).bytes()));
      for (double v : c.place) p.f64(v);
      p.f64(c.rise).f64(c.alpha);
      if (!c.picture) continue;
      p.hash(ir::blake3(soft_picture_pre(*c.picture->soft).bytes()));
      for (double v : c.picture->place) p.f64(v);
      p.u8(std::uint8_t(c.lies | c.inverse << 1 | c.over_all << 2 | bool(c.stands) << 3 | c.shadow << 4)).u32(std::uint32_t(c.lamp)).f64(c.far);
      if (!c.stands) continue;
      for (double v : *c.stands) p.f64(v);
      p.u64(c.softer.size());
      for (const auto& level : c.softer) {
        p.hash(ir::blake3(soft_picture_pre(*level->soft).bytes()));
        for (double v : level->place) p.f64(v);
      }
    }
    p.f64(f.shadow_reach).f64(f.shadow_softness).f64(f.shadow_lift).f64(f.shadow_spread);
    for (const FormLight& l : f.lights) p.f64(l.shadowed);
    if (std::any_of(f.casters.begin(), f.casters.end(), [](const FormCaster& c) { return c.lamp >= 0; }))
      for (const FormLight& l : f.lights) p.u32(l.which);
  };
  if (!f.surface) return shadow(), p;
  Draw2 under;  // a draw with nothing but that paint
  under.paint = f.surface->paint, under.color = f.surface->color, under.opacity = 1;
  under.gradient = f.surface->gradient, under.picture = f.surface->picture, under.field = f.surface->field;
  p.hash(ir::blake3(draw2_pre(under).bytes())).u8(f.surface->at_rest);
  p.f64(f.shade[0]).f64(f.shade[1]).f64(f.shade[2]).f64(f.shade_sheen);
  shadow();
  return p;
}

Pre rest_net_pre(const RestNet& n) {
  Pre p("palladion.scene.rest-net.v1");
  p.u64(n.places.size());
  for (const Vec2& q : n.places) p.f32(q[0]).f32(q[1]);
  p.u64(n.triangles.size());
  for (std::uint32_t v : n.triangles) p.u32(v);
  return p;
}

Pre rest_pre(const Rest& r) {
  Pre p("palladion.scene.rest.v1");
  p.hash(ir::blake3(rest_net_pre(*r.net).bytes())).u64(r.corners.size());
  for (const Vec2& q : r.corners) p.f32(q[0]).f32(q[1]);
  for (double v : r.place) p.f64(v);
  return p;
}

Pre draw2_pre(const Draw2& d) {
  Pre p("palladion.scene.draw2.v2");
  p.u8(std::uint8_t(d.geometry.kind)).hash(d.geometry.hash).u8(std::uint8_t(d.place));
  if (d.place == Place::InView)
    for (double v : d.placement) p.f64(v);
  else
    p.f32s(d.transform);
  if (d.place == Place::Own) p.f32s(*d.scene_map);
  p.u8(std::uint8_t(std::uint8_t(d.fill_rule) + 32 * (std::uint8_t(d.blend) / 16) + (d.rest ? 128 : 0)));  // bit 7 of a paint at rest
  if (d.stroke) {
    p.u8(1);
    if (d.place == Place::InView)
      p.f64(d.width_in_view);
    else
      p.f32(d.stroke->width);
    p.u8(std::uint8_t(d.stroke->join)).u8(std::uint8_t(d.stroke->cap)).f32(d.stroke->miter_limit);
  } else {
    p.u8(0);
  }
  // The paint kind (0 solid, 1 linear, 2 radial, 3 picture, 4 field, 5 form), 8 where a brightness follows, the blend
  // mode in the high four bits (0 Normal), what it has beyond 15 above the fill rule.
  p.u8(std::uint8_t(std::uint8_t(d.paint) + 8 * (d.brightness != 1) + 16 * (std::uint8_t(d.blend) % 16))).f32s(d.color).f32(d.opacity);
  if (d.brightness != 1) p.f32(d.brightness);
  if (d.gradient) {
    const Gradient& g = *d.gradient;
    p.hash(ir::blake3(stop_list_pre(*g.stops).bytes())).u8(std::uint8_t(g.spread));
    for (double v : g.place) p.f64(v);
    p.f64(g.from[0]).f64(g.from[1]).f64(g.to[0]).f64(g.to[1]).f64(g.from_radius).f64(g.to_radius);
  }
  if (d.picture) {  // blurred 1, tinted 2, inverse 4, pixelated 8, past its edges 16 across and 64 along; of a blurred one, kept 16
    const PictureUse& u = *d.picture;
    p.hash(u.soft ? ir::blake3(soft_picture_pre(*u.soft).bytes()) : u.image);
    p.u8(std::uint8_t((u.soft ? 1 : 0) + 2 * u.tinted + 4 * u.inverse + 8 * u.pixelated + 16 * int(u.wrap_u) + 64 * int(u.wrap_v) + 16 * (u.soft && u.kept != 0)));
    for (double v : u.place) p.f64(v);
    if (u.kept != 0) p.f32(u.kept);
  }
  if (d.field) p.hash(ir::blake3(field_pre(*d.field).bytes()));
  if (d.form) p.hash(ir::blake3(form_use_pre(*d.form).bytes()));
  if (d.rest) p.hash(ir::blake3(rest_pre(*d.rest).bytes()));
  return p;
}

/// A record's encoding: its draw2.v2 parts without the domain.
Bytes encoding(const Draw2& d) {
  const Pre p = draw2_pre(d);
  const Bytes& b = p.bytes();
  return Bytes(b.begin() + 8 + std::string_view("palladion.scene.draw2.v2").size(), b.end());
}

/// Q(records): per four records by position, BLAKE3 keyed by BLAKE3("palladion.scene.draw2-leaf4.v1")
/// over u32 record count, per record u32 length and its encoding, zeros to whole 64-byte blocks.
std::vector<Hash> q_leaves(const std::vector<Draw2>& records) {
  std::uint8_t key[32];
  {
    const std::string_view domain = "palladion.scene.draw2-leaf4.v1";
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, domain.data(), domain.size());
    blake3_hasher_finalize(&h, key, 32);
  }
  std::vector<Hash> out;
  for (std::size_t at = 0; at < records.size(); at += 4) {
    const std::size_t n = std::min<std::size_t>(4, records.size() - at);
    Pre w("");  // no domain: the key is the leaf's
    w.u32(std::uint32_t(n));
    for (std::size_t i = at; i < at + n; ++i) {
      const Bytes e = encoding(records[i]);
      w.u32(std::uint32_t(e.size()));
      for (std::uint8_t x : e) w.u8(x);
    }
    Bytes b(w.bytes().begin() + 8, w.bytes().end());
    b.resize((b.size() + 63) / 64 * 64, 0);
    blake3_hasher h;
    blake3_hasher_init_keyed(&h, key);
    blake3_hasher_update(&h, b.data(), b.size());
    Hash r;
    blake3_hasher_finalize(&h, r.bytes.data(), 32);
    out.push_back(r);
  }
  return out;
}

/// Its parts, then zeros to whole 64-byte blocks, the domain and its length counted in.
Pre draw3_pre(const Draw3& d) {
  Pre p("palladion.scene.draw3.v2");
  p.u8(std::uint8_t(d.kind));
  if (d.kind == Draw3::Kind::Mesh) {
    p.hash(d.mesh);
  } else {
    p.hash(d.kernel.kernel).u64(d.kernel.outputs.size());
    for (auto o : d.kernel.outputs) p.u32(o);
    p.u32(d.kernel.leaf_count).u64(d.kernel.params.size()).f32s(d.kernel.params);
    p.u32(d.kernel.u_samples).u32(d.kernel.v_samples).f32s(d.kernel.domain);
  }
  p.u64(d.model.size());
  for (const Pose& m : d.model) {
    p.f32s(m.turn);
    for (double x : m.at) p.f64(x);
  }
  p.f32s(d.material.base_color).f32(d.material.metalness).f32(d.material.roughness).f32s(d.material.emission);
  p.u8(d.translucent).u8(std::uint8_t(d.domain)).u8(d.double_sided | d.casts_shadows << 1 | bool(d.color_by) << 2);
  if (d.color_by) p.u8(std::uint8_t(d.color_by->value)).f32(d.color_by->low).f32(d.color_by->high).hash(d.color_by->stops->hash).f32(d.color_by->share);
  while (p.bytes().size() % 64) p.u8(0);
  return p;
}

std::vector<Hash> draw3_hashes(const std::vector<Draw3>& draws) {
  std::vector<Hash> out;
  for (const Draw3& d : draws) out.push_back(ir::blake3(draw3_pre(d).bytes()));
  return out;
}

Pre run3_pre(const std::vector<Hash>& draws) {
  Pre p("palladion.scene.run3.v1");
  p.u64(draws.size());
  for (const Hash& h : draws) p.hash(h);
  return p;
}

/// C(domain, leaves): a piece ends with every leaf whose first byte's low seven bits are zero, and with the last.
Pre pieces_pre(std::string_view domain, const std::vector<Hash>& leaves) {
  std::vector<Hash> pieces;
  for (std::size_t at = 0; at < leaves.size();) {
    Pre piece("palladion.scene.leaf-piece.v1");
    do piece.hash(leaves[at]);
    while (leaves[at++].bytes[0] % 128 != 0 && at < leaves.size());
    pieces.push_back(ir::blake3(piece.bytes()));
  }
  Pre p(domain);
  p.u64(leaves.size()).u64(pieces.size());
  for (const Hash& h : pieces) p.hash(h);
  return p;
}

/// L2's root: the leaves cut into groups of 512 by position, each group's hash
/// H("palladion.scene.leaf-group.v1", vec(leaf)), then H(domain, u64 leaf count, vec(group hash)).
Pre leaves_pre(std::string_view domain, const std::vector<Hash>& leaves) {
  std::vector<Hash> groups;
  for (std::size_t at = 0; at < leaves.size(); at += 512) {
    const std::size_t n = std::min<std::size_t>(512, leaves.size() - at);
    Pre g("palladion.scene.leaf-group.v1");
    g.u64(n);
    for (std::size_t i = at; i < at + n; ++i) g.hash(leaves[i]);
    groups.push_back(ir::blake3(g.bytes()));
  }
  Pre p(domain);
  p.u64(leaves.size()).u64(groups.size());
  for (const Hash& h : groups) p.hash(h);
  return p;
}

/// `n` distinct leaves, for the lists' goldens.
std::vector<Hash> numbered(std::size_t n) {
  std::vector<Hash> out;
  for (std::size_t i = 0; i < n; ++i) out.push_back(ir::blake3(Pre("leaf").u64(i).bytes()));
  return out;
}

Hash list_of(std::span<const Draw2> draws) {
  return ir::blake3(leaves_pre("palladion.scene.draw2-list.v1", q_leaves({draws.begin(), draws.end()})).bytes());
}

Pre card_pre(const Card& c) {
  Pre p("palladion.scene.card.v1");
  p.u64(c.plane.size());
  for (const Mat4& m : c.plane) p.f32s(m);
  p.u8(std::uint8_t(c.domain)).hash(c.content->hash);
  if (c.still) p.u8(1);
  return p;
}

Pre view_pre(const View& v) {
  Pre p("palladion.scene.view.v1");
  p.f32s(v.background).f32s(v.frame_size).f32(v.exposure_ev100).u64(v.steps.size());
  for (const CameraStep& c : v.steps)
    p.f32s(c.view_from_world).u8(std::uint8_t(c.projection)).f32(c.vertical_fov).f32(c.ortho_height).f32(c.near).f32(c.far);
  bool lens = false;
  for (const CameraStep& c : v.steps) lens = lens || c.shift[0] != 0 || c.shift[1] != 0 || c.aperture != 0;
  if (lens)
    for (const CameraStep& c : v.steps) p.f32(c.shift[0]).f32(c.shift[1]).f32(c.aperture).f32(c.focus);
  return p;
}

Pre scene3_pre(const Scene3& s) {
  Pre p("palladion.scene.scene3.v3");
  p.u64(s.lamps.size());
  for (const Lamp& l : s.lamps) {
    const LampValue& v = l.value.values[0];
    p.f32s(v.direction).f32s(v.color).f32(v.strength);
  }
  p.f32s(s.sky.values[0].overhead);
  for (double x : s.origin) p.f64(x);
  std::vector<Draw3> draws;
  s.each_draw([&](std::uint32_t, const Draw3& d) { draws.push_back(d); });
  p.hash(ir::blake3(pieces_pre("palladion.scene.draw3-list.v2", draw3_hashes(draws)).bytes()));
  std::vector<Hash> cards;
  for (const Card& c : s.cards) cards.push_back(c.leaf);
  p.hash(ir::blake3(leaves_pre("palladion.scene.card-list.v1", cards).bytes()));
  return p;
}

struct Computed {
  Bytes preimage;
  Hash hash;
};

/// A layer smeared by the shutter, over a content of two draws.
SeenLayer seen_layer() {
  SeenLayer l;
  Draw2 inside = generated_draw();
  inside.place = Place::Direct;
  inside.scene_map.reset();
  l.content = own_overlay_step({resource_draw(), inside}, {{.first = 0, .last = 2, .isolate = true}});
  for (const double x : {0.1, 1.0 / 3, 0.7}) l.seen.push_back({{1.5, 0.1, -0.1, 1.5, x, -2}, 1.0 / 3});
  l.z = 12.5f, l.blur = 0.0625f, l.opacity = 0.75f, l.brightness = 70, l.blend = S::BlendMode::Plus;
  l.entity = 7;
  return make_seen_layer(l);
}
Pre seen_layer_pre(const SeenLayer& l) {
  Pre p("palladion.scene.seen-layer.v1");
  p.hash(l.content->hash).u64(l.seen.size());
  for (const OverlayHeader& m : l.seen) {
    for (double v : m.transform) p.f64(v);
    p.f64(m.stroke_scale);
  }
  p.f32(l.z).f32(l.blur).f32(l.opacity).f32(l.brightness).u8(std::uint8_t(l.blend));
  return p;
}

/// Every kind: what hashes.cpp hashed, and its hash.
std::map<std::string, Computed> computed(const World& w, std::map<std::string, Bytes>* restated) {
  std::map<std::string, Computed> out;
  const auto put = [&](const std::string& name, const Pre& expected, auto&& fn) {
    Computed c;
    c.hash = fn(&c.preimage);
    out[name] = c;
    if (restated) (*restated)[name] = expected.bytes();
  };
  put("path32", path32_pre(kVerbs, kPoints), [&](Bytes* b) { return path32_hash(kVerbs, kPoints, b); });
  put("draw2-v2-direct", draw2_pre(w.a), [&](Bytes* b) { return draw2_hash(w.a, b); });
  put("draw2-v2-own", draw2_pre(w.b), [&](Bytes* b) { return draw2_hash(w.b, b); });
  put("draw2-v2-in-view", draw2_pre(w.c), [&](Bytes* b) { return draw2_hash(w.c, b); });
  put("draw2-v2-gradient", draw2_pre(w.g), [&](Bytes* b) { return draw2_hash(w.g, b); });
  put("draw2-v2-picture", draw2_pre(w.p), [&](Bytes* b) { return draw2_hash(w.p, b); });
  Draw2 bright = w.g;
  bright.brightness = 2.5f;
  put("draw2-v2-bright", draw2_pre(bright), [&](Bytes* b) { return draw2_hash(bright, b); });
  put("draw2-v2-field", draw2_pre(w.f), [&](Bytes* b) { return draw2_hash(w.f, b); });
  put("field", field_pre(*w.f.field), [&](Bytes* b) { return field_hash(*w.f.field, b); });
  put("draw2-v2-form", draw2_pre(w.o), [&](Bytes* b) { return draw2_hash(w.o, b); });
  put("form", form_pre(*w.o.form->form), [&](Bytes* b) { return form_hash(*w.o.form->form, b); });
  put("form-use", form_use_pre(*w.o.form), [&](Bytes* b) { return form_use_hash(*w.o.form, b); });
  FormUse torn = *w.o.form;
  torn.torn = 0.75;
  put("form-use-torn", form_use_pre(torn), [&](Bytes* b) { return form_use_hash(torn, b); });
  FormUse flat = *w.o.form;
  auto shown = std::make_shared<PictureUse>(*w.p.picture);
  shown->tinted = true;
  flat.casters.push_back({nullptr, {0.8, 0.1, -0.1, 0.9, 0.2, 1.0 / 7}, 0.3, 0.625, shown, true, 0.4});
  put("form-use-flat", form_use_pre(flat), [&](Bytes* b) { return form_use_hash(flat, b); });
  FormUse window = flat;
  window.casters.push_back(flat.casters.back());
  window.casters.back().inverse = true, window.casters.back().lamp = 1;
  window.lights.push_back(window.lights.back()), window.lights.back().which = 1;
  put("form-use-window", form_use_pre(window), [&](Bytes* b) { return form_use_hash(window, b); });
  put("rest-net", rest_net_pre(*w.f.rest->net), [&](Bytes* b) { return rest_net_hash(*w.f.rest->net, b); });
  put("rest", rest_pre(*w.f.rest), [&](Bytes* b) { return rest_hash(*w.f.rest, b); });
  put("soft-picture", soft_picture_pre(*w.p.picture->soft), [&](Bytes* b) { return soft_picture_hash(*w.p.picture->soft, b); });
  put("picture-content", picture_content_pre(*w.p.picture->soft->content),
      [&](Bytes* b) { return picture_content_hash(*w.p.picture->soft->content, b); });
  put("stop-list", stop_list_pre(*w.g.gradient->stops), [&](Bytes* b) { return stop_list_hash(*w.g.gradient->stops, b); });
  Draw3 coloured = w.m;
  coloured.color_by = ValueColor{S::SurfaceValue::Y, -1, 2, w.g.gradient->stops, 0.5f};
  coloured.casts_shadows = false;
  put("draw3-v2-mesh", draw3_pre(w.m), [&](Bytes* b) { return draw3_hash(w.m, b); });
  put("draw3-v2-kernel", draw3_pre(w.k), [&](Bytes* b) { return draw3_hash(w.k, b); });
  put("draw3-v2-coloured", draw3_pre(coloured), [&](Bytes* b) { return draw3_hash(coloured, b); });
  const auto run = draw3_hashes({w.m, w.k, coloured});
  put("run3-v1", run3_pre(run), [&](Bytes* b) { return run3_hash(run, b); });
  put("draw3-list-v2", pieces_pre("palladion.scene.draw3-list.v2", numbered(300)), [&](Bytes* b) {
    PieceList list;
    list.add(numbered(300));
    return list.done("palladion.scene.draw3-list.v2", b);
  });
  put("card-content-v3", leaves_pre("palladion.scene.card-content.v3", q_leaves({w.a, w.b})),
      [&](Bytes* b) { return card_content_hash(w.card.content->draws, {}, b); });
  {  // its groups before them, as an overlay step's
    const std::array groups = {DrawGroup{.first = 0, .last = 2, .mask_first = 1, .mask = MaskKind::Alpha, .opacity = 0.5f}};
    Pre p("palladion.scene.card-groups.v1");
    p.u64(1).u32(0).u32(2).u32(1).u8(1).u8(0).u8(0).u8(0).f32(0.5f);
    p.hash(card_content_hash(w.card.content->draws));
    put("card-content-v3-groups", p, [&](Bytes* b) { return card_content_hash(w.card.content->draws, groups, b); });
  }
  put("card", card_pre(w.card), [&](Bytes* b) { return card_leaf(w.card, b); });
  Card still = w.card;
  still.still = true;
  put("card-still", card_pre(still), [&](Bytes* b) { return card_leaf(still, b); });
  put("view", view_pre(w.v), [&](Bytes* b) { return view_hash(w.v, b); });
  put("scene3-v3", scene3_pre(w.s), [&](Bytes* b) { return scene3_hash(w.s, b); });
  // An overlay step's list over five records (a whole leaf and one past it), and the step's hash
  // with its header and without.
  const std::vector<Draw2> five = {w.b, w.a, w.c, w.a, w.b};
  const std::vector<const Draw2*> step = {&five[0], &five[1], &five[2], &five[3], &five[4]};
  const Hash list = ir::blake3(leaves_pre("palladion.scene.draw2-list.v1", q_leaves(five)).bytes());
  put("draw2-list", leaves_pre("palladion.scene.draw2-list.v1", q_leaves(five)),
      [&](Bytes* b) { return overlay_list_hash(step, b); });
  {
    Pre p("palladion.scene.overlay-step.v3");
    p.u8(0).hash(list);
    put("overlay-step-v3-bare", p, [&](Bytes* b) { return overlay_step_hash(std::nullopt, list, b); });
  }
  {
    const OverlayHeader h = header();
    Pre p("palladion.scene.overlay-step.v3");
    p.u8(1);
    for (double v : h.transform) p.f64(v);
    p.f64(h.stroke_scale).hash(list);
    put("overlay-step-v3", p, [&](Bytes* b) { return overlay_step_hash(h, list, b); });
  }
  {  // on a base: bit 1 of the first byte, the base before the list; under a header or none
    const OverlayHeader h = header();
    const Vec3 base = {0.1f, 0.2f, 0.3f};
    Pre p("palladion.scene.overlay-step.v3"), bare("palladion.scene.overlay-step.v3");
    p.u8(3);
    for (double v : h.transform) p.f64(v);
    p.f64(h.stroke_scale).f32s(base).hash(list);
    put("overlay-step-v3-base", p, [&](Bytes* b) { return overlay_step_hash(h, list, b, base); });
    bare.u8(2).f32s(base).hash(list);
    put("overlay-step-v3-bare-base", bare, [&](Bytes* b) { return overlay_step_hash(std::nullopt, list, b, base); });
  }
  {  // groups: bit 2 of the first byte, their count and their fields before the list
    const std::array groups = {
        DrawGroup{.first = 0, .last = 5, .clipped = true},
        DrawGroup{.first = 1, .last = 4, .mask_first = 3, .mask = MaskKind::Luminance, .isolate = true, .blend = schema::BlendMode::Screen, .opacity = 0.25f}};
    Pre p("palladion.scene.overlay-step.v3");
    p.u8(4).u64(2);
    p.u32(0).u32(5).u32(0).u8(0).u8(1).u8(0).u8(0).f32(1);
    p.u32(1).u32(4).u32(3).u8(2).u8(0).u8(1).u8(std::uint8_t(schema::BlendMode::Screen)).f32(0.25f);
    p.hash(list);
    put("overlay-step-v3-groups", p, [&](Bytes* b) { return overlay_step_hash(std::nullopt, list, b, std::nullopt, groups); });
  }
  // L2 at the edges of its groups: none, one leaf, one whole group, one leaf past it, two groups
  // and one leaf past them.
  for (std::size_t n : {0, 1, 512, 513, 1025}) {
    const auto leaves = numbered(n);
    put("list-" + std::to_string(n), leaves_pre("palladion.scene.overlay-step.v2", leaves), [&](Bytes* b) {
      // The framing's goldens, under the domain they were pinned with (any domain frames alike).
      return list2_hash("palladion.scene.overlay-step.v2", n, [&](std::size_t i) -> const Hash& { return leaves[i]; }, b);
    });
  }
  {
    const auto leaves = numbered(2);
    Pre g("palladion.scene.leaf-group.v1");
    g.u64(2).hash(leaves[0]).hash(leaves[1]);
    put("leaf-group", g, [&](Bytes* b) {
      return leaf_group_hash(0, 2, [&](std::size_t i) -> const Hash& { return leaves[i]; }, b);
    });
  }
  const std::vector<Hash> steps = {filled(1), filled(2)};
  Pre sections("palladion.scene.sections.v1");
  sections.hash(w.v.hash).hash(w.s.hash).u64(2).hash(steps[0]).hash(steps[1]);
  put("sections", sections, [&](Bytes* b) { return sections_digest(w.v.hash, w.s.hash, steps, b); });
  // With layers in the world: the look, whatever it is, the effects, of which there are none, and the layers' hashes.
  const SeenLayer layer = seen_layer();
  put("seen-layer", seen_layer_pre(layer), [&](Bytes* b) { return seen_layer_hash(layer, b); });
  sections.u8(0).u64(0).u64(1).hash(layer.hash);
  put("sections-world", sections, [&](Bytes* b) {
    return sections_digest(w.v.hash, w.s.hash, steps, b, S::Look::Film, {}, std::span(&layer, 1));
  });
  return out;
}

// One that does not grow has the name it had before any did.
TEST(SceneHashes, ABlurThatGrowsSaysHow) {
  const Draw2 d = picture_draw();
  SoftPicture p = *d.picture->soft;
  const Hash even = soft_picture_hash(p);
  EXPECT_EQ(even, ir::blake3(soft_picture_pre(p).bytes()));
  p.growth = {{0.5, 1.0 / 3, -0.25}, {0.125, 1e-3}};
  EXPECT_EQ(soft_picture_hash(p), ir::blake3(soft_picture_pre(p).bytes()));
  EXPECT_NE(soft_picture_hash(p), even);
}

TEST(SceneHashes, EachPreimageIsTheContractsAndHashesToItsHash) {
  const World w;
  std::map<std::string, Bytes> restated;
  const auto got = computed(w, &restated);
  for (const auto& [name, c] : got) {
    EXPECT_EQ(hex(c.preimage), hex(restated.at(name))) << name << ": the bytes hashed are not the contract's";
    EXPECT_EQ(c.hash, ir::blake3(c.preimage)) << name;
  }
  // A record's hash is of what is stored, entity aside; the direct-store encoder writes its bytes.
  Draw2 a = w.a;
  a.entity = 12345;
  EXPECT_EQ(draw2_hash(a), draw2_hash(w.a));
  Draw2 longest = w.g;
  longest.rest = w.f.rest;
  Draw2 bright = w.p;
  bright.brightness = 0.5f;
  bright.rest = w.f.rest;
  for (const Draw2* d : std::initializer_list<const Draw2*>{&w.a, &w.b, &w.c, &w.g, &w.p, &w.f, &w.o, &longest, &bright}) {
    std::uint8_t buf[2 * kRecordMax];
    const std::size_t n = encode_draw2(*d, buf);
    EXPECT_LE(n, kRecordMax);
    EXPECT_EQ(hex(Bytes(buf, buf + n)), hex(encoding(*d)));
    EXPECT_EQ(hex(draw2_encoding(*d)), hex(encoding(*d)));
  }
  EXPECT_EQ(w.b.geometry.hash, path32_hash(kVerbs, kPoints));
}

TEST(SceneHashes, SheetsAndTheirBlurLevels) {
  const World w;
  FormUse f = *w.o.form;
  f.form = make_form(0, {{.shape = FormPiece::Shape::Plane, .from = {0, 0, 1, -0.25}, .to = {0, 0, 0.1, 0}}});
  ASSERT_EQ(f.form->pieces.size(), 1u);  // the offset of a plane isn't a radius
  FormCaster& c = f.casters.emplace_back();
  auto shown = std::make_shared<PictureUse>(*w.p.picture);
  shown->soft = make_soft_picture(shown->soft->content, {0.3, 0.3}, S::Interpolation::Encoded, true).picture;
  shown->tinted = true;
  c.picture = shown, c.lamp = 0, c.shadow = true;
  std::array<double, 20> sheet{0, 0, 1, -1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0.9, 0.02, 0.04, 0.75};
  c.stands = std::make_shared<const std::array<double, 20>>(sheet);
  const auto softer = [&](double sigma) {
    auto use = std::make_shared<PictureUse>(*c.picture);
    auto soft = std::make_shared<SoftPicture>(*use->soft);
    soft->sigma = {sigma, sigma};
    soft->hash = soft_picture_hash(*soft);
    use->soft = soft;
    return use;
  };
  c.softer = {softer(0.6), softer(1.2)};
  Bytes bytes;
  const Hash first = form_use_hash(f, &bytes);
  EXPECT_EQ(hex(bytes), hex(form_use_pre(f).bytes()));
  c.shadow = false;
  EXPECT_NE(first, form_use_hash(f));
  c.shadow = true;
  c.softer[1] = softer(1.3);
  EXPECT_NE(first, form_use_hash(f));
  c.softer[1] = softer(1.2);
  for (std::size_t k = 0; k < sheet.size(); ++k) {
    auto changed = sheet;
    changed[k] += 0.01;
    c.stands = std::make_shared<const std::array<double, 20>>(changed);
    EXPECT_NE(first, form_use_hash(f)) << k;
  }
}

/// A draw's fill rule, its paint's kind, its blend mode and whether its paint lies at rest share two bytes of its hash:
/// no two of them take one bit.
TEST(SceneHashes, DrawsOfUnlikeModesAndPlacesAtRestHashApart) {
  const World w;
  std::set<Hash> seen;
  std::size_t n = 0;
  for (const bool rest : {false, true})
    for (const S::FillRule rule : {S::FillRule::NonZero, S::FillRule::EvenOdd})
      for (const S::BlendMode blend : S::EnumValuesBlendMode()) {
        Draw2 d = w.f;
        if (!rest) d.rest = nullptr;
        d.fill_rule = rule, d.blend = blend;
        seen.insert(draw2_hash(d)), ++n;
        std::uint8_t a[2 * kRecordMax];
        const std::size_t size = encode_draw2(d, a);
        EXPECT_EQ(hex(Bytes(a, a + size)), hex(draw2_encoding(d)));
      }
  EXPECT_EQ(seen.size(), n);
}

/// What light can be beyond those suns is hashed by what each step sees, whatever numbers name it.
TEST(SceneHashes, LightBeyondStillSunsIsHashedByEachStepsValues) {
  const World w;
  const auto hash = [](const Scene3& s) { return scene3_hash(s); };
  const Hash usual = hash(w.s);
  std::vector<std::pair<const char*, void (*)(Scene3&)>> edits = {
      {"angular_size", [](Scene3& s) { s.lamps[1].angular_size = 0.5f; }},
      {"casts_shadows", [](Scene3& s) { s.lamps[1].casts_shadows = false; }},
      {"a window's width", [](Scene3& s) { s.lamps[1].width = .3f, s.lamps[1].height = .4f; }},
      {"a window's height", [](Scene3& s) { s.lamps[1].width = .3f, s.lamps[1].height = .5f; }},
      {"kind", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Rectangle; }},
      {"width", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Rectangle, s.lamps[1].width = 2; }},
      {"height", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Rectangle, s.lamps[1].height = 2; }},
      {"two_sided", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Rectangle, s.lamps[1].two_sided = true; }},
      {"place", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Rectangle, s.lamps[1].value.values[0].place[12] = 1; }},
      {"at", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Ball, s.lamps[1].value.values[0].at = {0, 0, 1}; }},
      {"radius", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Ball, s.lamps[1].value.values[0].radius = 1; }},
      {"angle", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Ball, s.lamps[1].value.values[0].angle = 1; }},
      {"softness", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Ball, s.lamps[1].value.values[0].softness = 1; }},
      {"stands_in", [](Scene3& s) { s.lamps[1].kind = S::LightKind::Ball, s.lamps[1].stands_in = {0}; }},
      {"horizon", [](Scene3& s) { s.sky.values[0].horizon = {1, 1, 1}; }},
      {"ground", [](Scene3& s) { s.sky.values[0].ground = {1, 1, 1}; }},
      {"fill", [](Scene3& s) { s.fill.values = {{1, 1, 1}}; }},
      {"specular", [](Scene3& s) { s.lamps[1].value.values[0].specular = 0; }},
      {"diffuse", [](Scene3& s) { s.lamps[1].value.values[0].diffuse = 0; }},
      {"the sky's mirrored part", [](Scene3& s) { s.sky.values[0].apart = 1; }},
      {"another mirrored part", [](Scene3& s) { s.sky.values[0].apart = 1, s.sky.values[0].mirrored[2] = {1, 0, 0}; }},
      {"the fill's mirrored part", [](Scene3& s) { s.fill.values = {{{1, 1, 1}, {0, 1, 0}, 1}}; }},
      {"a picture", [](Scene3& s) { s.picture = SkyPicture{filled(3), true, {}, {{{{1, 1, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}}}, {}}}; }},
      {"another", [](Scene3& s) { s.picture = SkyPicture{filled(4), true, {}, {{{{1, 1, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}}}, {}}}; }},
      {"unseen", [](Scene3& s) { s.picture = SkyPicture{filled(3), false, {}, {{{{1, 1, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}}}, {}}}; }},
      {"turned", [](Scene3& s) { s.picture = SkyPicture{filled(3), true, {}, {{{{1, 1, 1}, {0, 1, 0, -1, 0, 0, 0, 0, 1}}}, {}}}; }},
      {"dimmed", [](Scene3& s) { s.picture = SkyPicture{filled(3), true, {}, {{{{0, 0, 0}, {1, 0, 0, 0, 1, 0, 0, 0, 1}}}, {}}}; }},
      {"with a cap", [](Scene3& s) { s.picture = SkyPicture{filled(3), true, {{{0, 0, 1}, .1f, 2}}, {{{{1, 1, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}}}, {}}}; }},
      {"of another level", [](Scene3& s) { s.picture = SkyPicture{filled(3), true, {{{0, 0, 1}, .1f, 1}}, {{{{1, 1, 1}, {1, 0, 0, 0, 1, 0, 0, 0, 1}}}, {}}}; }},
      {"a second value", [](Scene3& s) {
         s.lamps[0].value.values.push_back({{0, 1, 0}, {}, {1, 0.9f, 0.8f}, 1000});
         s.lamps[0].value.steps = {0, 1, 1};
       }},
      {"at other steps", [](Scene3& s) {
         s.lamps[0].value.values.push_back({{0, 1, 0}, {}, {1, 0.9f, 0.8f}, 1000});
         s.lamps[0].value.steps = {0, 0, 1};
       }},
  };
  std::set<Hash> seen = {usual};
  for (const auto& [what, edit] : edits) {
    Scene3 s = w.s;
    edit(s);
    EXPECT_TRUE(seen.insert(hash(s)).second) << what;
  }

  // Steps that see the same light have the same hash, in one frame and in two whose values are listed otherwise.
  Scene3 a = w.s, b = w.s;
  const LampValue one = w.s.lamps[0].value.values[0], two = {{0, 1, 0}, {}, {1, 0.9f, 0.8f}, 1000};
  a.lamps[0].value = {{one, two}, {0, 1, 0}};
  b.lamps[0].value = {{two, one}, {0, 1, 1}};
  EXPECT_EQ(light_step_hash(a, 0), light_step_hash(a, 2));
  EXPECT_NE(light_step_hash(a, 0), light_step_hash(a, 1));
  EXPECT_EQ(light_step_hash(a, 1), light_step_hash(b, 0));
  EXPECT_EQ(light_step_hash(a, 0), light_step_hash(b, 1));

  Pre p("palladion.scene.light-step.v1");
  p.u64(2);
  for (const Lamp& l : a.lamps) {
    const LampValue& v = &l == &a.lamps[0] ? two : l.value.values[0];
    p.u8(0).f32(l.angular_size).f32(0).f32(0).u8(0).u8(1);
    p.f32s(v.direction).f32s(v.place).f32s(v.color).f32(v.strength);
  }
  for (int k = 0; k < 3; ++k) p.f32s(w.s.sky.values[0].overhead);
  p.f32s(Vec3{});
  Bytes got;
  light_step_hash(a, 1, &got);
  EXPECT_EQ(hex(got), hex(p.bytes()));
}

/// Which lamp is for what is in the hash of a frame that tells of it, and in no other's.
TEST(SceneHashes, LampsForSomeThingsAreInTheHashOfTheirFrameAlone) {
  const World w;
  Bytes plain, some;
  scene3_hash(w.s, &plain);
  Scene3 s = w.s;
  s.draw_lamps = {{1, 3}}, s.lamps_of.assign(s.draw_count + s.cards.size(), 0), s.lamps_of[0] = 1;
  const Hash one = scene3_hash(s, &some);
  ASSERT_EQ(some.size(), plain.size() + 32);
  EXPECT_TRUE(std::equal(plain.begin(), plain.end(), some.begin()));
  std::set<Hash> seen{scene3_hash(w.s), one};
  s.draw_lamps[0].casts = 1;
  EXPECT_TRUE(seen.insert(scene3_hash(s)).second);
  s.lamps_of[0] = 0, s.lamps_of.back() = 1;
  EXPECT_TRUE(seen.insert(scene3_hash(s)).second);
}

/// The composite alone reads a look: another one is another frame, over the same view and the same 3D section.
TEST(SceneHashes, ALookIsInTheFramesDigestAlone) {
  World w;
  const std::vector<Hash> steps = {filled(1)};
  const Hash film = sections_digest(w.v.hash, w.s.hash, steps);
  EXPECT_EQ(sections_digest(w.v.hash, w.s.hash, steps, nullptr, S::Look::Film), film);
  EXPECT_NE(sections_digest(w.v.hash, w.s.hash, steps, nullptr, S::Look::Vivid), film);
  EXPECT_NE(sections_digest(w.v.hash, w.s.hash, steps, nullptr, S::Look::Vivid),
            sections_digest(w.v.hash, w.s.hash, steps, nullptr, S::Look::Soft));
  View v = w.v;
  v.look = S::Look::Vivid;
  EXPECT_EQ(view_hash(v), w.v.hash);
}

/// A gloss of its own is in a draw's hash, and at 1 the draw has the bytes from before there was one.
TEST(SceneHashes, ASurfacesGlossIsInItsHash) {
  World w;
  Draw3 d = w.m;
  Bytes usual, without;
  draw3_hash(d, &usual);
  std::set<Hash> seen = {draw3_hash(d)};
  for (const float s : {0.f, .5f, 2.f}) {
    d.material.specular = s;
    EXPECT_TRUE(seen.insert(draw3_hash(d, &without)).second);
    EXPECT_EQ(without.size(), draw3_length(d));
  }
  d.material.specular = 1;
  EXPECT_EQ(draw3_hash(d, &without), draw3_hash(w.m));
  EXPECT_EQ(without, usual);
}

/// What lies over a surface is in its draw's hash, each number of it, and without any the draw has the bytes from before.
TEST(SceneHashes, WhatLiesOverASurfaceIsInItsHash) {
  World w;
  Draw3 d = w.m;
  Bytes bytes;
  std::set<Hash> seen = {draw3_hash(d)};
  using L = SurfaceLayers;
  for (const L& over : {L{}, L{.coat = 1}, L{.coat = 1, .coat_roughness = .5f}, L{.sheen = {0, 1, 0}}, L{.sheen = {0, 0, 1}}, L{.sheen_roughness = .7f}, L{.anisotropy = .5f}, L{.turn = .5f}}) {
    d.layers = std::make_shared<const L>(over);
    EXPECT_TRUE(seen.insert(draw3_hash(d, &bytes)).second);
    EXPECT_EQ(bytes.size(), draw3_length(d));
  }
  d.layers = nullptr;
  EXPECT_EQ(draw3_hash(d), draw3_hash(w.m));
}

/// A surface that throws no shadow is another draw.
TEST(SceneHashes, AShadowlessSurfaceIsAnotherDraw) {
  World w;
  Draw3 d = w.m;
  ASSERT_TRUE(d.casts_shadows && d.domain == S::RadiometricDomain::SceneReferred);
  d.casts_shadows = false;
  EXPECT_NE(draw3_hash(d), draw3_hash(w.m));
}

/// C is a function of the flat list: over stretches cut anywhere, with their pieces made or not, leaves that all end a
/// piece or none that does, and stretches without a leaf.
TEST(SceneHashes, AListInStretchesHasTheFlatListsHash) {
  const std::string_view domain = "palladion.scene.draw3-list.v2";
  std::vector<std::vector<Hash>> lists = {{}, numbered(1), numbered(2000)};
  lists.push_back(numbered(200));
  for (Hash& h : lists.back()) h.bytes[0] = 128;  // each ends a piece
  lists.push_back(numbered(200));
  for (Hash& h : lists.back()) h.bytes[0] = 1;  // none does
  std::mt19937 random(7);
  for (const std::vector<Hash>& leaves : lists) {
    const Hash want = ir::blake3(pieces_pre(domain, leaves).bytes());
    for (std::size_t longest : {1, 2, 9, 40, 300, 5000})
      for (int round = 0; round < 8; ++round) {
        PieceList list;
        for (std::size_t at = 0; at < leaves.size();) {
          const std::size_t n = std::min<std::size_t>(random() % (longest + 1), leaves.size() - at);
          LeafStretch s;
          s.leaves.assign(leaves.begin() + std::ptrdiff_t(at), leaves.begin() + std::ptrdiff_t(at + n));
          if (random() % 2) make_pieces(s);
          list.add(s);
          at += n;
        }
        ASSERT_EQ(list.done(domain), want) << leaves.size() << " leaves, stretches of up to " << longest;
      }
  }
}

/// How the 3D draws stand in runs is the engine's own affair: no frame's hash tells it, so an edit that moves a border
/// changes no other frame.
TEST(SceneHashes, NoHashTellsHowDrawsStandInRuns) {
  World w;
  std::vector<Draw3> draws;
  for (int k = 0; k < 400; ++k) {
    draws.push_back(k % 3 ? w.m : w.k);
    draws.back().model = {translation(float(k), 0, -5)};
  }
  const auto hash_in = [&](std::size_t longest, std::uint64_t serial) {
    Scene3 s = w.s;
    s.runs.clear(), s.draw_count = 0;
    for (std::size_t at = 0; at < draws.size(); at += longest) {
      const auto to = std::min(draws.size(), at + longest);
      s.add(make_run3({draws.begin() + std::ptrdiff_t(at), draws.begin() + std::ptrdiff_t(to)}, {}, nullptr, serial));
    }
    return scene3_hash(s);
  };
  const Hash one = hash_in(400, 1);
  for (std::size_t longest : {1, 7, 32, 150, 400}) {
    EXPECT_EQ(hash_in(longest, 0), one) << longest;
    EXPECT_EQ(hash_in(longest, 5), one) << longest;
  }
  std::swap(draws[3], draws[4]);
  EXPECT_NE(hash_in(32, 0), one);
}

/// What is never opaque is another draw than what fades at this frame. No opaque one says it (ir::validate_snapshot).
TEST(SceneHashes, GlassIsAnotherDrawThanWhatFades) {
  Draw3 d = World().m, glass = d;
  d.translucent = glass.translucent = glass.glass = true;
  EXPECT_NE(draw3_hash(d), draw3_hash(glass));
}

/// Every field of an image on a surface makes another draw, and a draw without one is as it was.
TEST(SceneHashes, AnImageOnASurfaceIsHashedWhole) {
  World w;
  Draw3 d = w.m;
  SurfaceMap m;
  m.image = filled(7), m.to_image = {1, 0, 0, -1, 0, 1};
  d.maps = {m};
  std::set<Hash> seen{draw3_hash(w.m), draw3_hash(d)};
  const auto another = [&](auto change) {
    Draw3 x = d;
    change(x, x.maps[0]);
    EXPECT_TRUE(seen.insert(draw3_hash(x)).second);
  };
  another([](Draw3&, SurfaceMap& s) { s.kind = S::SurfaceMapKind::Emission; });
  another([](Draw3&, SurfaceMap& s) { s.image = filled(8); });
  another([](Draw3&, SurfaceMap& s) { s.to_image[4] = .5f; });
  another([](Draw3&, SurfaceMap& s) { s.wrap_u = S::Spread::Repeat; });
  another([](Draw3&, SurfaceMap& s) { s.wrap_v = S::Spread::Repeat; });
  another([](Draw3&, SurfaceMap& s) { s.pixelated = true; });
  another([](Draw3&, SurfaceMap& s) { s.alpha = true; });
  another([](Draw3&, SurfaceMap& s) { s.uv_set = 1; });
  another([](Draw3&, SurfaceMap& s) { s.strength = .5f; });
  another([](Draw3& x, SurfaceMap&) { x.cut = .5f; });
  another([](Draw3& x, SurfaceMap& s) { x.maps.push_back(s); });
}

/// Colours at a mesh's vertices, and the number of its own that a surface's colour follows, make another draw.
TEST(SceneHashes, ColoursOfVerticesAndOfAFormulaAreHashed) {
  Draw3 d = World().m, painted = d;
  painted.vertex_colors = true;
  EXPECT_NE(draw3_hash(d), draw3_hash(painted));
  d.color_by = ValueColor{S::SurfaceValue::Formula, 0, 1, make_stop_list({{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}}, S::Interpolation::OkLab, false), 1, 3};
  Draw3 other = d;
  other.color_by->output = 4;
  EXPECT_NE(draw3_hash(d), draw3_hash(other));
}

/// And a scale is told from a palette's table, and by its spacing and what has no value.
TEST(SceneHashes, AScalesReadingIsHashed) {
  World w;
  Draw3 d = w.k;
  d.color_by = ValueColor{S::SurfaceValue::X, 1, 10, make_stop_list({{0, {0, 0, 0, 1}}, {1, {1, 1, 1, 1}}}, S::Interpolation::OkLab, false)};
  Draw3 even = d, ratio = d, other = d, falls = d, moved = d;
  even.color_by->scale = ValueColor::Scale{false, false, {}, {1, 10}};
  ratio.color_by->scale = ValueColor::Scale{true, false, {}, {1, 10}};
  other.color_by->scale = ValueColor::Scale{false, false, {1, 0, 0}, {1, 10}};
  falls.color_by->scale = ValueColor::Scale{false, true, {}, {1, 10}};
  moved.color_by->scale = ValueColor::Scale{false, false, {}, {1, 11}};
  const std::array all{draw3_hash(d), draw3_hash(even), draw3_hash(ratio), draw3_hash(other), draw3_hash(falls), draw3_hash(moved)};
  for (std::size_t i = 0; i < all.size(); ++i)
    for (std::size_t k = 0; k < i; ++k) EXPECT_NE(all[i], all[k]) << i << " " << k;
}

/// So do the lines on one.
TEST(SceneHashes, TheLinesOnASurfaceAreHashedWhole) {
  World w;
  Draw3 d = w.m;
  d.lines = SurfaceLines{4, 5, {.1f, .2f, .3f, .4f}, .02f};
  std::set<Hash> seen{draw3_hash(w.m), draw3_hash(d)};
  const auto another = [&](auto change) {
    Draw3 x = d;
    change(*x.lines);
    EXPECT_TRUE(seen.insert(draw3_hash(x)).second);
  };
  another([](SurfaceLines& l) { ++l.u; });
  another([](SurfaceLines& l) { ++l.v; });
  another([](SurfaceLines& l) { std::swap(l.u, l.v); });
  for (const std::size_t c : {0, 1, 2, 3}) another([c](SurfaceLines& l) { l.color[c] += .05f; });
  another([](SurfaceLines& l) { l.width = .03f; });
  for (const std::size_t end : {0, 1}) another([end](SurfaceLines& l) { l.part[end] = .5f; });
}

/// So is all that is said of what lies painted on a draw, and where it lies.
TEST(SceneHashes, AMarkIsHashedWhole) {
  Draw3 d = World().m;
  Mark mark;
  mark.color = {.5f, .2f, .1f}, mark.size = {1, 2}, mark.near = -1, mark.far = 1, mark.full = .5f, mark.none = .2f;
  mark.image = SurfaceMap{};
  const CutterPlace here{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
  const auto of = [&](const Mark& m) {
    Draw3 x = d;
    x.marks = {{std::make_shared<const Mark>(m), {here}, false}};
    return x;
  };
  std::set<Hash> seen{draw3_hash(d), draw3_hash(of(mark))};
  const auto another = [&](auto change) {
    Mark m = mark;
    change(m);
    EXPECT_TRUE(seen.insert(draw3_hash(of(m))).second) << seen.size();
  };
  for (const std::size_t c : {0, 1, 2}) another([c](Mark& m) { m.color[c] += .1f; }), another([c](Mark& m) { m.emission[c] += .1f; });
  another([](Mark& m) { m.opacity = .5f; });
  another([](Mark& m) { m.metalness = 1; });
  another([](Mark& m) { m.roughness = .3f; });
  another([](Mark& m) { m.coat = 1; });
  another([](Mark& m) { m.coat_roughness = .3f; });
  for (bool Mark::*b : {&Mark::colors, &Mark::metals, &Mark::roughens, &Mark::glows, &Mark::coats, &Mark::sheer, &Mark::multiplies, &Mark::shades, &Mark::coat_roughens}) another([b](Mark& m) { m.*b = !(m.*b); });
  another([](Mark& m) { m.sides = S::MarkSides::Both; });
  for (const std::size_t c : {0, 1}) another([c](Mark& m) { m.size[c] = 5; });
  for (float Mark::*v : {&Mark::near, &Mark::far, &Mark::soft, &Mark::full, &Mark::none}) another([v](Mark& m) { m.*v += .125f; });
  another([](Mark& m) { m.image.reset(); });
  another([](Mark& m) { m.image->to_image[4] = .5f; });
  another([](Mark& m) { m.image->alpha = !m.image->alpha; });
  another([](Mark& m) { m.image->pixelated = !m.image->pixelated; });
  const auto elsewhere = [&](auto change) {
    Draw3 x = of(mark);
    change(x);
    EXPECT_TRUE(seen.insert(draw3_hash(x)).second);
  };
  elsewhere([](Draw3& x) { x.marks[0].into[0][9] = 1e-9; });
  elsewhere([](Draw3& x) { x.marks[0].into.push_back(x.marks[0].into[0]); });
  elsewhere([](Draw3& x) { x.marks[0].from_scene = true; });
  elsewhere([](Draw3& x) { x.marks.push_back(x.marks[0]); });
  elsewhere([](Draw3& x) { x.sheet = true; });
  elsewhere([](Draw3& x) { x.shared_fade = .5f; });
  // However many there are, what is written has the length that was made room for.
  for (const bool pictured : {false, true}) {
    if (!pictured) mark.image.reset();
    else mark.image = SurfaceMap{};
    Draw3 x = of(mark);
    for (std::size_t n = 1; n <= 64; ++n) {
      const std::size_t room = draw3_length(x);
      std::vector<std::uint8_t> out(room + 64, 0xA5);
      put_draw3(x, out.data());
      EXPECT_TRUE(std::all_of(out.begin() + std::ptrdiff_t(room), out.end(), [](std::uint8_t b) { return b == 0xA5; })) << n;
      x.marks.push_back(x.marks[0]);
    }
  }
}

/// Every field of a cut, and where a cutter stands, makes another scene; one that nothing names too, and a scene without a
/// cutter is hashed as before there were any (the goldens).
TEST(SceneHashes, ACutIsHashedWhole) {
  Draw3 d = World().m;
  d.cut_by = {0, 2}, d.body = true, d.cut_color = Vec3{.1f, .2f, .3f};
  std::set<Hash> seen{draw3_hash(World().m), draw3_hash(d)};
  const auto another = [&](auto change) {
    Draw3 x = d;
    change(x);
    EXPECT_TRUE(seen.insert(draw3_hash(x)).second);
  };
  another([](Draw3& x) { x.cut_by = {0, 1}; });
  another([](Draw3& x) { x.cut_by = {0}; });
  another([](Draw3& x) { x.body = false; });
  another([](Draw3& x) { x.joint = 1; });
  another([](Draw3& x) { x.exact.resize(1); });
  another([](Draw3& x) { x.cut_color.reset(); });
  another([](Draw3& x) { x.cut_color = Vec3{}; });
  another([](Draw3& x) { x.inside_of = 0; });
  another([](Draw3& x) { x.inside_of = 1; });
  for (const std::size_t c : {0, 1, 2}) another([c](Draw3& x) { (*x.cut_color)[c] += .1f; });
  Scene3 s;
  std::set<Hash> scenes{scene3_hash(s)};
  const auto with = [&](auto change) {
    change(s);
    EXPECT_TRUE(scenes.insert(scene3_hash(s)).second);
  };
  with([](Scene3& x) { x.cutters.resize(1), x.cutters[0].place.resize(1); });
  with([](Scene3& x) { x.cutters[0].shape = S::CutterShape::Ball; });
  with([](Scene3& x) { x.cutters[0].place[0].at[1] = 1e-9; });
  with([](Scene3& x) { x.cutters[0].place[0].turn[5] = 1; });
  with([](Scene3& x) { x.cutters[0].place.push_back(x.cutters[0].place[0]); });
  with([](Scene3& x) { x.cutters[0].exact.resize(2); });
  with([](Scene3& x) { x.cutters.push_back(x.cutters[0]); });
}

/// What a clear solid is of is hashed whole, and a draw that is none is as it was, by the bytes restated above and the goldens.
TEST(SceneHashes, WhatAClearSolidIsIsHashedWhole) {
  World w;
  EXPECT_EQ(draw3_hash(w.m), draw3_hashes(std::vector<Draw3>{w.m})[0]);
  Draw3 d = w.m;
  d.translucent = d.glass = true;
  std::set<Hash> seen{draw3_hash(d)};
  for (const Clear& c : {Clear{}, Clear{1.333f}, Clear{1.5f, .25f}, Clear{1.5f, 0, true}, Clear{1, 0, true}}) {
    d.clear = c;
    EXPECT_TRUE(seen.insert(draw3_hash(d)).second) << c.ior << ' ' << c.depth << ' ' << c.thin;
    Bytes b;
    draw3_hash(d, &b);
    EXPECT_EQ(b.size() % 64, 0u);
  }
}

TEST(SceneHashes, GoldenBytesOfEveryKind) {
  const World w;
  const auto got = computed(w, nullptr);
  if (const char* out = std::getenv("PLD_SCENE_WRITE_GOLDENS")) {
    std::ofstream f(out);
    for (const auto& [name, c] : got) f << name << ' ' << c.hash.hex() << ' ' << hex(c.preimage) << '\n';
  }
  std::ifstream in(PLD_SCENE_GOLDENS);
  ASSERT_TRUE(in) << PLD_SCENE_GOLDENS;
  std::map<std::string, std::pair<std::string, std::string>> golden;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream s(line);
    std::string name, h, pre;
    s >> name >> h >> pre;
    golden[name] = {h, pre};
  }
  EXPECT_EQ(golden.size(), got.size());
  for (const auto& [name, c] : got) {
    ASSERT_TRUE(golden.count(name)) << name << " has no golden";
    EXPECT_EQ(hex(c.preimage), golden[name].second) << name << ": preimage";
    EXPECT_EQ(c.hash.hex(), golden[name].first) << name << ": hash";
  }
}

/// A set that weighs nothing and a grain of no strength are no part of a field.
TEST(SceneHashes, WhatAFieldDoesNotReadIsNotInItsHash) {
  const FieldUse f = *field_draw().field;
  FieldUse more = f;
  more.sets.push_back({filled(14), 0, FieldSet::kNone, 0, 0, 1, 0});
  EXPECT_EQ(make_field(more)->hash, f.hash);
  FieldUse still = f, other = f;
  still.grain_strength = other.grain_strength = 0;
  other.grain = filled(15);
  other.grain_place = {};
  EXPECT_EQ(make_field(still)->hash, make_field(other)->hash);
  EXPECT_NE(make_field(still)->hash, f.hash);
}

TEST(SceneHashes, AFloatIsHashedAsItsBitsWithNothingNormalised) {
  Draw2 a = resource_draw(), b = resource_draw();
  a.opacity = 0.0f;
  b.opacity = -0.0f;
  EXPECT_NE(draw2_hash(a), draw2_hash(b));
  Draw2 c = in_view_draw(), d = in_view_draw();
  c.placement[4] = 0.0;
  d.placement[4] = -0.0;
  EXPECT_NE(draw2_hash(c), draw2_hash(d));
}

TEST(SceneHashes, APlaceHashesItsFieldsAndNoOther) {
  // What a place does not use enters no hash; the place itself does.
  Draw2 a = resource_draw(), b = resource_draw();
  b.placement = {1, 2, 3, 4, 5, 6};
  b.width_in_view = 3;
  EXPECT_EQ(draw2_hash(a), draw2_hash(b));
  Draw2 c = in_view_draw(), d = in_view_draw();
  d.transform = {9, 9, 9, 9, 9, 9};
  EXPECT_EQ(draw2_hash(c), draw2_hash(d));
  Draw2 own = resource_draw();
  own.place = Place::Own;
  own.scene_map = Affine2{};
  EXPECT_NE(draw2_hash(own), draw2_hash(resource_draw()));
  // A header that holds the identity is not an absent header.
  const Hash list = filled(3);
  EXPECT_NE(overlay_step_hash(OverlayHeader{{1, 0, 0, 1, 0, 0}, 1}, list), overlay_step_hash(std::nullopt, list));
}

// The Encoder hands BLAKE3 its parts in pieces of its own choosing (a buffer, or a long part straight
// from where it lies): the hash is BLAKE3's over the bytes in order whatever their cut, and every byte
// reaches the tap. Parts of every length about the buffer's edges, a long span of hashes and a short
// one, at every offset in the buffer.
TEST(SceneHashes, AnEncodersHashIsItsBytesWhateverTheirCut) {
  std::vector<std::uint8_t> data(5 * Encoder::kBuffer + 77);
  for (std::size_t i = 0; i < data.size(); ++i) data[i] = std::uint8_t(i * 131 + 7);
  std::vector<Hash> leaves(kLeafGroup + 3);
  for (std::size_t i = 0; i < leaves.size(); ++i) leaves[i] = ir::blake3(std::span(data).subspan(i % 64, 8));
  const std::string domain = "palladion.test.cut";
  const std::size_t K = Encoder::kBuffer;
  const std::size_t F = K - (8 + domain.size());  // the first part's length that fills the buffer exactly
  const std::vector<std::vector<std::size_t>> cuts = {
      {1}, {F - 1}, {F}, {F + 1}, {F - 1, 1}, {F, 1}, {F, K}, {F, K + 1}, {F + 1, K - 1}, {3, 2 * K, 5},
      {F, 3 * K - 1, 2}, {7, 7, 7, 4 * K}, {5 * K + 77 - 16}};
  for (const auto& cut : cuts)
    for (const bool spans : {false, true}) {
      std::vector<std::uint8_t> tap;
      Encoder e(domain, &tap);
      std::size_t at = 0;
      for (std::size_t n : cut) {
        n = std::min(n, data.size() - at);
        e.raw(data.data() + at, n);
        at += n;
      }
      if (spans) e.hashes(leaves).hashes(std::span<const Hash>(leaves).first(3)).hash(leaves[0]);
      const Hash got = e.done();
      std::vector<std::uint8_t> want;
      const std::uint64_t len = domain.size();
      want.insert(want.end(), reinterpret_cast<const std::uint8_t*>(&len), reinterpret_cast<const std::uint8_t*>(&len) + 8);
      want.insert(want.end(), domain.begin(), domain.end());
      want.insert(want.end(), data.begin(), data.begin() + std::ptrdiff_t(at));
      if (spans) {
        for (const Hash& h : leaves) want.insert(want.end(), h.bytes.begin(), h.bytes.end());
        for (std::size_t i = 0; i < 3; ++i) want.insert(want.end(), leaves[i].bytes.begin(), leaves[i].bytes.end());
        want.insert(want.end(), leaves[0].bytes.begin(), leaves[0].bytes.end());
      }
      EXPECT_EQ(tap, want) << "cut " << cut.size() << " spans " << spans;
      EXPECT_EQ(got, ir::blake3(want)) << "cut " << cut.size() << " spans " << spans;
    }
  // A group's hash over a span equals the per-leaf form's.
  const std::span<const Hash> group = std::span<const Hash>(leaves).first(kLeafGroup);
  EXPECT_EQ(leaf_group_hash(group), leaf_group_hash(0, group.size(), [&](std::size_t i) -> const Hash& { return group[i]; }));
}

}  // namespace
}  // namespace palladion::scene
