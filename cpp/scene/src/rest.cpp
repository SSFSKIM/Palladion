#include "palladion/scene/rest.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::scene {

Hash rest_net_hash(const RestNet& n, Bytes* preimage) {
  Encoder e(kRestNetDomain, preimage);
  e.count(n.places).raw(n.places.data(), n.places.size() * sizeof(Vec2));
  e.count(n.triangles).raw(n.triangles.data(), n.triangles.size() * 4);
  return e.done();
}

Hash rest_hash(const Rest& r, Bytes* preimage) {
  Encoder e(kRestDomain, preimage);
  e.hash(r.net ? r.net->hash : Hash{}).count(r.corners).raw(r.corners.data(), r.corners.size() * sizeof(Vec2)).raw(r.place.data(), sizeof r.place);
  return e.done();
}

Hash field_hash(const FieldUse& f, Bytes* preimage) {
  Encoder e(kFieldDomain, preimage);
  const auto real = [&](double v) { e.raw(&v, sizeof v); };
  e.hash(f.stops ? f.stops->hash : Hash{});
  real(f.from), real(f.to);
  e.raw(f.place.data(), sizeof f.place);
  real(f.width), real(f.height), real(f.offset), real(f.softness);
  e.count(f.sets);
  for (const FieldSet& s : f.sets) {
    e.hash(s.picture).u8(s.distance).u8(s.softness);
    real(s.weight), real(s.low), real(s.high), real(s.softness_high);
  }
  e.u8(f.keeps_width).hash(f.grain);
  if (!f.grain.is_zero()) e.u8(std::uint8_t(f.grain_u)).u8(std::uint8_t(f.grain_v)).raw(f.grain_place.data(), sizeof f.grain_place), real(f.grain_strength);
  return e.done();
}

Hash form_hash(const Form& f, Bytes* preimage) {
  Encoder e(kFormDomain, preimage);
  const auto real = [&](double v) { e.raw(&v, sizeof v); };
  real(f.melt);
  e.count(f.pieces);
  for (const FormPiece& p : f.pieces) {
    e.u8(std::uint8_t(p.shape)).raw(p.from.data(), sizeof p.from).raw(p.to.data(), sizeof p.to);
    real(p.flat);
    if (p.shape != FormPiece::Shape::Picture) continue;
    e.hash(p.picture).u8(p.channel).raw(p.place.data(), sizeof p.place);
    real(p.width), real(p.height), real(p.low), real(p.high);
  }
  return e.done();
}

namespace {
void shares_in(Encoder& key, const std::vector<std::shared_ptr<const WideShares>>& all) {
  key.count(all);
  for (const auto& s : all) {
    key.u8(s != nullptr);
    if (s) key.count(s->gives).raw(s->gives.data(), s->gives.size() * sizeof(double)), shares_in(key, s->within);
  }
}
}  // namespace

Hash wide_room_hash(const WideRoom& room) {
  Encoder key("palladion.wide.direct.v1");
  key.raw(&room.factor, sizeof(double)).raw(&room.closed, sizeof(double)).count(room.sheets);
  for (const auto& s : room.sheets) {
    key.u8(std::uint8_t(s.kind)).raw(s.sheet.data(), sizeof s.sheet).hash(s.picture->hash)
      .raw(&s.strength, sizeof(double)).count(s.gives).raw(s.gives.data(), s.gives.size() * sizeof(double));
    shares_in(key, s.within);
  }
  key.count(room.skies);
  for (const auto& sky : room.skies) key.count(sky).raw(sky.data(), sky.size() * sizeof(sky[0]));
  return key.done();
}

Hash form_use_hash(const FormUse& f, Bytes* preimage) {
  Encoder e(kFormUseDomain, preimage);
  const auto real = [&](double v) { e.raw(&v, sizeof v); };
  e.hash(f.form ? f.form->hash : Hash{}).raw(f.place.data(), sizeof f.place).f32s(f.base);
  e.count(f.lights);
  for (const FormLight& l : f.lights) {
    e.hash(l.stops ? l.stops->hash : Hash{}).u8(std::uint8_t(l.far | l.add << 1 | l.on_base << 2)).raw(l.lamp.data(), sizeof l.lamp);
    for (const double v : {l.from, l.to, l.at, l.softness, l.gain, l.cut, l.reach, l.rim_from, l.rim_to, l.grain}) real(v);
    if (l.on_base) e.raw(l.factor.data(), sizeof l.factor), real(l.sheen);
  }
  e.hash(f.strokes);
  if (!f.strokes.is_zero()) e.u8(std::uint8_t(f.strokes_u)).u8(std::uint8_t(f.strokes_v)).raw(f.strokes_place.data(), sizeof f.strokes_place), real(f.stroke_reach), real(f.stroke_share);
  if (!f.strokes.is_zero() && f.torn != 0) real(f.torn);
  if (f.surface) e.hash(draw2_hash(surface_draw(*f.surface, {}))).u8(f.surface->at_rest).raw(f.shade.data(), sizeof f.shade), real(f.shade_sheen);
  if (!f.casters.empty()) {
    e.count(f.casters);
    for (const FormCaster& c : f.casters) {
      e.hash(c.form ? c.form->hash : Hash{}).raw(c.place.data(), sizeof c.place), real(c.rise), real(c.alpha);
      if (!c.picture) continue;
      const auto picture = [&](const PictureUse& p) { e.hash(p.soft->hash).raw(p.place.data(), sizeof p.place); };
      picture(*c.picture);
      e.u8(std::uint8_t(c.lies | c.inverse << 1 | c.over_all << 2 | bool(c.stands) << 3 | c.shadow << 4)).u32(std::uint32_t(c.lamp)), real(c.far);
      if (c.stands) {
        e.raw(c.stands->data(), sizeof *c.stands).count(c.softer);
        for (const auto& level : c.softer) picture(*level);
      }
    }
    real(f.shadow_reach), real(f.shadow_softness), real(f.shadow_lift), real(f.shadow_spread);
    for (const FormLight& l : f.lights) real(l.shadowed);
    if (std::ranges::any_of(f.casters, [](const FormCaster& c) { return c.lamp >= 0; }))
      for (const FormLight& l : f.lights) e.u32(l.which);
  }
  if (f.returning != FormUse::Return::None) e.u8(std::uint8_t(f.returning)), real(f.gives);
  if (f.wide) e.u8(1).hash(f.wide->room->hash.is_zero() ? wide_room_hash(*f.wide->room) : f.wide->room->hash).raw(f.wide->drawing.data(), sizeof f.wide->drawing).raw(f.wide->standing.data(), sizeof f.wide->standing);
  if (f.wide || f.wide_gain != 1) real(f.wide_gain);
  if (f.wide) e.count(f.wide->omit).raw(f.wide->omit.data(), f.wide->omit.size()*sizeof(std::uint32_t));
  return e.done();
}

Hash shader_use_hash(const ShaderUse& u, Bytes* preimage) {
  Encoder e(kShaderUseDomain, preimage);
  e.hash(u.call ? u.call->hash : Hash{}).raw(u.place.data(), sizeof u.place).raw(u.box.data(), sizeof u.box);
  return e.done();
}

Draw2 surface_draw(const FormSurface& s, Draw2 d) {
  d.paint = s.paint, d.color = s.color, d.opacity = 1, d.blend = schema::BlendMode::Normal;
  d.gradient = s.gradient, d.picture = s.picture, d.field = s.field, d.shader = s.shader, d.form = nullptr, d.edge = nullptr;
  if (!s.at_rest) d.rest = nullptr;
  return d;
}

Hash edge_hash(const EdgeUse& f, Bytes* preimage) {
  Encoder e(kEdgeDomain, preimage);
  const auto real = [&](double v) { e.raw(&v, sizeof v); };
  real(f.softness);
  e.count(f.places);
  for (const EdgePlace& p : f.places) e.raw(p.at.data(), sizeof p.at), real(p.softness);
  e.hash(f.stops ? f.stops->hash : Hash{});
  if (f.stops) real(f.from), real(f.to);
  e.hash(f.grain.hash);
  return e.done();
}

Hash grain_hash(const Grain& g, Bytes* preimage) {
  if (g.image.is_zero()) return {};
  Encoder e(kGrainDomain, preimage);
  e.hash(g.image).u8(std::uint8_t(g.wrap_u)).u8(std::uint8_t(g.wrap_v)).raw(g.place.data(), sizeof g.place).raw(&g.strength, sizeof g.strength);
  return e.done();
}

Grain make_grain(Grain grain) {
  if (grain.image.is_zero() || !(grain.strength > 0)) return {};
  grain.hash = grain_hash(grain);
  return grain;
}

std::shared_ptr<const RestNet> make_rest_net(std::vector<Vec2> places, std::vector<std::uint32_t> triangles) {
  if (triangles.size() % 3 != 0 || std::ranges::any_of(triangles, [&](std::uint32_t v) { return v >= places.size(); }))
    throw std::invalid_argument("a net at rest whose triangles name corners it does not have");
  auto n = std::make_shared<RestNet>(RestNet{std::move(places), std::move(triangles), {}});
  n->hash = rest_net_hash(*n);
  return n;
}

std::shared_ptr<const Rest> make_rest(std::shared_ptr<const RestNet> net, std::vector<Vec2> corners, const Affine2d& place) {
  if (!net || corners.size() != net->places.size()) throw std::invalid_argument("a net with another number of corners than it has at rest");
  auto r = std::make_shared<Rest>(Rest{std::move(net), std::move(corners), place, {}});
  r->hash = rest_hash(*r);
  return r;
}

std::shared_ptr<const FieldUse> make_field(FieldUse field) {
  std::erase_if(field.sets, [](const FieldSet& s) { return s.weight == 0; });
  if (field.grain_strength == 0) field.grain = {};
  field.hash = field_hash(field);
  return std::make_shared<const FieldUse>(std::move(field));
}

std::shared_ptr<const Form> make_form(double melt, std::vector<FormPiece> pieces) {
  std::erase_if(pieces, [](const FormPiece& p) {
    return (p.shape != FormPiece::Shape::Plane && p.from[3] < 0) || (p.shape == FormPiece::Shape::Capsule && p.to[3] < 0);
  });
  auto f = std::make_shared<Form>(Form{melt, std::move(pieces), {}});
  f->hash = form_hash(*f);
  return f;
}

std::shared_ptr<const FormUse> make_form_use(FormUse form) {
  if (form.wide && form.wide->room->hash.is_zero()) {
    auto room = std::make_shared<WideRoom>(*form.wide->room);
    room->hash = wide_room_hash(*room);
    auto use = std::make_shared<WideUse>(*form.wide);
    use->room = std::move(room);
    form.wide = std::move(use);
  }
  form.hash = form_use_hash(form);
  return std::make_shared<const FormUse>(std::move(form));
}

std::shared_ptr<const ShaderUse> make_shader_use(ShaderUse use) {
  use.hash = shader_use_hash(use);
  return std::make_shared<const ShaderUse>(std::move(use));
}

std::shared_ptr<const EdgeUse> make_edge(EdgeUse edge) {
  edge.hash = edge_hash(edge);
  return std::make_shared<const EdgeUse>(std::move(edge));
}

}  // namespace palladion::scene
