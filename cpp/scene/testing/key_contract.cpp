// The key's contract over descriptions (key_contract.h). The cases here need no package: a
// hand-built snapshot through the bridge, or descriptions written with DescriptionBuilder.
#include "palladion/scene/testing/key_contract.h"

#include <gtest/gtest.h>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/snapshot.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene::testing {

namespace S = palladion::schema;

namespace {

// ---- The rich snapshot ------------------------------------------------------------------------

S::Mat4f translation(float tx, float ty = 0) {
  const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, tx, ty, 0, 1};
  return S::Mat4f(flatbuffers::span<const float, 16>(m));
}
std::unique_ptr<S::Affine2f> affine(float a, float b, float c, float d, float e, float f) {
  const float m[6] = {a, b, c, d, e, f};
  return std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(m));
}
S::Hash256 hash_of(std::uint8_t first) {
  std::array<std::uint8_t, 32> b;
  for (std::size_t k = 0; k < 32; ++k) b[k] = std::uint8_t(first + k);
  return S::Hash256(flatbuffers::span<const std::uint8_t, 32>(b));
}

std::vector<std::uint8_t> packed(const S::FrameSnapshotT& s) {
  flatbuffers::FlatBufferBuilder fbb(4096);
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &s));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

std::unique_ptr<S::Draw2DT> fill(std::uint8_t path, float tx, bool scene_map, std::uint32_t entity) {
  auto d = std::make_unique<S::Draw2DT>();
  d->entity = entity;
  S::PathGeometryT g;
  g.path = std::make_unique<S::Hash256>(hash_of(path));
  d->geometry.Set(std::move(g));
  d->transform = affine(2, 0.25f, -0.5f, 3, tx, -1.5f);
  d->fill_rule = S::FillRule::EvenOdd;
  S::SolidPaintT paint;
  paint.color = std::make_unique<S::Vec4f>(0.25f, 0.5f, 0.75f, 0.875f);
  d->paint.Set(std::move(paint));
  d->opacity = 0.625f;
  if (scene_map) d->scene_map = affine(1.5f, -0.125f, 0.375f, 1.25f, 7, -3);
  return d;
}

std::unique_ptr<S::Draw2DT> stroke(float tx, bool scene_map, std::uint32_t entity) {
  auto d = std::make_unique<S::Draw2DT>();
  d->entity = entity;
  S::InlinePathT g;
  g.verbs = {std::uint8_t(S::PathVerb::MoveTo), std::uint8_t(S::PathVerb::LineTo), std::uint8_t(S::PathVerb::QuadTo),
             std::uint8_t(S::PathVerb::Close)};
  g.points = {S::Vec2f(-1.5f, 0.25f), S::Vec2f(2.75f, 1.125f), S::Vec2f(3.5f, -2), S::Vec2f(0.5f, -4.25f)};
  g.widths = {0.5f, 1, 1.5f, 0.75f};
  d->geometry.Set(std::move(g));
  d->transform = affine(1, 0.5f, -0.25f, 1.75f, tx, 2.5f);
  d->fill_rule = S::FillRule::NonZero;  // a stroke holds NonZero
  d->stroke = std::make_unique<S::StrokeT>();
  d->stroke->width = 0.375f;
  d->stroke->join = S::LineJoin::Miter;  // so miter_limit holds a value of its own
  d->stroke->cap = S::LineCap::Round;
  d->stroke->miter_limit = 6.5f;
  S::SolidPaintT paint;
  paint.color = std::make_unique<S::Vec4f>(0.875f, 0.125f, 0.0625f, 0.75f);
  d->paint.Set(std::move(paint));
  d->opacity = 0.9375f;
  if (scene_map) d->scene_map = affine(0.5f, 0.0625f, -0.75f, 2.25f, -5, 9);
  return d;
}

/// A gradient whose every number is its own, in [0, 1] with room for one bit where a snapshot asks it.
std::unique_ptr<S::GradientPaintT> gradient(bool radial) {
  auto g = std::make_unique<S::GradientPaintT>();
  g->stops = std::make_unique<S::GradientStopsT>();
  g->stops->places = {0.125f, 0.5f, 0.75f};
  g->stops->colors = {S::Vec4f(0.125f, 0.25f, 0.375f, 0.5f), S::Vec4f(0.625f, 0.75f, 0.875f, 0.9375f),
                      S::Vec4f(0.0625f, 0.1875f, 0.3125f, 0.4375f)};
  g->stops->interpolation = radial ? S::Interpolation::OkLab : S::Interpolation::Linear;
  g->stops->premultiplied = radial;
  g->spread = radial ? S::Spread::Repeat : S::Spread::Reflect;
  const double m[6] = {1.5, 0.25, -0.5, 2, 3.5, -4.5};
  g->place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(m));
  g->from = std::make_unique<S::Vec2>(0.75, 1.25);
  g->to = std::make_unique<S::Vec2>(2.75, -1.75);
  if (radial) g->from_radius = 0.375, g->to_radius = 5.5;
  g->alpha = 0.8125f;
  return g;
}

std::unique_ptr<S::MaterialT> material(float alpha) {
  auto m = std::make_unique<S::MaterialT>();
  m->base_color = std::make_unique<S::Vec4f>(0.5f, 0.625f, 0.75f, alpha);
  m->metalness = 0.25f;
  m->roughness = 0.75f;
  m->emission = std::make_unique<S::Vec3f>(1.5f, 2.5f, 3.5f);
  return m;
}

}  // namespace

std::vector<std::uint8_t> rich_snapshot(bool usual_light) {
  S::FrameSnapshotT s;
  s.view = std::make_unique<S::ViewSectionT>();
  s.view->background = std::make_unique<S::Vec3f>(0.125f, 0.25f, 0.375f);
  s.view->frame_size = std::make_unique<S::Vec2f>(14.25f, 8.0f);
  s.view->exposure_ev100 = 1.5f;
  for (float tx : {0.0f, 1.25f}) {
    auto c = std::make_unique<S::CameraStepT>();
    c->view_from_world = std::make_unique<S::Mat4f>(translation(tx, -10));
    c->projection = S::Projection::Perspective;
    c->vertical_fov = 0.75f;
    c->shift = std::make_unique<S::Vec2f>(0.125f, 0.25f);
    c->aperture = 0.5f, c->focus = 4;
    c->ortho_height = 0;  // unused under Perspective
    c->near = 0.125f;
    c->far = 250.0f;
    s.view->steps.push_back(std::move(c));
  }

  s.tier1 = std::make_unique<S::Tier1SectionT>();
  s.view->look = S::Look::Soft;
  s.tier1->lamps.push_back(ir::still_sun({0.0f, 0.6f, 0.8f}, {1.0f, 0.875f, 0.75f}, 1000.0f));
  s.tier1->sky = ir::even_sky({0.015625f, 0.03125f, 0.0625f});
  if (!usual_light) {  // a sun that moves, a panel, a sky by height and a fill that dims
    auto later = std::make_unique<S::LampValueT>();
    later->direction = std::make_unique<S::Vec3f>(0.0f, 0.8f, 0.6f);
    later->color = std::make_unique<S::Vec3f>(1.0f, 0.875f, 0.75f);
    later->strength = 750.0f;
    s.tier1->lamps[0]->values.push_back(std::move(later));
    s.tier1->lamps[0]->steps = {0, 1};
    auto panel = std::make_unique<S::LampT>();
    panel->kind = S::LightKind::Rectangle;
    panel->width = 3, panel->height = 1.5f;
    panel->two_sided = true;
    auto held = std::make_unique<S::LampValueT>();
    held->direction = std::make_unique<S::Vec3f>();
    held->place = std::make_unique<S::Mat4f>(translation(2, 4));
    held->color = std::make_unique<S::Vec3f>(0.5f, 0.625f, 1.0f);
    held->strength = 800.0f;
    panel->values.push_back(std::move(held));
    s.tier1->lamps.push_back(std::move(panel));
    auto ball = std::make_unique<S::LampT>();
    ball->kind = S::LightKind::Ball, ball->casts_shadows = true;
    auto spot = std::make_unique<S::LampValueT>();
    spot->direction = std::make_unique<S::Vec3f>(0.0f, 0.6f, 0.8f);
    spot->at = std::make_unique<S::Vec3f>(0.5f, -1.0f, 2.0f);
    spot->color = std::make_unique<S::Vec3f>(1.0f, 0.5f, 0.25f);
    spot->strength = 400.0f, spot->radius = 0.0625f, spot->angle = 1.25f, spot->softness = 0.375f;
    ball->values.push_back(std::move(spot));
    ball->stands_in = {0};
    s.tier1->lamps.push_back(std::move(ball));
    for (const auto& l : s.tier1->lamps) l->casts_shadows = true;
    s.tier1->draw_lamps = {S::DrawLamps(5, 6), S::DrawLamps(3, 7)};  // of the first draw, and of the card
    s.tier1->sky->values = {S::SkyValue({0.125f, 0.25f, 0.5f}, {0.5f, 0.5f, 0.625f}, {0.0625f, 0.03125f, 0.015625f}),
                            S::SkyValue({0.25f, 0.25f, 0.5f}, {0.5f, 0.5f, 0.625f}, {0.0625f, 0.03125f, 0.015625f})};
    s.tier1->sky->steps = {0, 1};
    s.tier1->fill = std::make_unique<S::FillLightT>();
    s.tier1->fill->values = {S::Vec3f(0.0625f, 0.125f, 0.25f), S::Vec3f(0.03125f, 0.0625f, 0.125f)};
    s.tier1->fill->steps = {0, 1};
    s.tier1->sent = std::make_unique<S::SentAroundT>();
    s.tier1->sent->places = {S::Vec3f(0.25f, -0.125f, 0.5f), S::Vec3f(0.5f, 1.0f, 0.75f)}, s.tier1->sent->reaches = {0.5f, 1.5f};
    for (int k = 0; k < 60; ++k) s.tier1->sent->values.push_back(0.0625f * float(k % 7) + 0.5f);
    for (std::size_t k = 0; k < 4 * 3 * ir::kSentWays; ++k) s.tier1->sent->from.push_back(0.03125f * float(k % 11) + 0.25f);
    s.tier1->sent->steps = {0, 1}, s.tier1->sent->near = 0.75f;
  }

  auto mesh = std::make_unique<S::Tier1DrawT>();
  mesh->entity = 11;
  S::MeshGeometryT mg;
  mg.mesh = std::make_unique<S::Hash256>(hash_of(1));
  mesh->geometry.Set(std::move(mg));
  mesh->model = {translation(0), translation(2.5f)};
  mesh->material = material(0.5f);
  mesh->translucent = true;
  mesh->domain = S::RadiometricDomain::SceneReferred;
  mesh->double_sided = true;
  if (!usual_light) mesh->casts_shadows = true, mesh->lamps = 1;
  s.tier1->draws.push_back(std::move(mesh));

  auto kernel = std::make_unique<S::Tier1DrawT>();
  kernel->entity = 12;
  S::KernelGeometryT kg;
  kg.kernel = std::make_unique<S::Hash256>(hash_of(33));
  kg.outputs = {3, 4, 5};
  kg.leaf_count = 2;
  kg.params = {0.0f, 1.5f, 0.5f, 1.5f};  // two leaves at each of two steps; the steps differ
  kg.u_samples = 3;
  kg.v_samples = 5;
  kg.domain = std::make_unique<S::Vec4f>(0.0f, 1.0f, -1.0f, 1.0f);
  kernel->geometry.Set(std::move(kg));
  kernel->model = {translation(-3)};
  kernel->material = material(1.0f);
  kernel->material->color_by = std::make_unique<S::ValueColorT>();
  kernel->material->color_by->value = S::SurfaceValue::X;
  kernel->material->color_by->low = -0.5f;
  kernel->material->color_by->high = 1.5f;
  kernel->material->color_by->share = 0.625f;
  kernel->material->color_by->stops = std::make_unique<S::GradientStopsT>();
  kernel->material->color_by->stops->places = {0.25f, 0.75f};
  kernel->material->color_by->stops->colors = {S::Vec4f(0.125f, 0.25f, 0.5f, 1.0f), S::Vec4f(0.75f, 0.625f, 0.375f, 1.0f)};
  kernel->material->color_by->stops->interpolation = S::Interpolation::OkLab;
  kernel->translucent = false;
  kernel->domain = S::RadiometricDomain::SceneReferred;
  kernel->double_sided = false;
  s.tier1->draws.push_back(std::move(kernel));

  auto card = std::make_unique<S::InWorldCardT>();
  card->entity = 13;
  card->plane = {translation(0, 4), translation(0.75f, 4)};
  card->domain = usual_light ? S::RadiometricDomain::DisplayReferred : S::RadiometricDomain::SceneReferred;
  if (!usual_light) card->lamps = 2;
  card->draws.push_back(fill(65, 0.5f, false, 14));  // a card's draw carries no scene map
  card->draws.push_back(stroke(0.25f, false, 15));
  card->groups.emplace_back(0, 2, 1, S::MaskKind::Alpha, false, true, S::BlendMode::Multiply, 0.5f);
  s.tier1->cards.push_back(std::move(card));

  s.overlay = std::make_unique<S::OverlaySectionT>();
  for (float tx : {0.0f, 3.0f}) {
    auto step = std::make_unique<S::OverlayStepT>();
    step->draws.push_back(fill(97, tx, true, 21));
    step->draws.push_back(stroke(tx, true, 22));
    s.overlay->steps.push_back(std::move(step));
  }
  auto linear = fill(98, 1, true, 23);
  S::LinearPaintT lp;
  lp.gradient = gradient(false);
  linear->paint.Set(std::move(lp));
  s.overlay->steps[1]->draws.push_back(std::move(linear));
  auto radial = stroke(2, true, 24);
  S::RadialPaintT rp;
  rp.gradient = gradient(true);
  radial->paint.Set(std::move(rp));
  s.overlay->steps[1]->draws.push_back(std::move(radial));
  return packed(s);
}

std::vector<std::uint8_t> blended_snapshot() {
  S::FrameSnapshotT s;
  s.view = std::make_unique<S::ViewSectionT>();
  s.view->background = std::make_unique<S::Vec3f>(0.125f, 0.25f, 0.375f);
  s.view->frame_size = std::make_unique<S::Vec2f>(14.25f, 8.0f);
  s.view->exposure_ev100 = 0;  // it exposes nothing
  auto c = std::make_unique<S::CameraStepT>();
  c->view_from_world = std::make_unique<S::Mat4f>(translation(0));
  c->projection = S::Projection::Perspective;
  s.view->steps.push_back(std::move(c));
  s.tier1 = std::make_unique<S::Tier1SectionT>();
  s.overlay = std::make_unique<S::OverlaySectionT>();
  s.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
  S::OverlayStepT& step = *s.overlay->steps[0];
  step.draws.push_back(fill(97, 0, false, 21));
  step.draws.push_back(fill(98, 1, false, 22));
  step.draws[1]->blend = S::BlendMode::Multiply;
  for (const std::uint32_t k : {99u, 100u, 101u}) step.draws.push_back(fill(k, 0, false, k - 76));  // a clip, content, a mask
  step.groups.emplace_back(2, 5, 4, S::MaskKind::Luminance, true, true, S::BlendMode::Screen, 0.25f);
  step.base = std::make_unique<S::Vec3f>(0.125f, 0.25f, 0.375f);
  s.finish = std::make_unique<S::FinishSectionT>();
  S::FinishSectionT& f = *s.finish;
  f.above_white = true;
  f.bloom = 0.25f, f.bloom_from = 1.5f, f.halation = 0.375f;
  f.contrast = 1.25f, f.contrast_around = 0.625f, f.saturation = 0.75f;
  f.tint_darks = std::make_unique<S::Vec3f>(-0.125f, 0.0625f, 0.25f);
  f.tint_lights = std::make_unique<S::Vec3f>(0.1875f, 0.03125f, -0.375f);
  f.grain = 0.0078125f, f.exposure = 2, f.glare = 0.5f, f.vignette = 0.75f, f.time = 0x0102030405060708;
  f.fixed = std::make_unique<S::OverlayStepT>();
  f.fixed->draws.push_back(fill(102, 0, false, 26));
  return packed(s);
}

std::vector<std::uint8_t> world_snapshot() {
  std::unique_ptr<S::FrameSnapshotT> s(flatbuffers::GetRoot<S::FrameSnapshot>(blended_snapshot().data())->UnPack());
  s->overlay->steps[0]->base.reset();
  s->overlay->steps[0]->draws[0]->brightness = 0.375f;
  s->world = std::make_unique<S::WorldSectionT>();
  for (const std::uint32_t k : {0u, 1u}) {
    auto l = std::make_unique<S::SeenLayerT>();
    l->entity = 40 + k;
    l->draws.push_back(fill(102 + 2 * k, 0, false, 41 + 2 * k));
    l->draws.push_back(fill(103 + 2 * k, 1, false, 42 + 2 * k));
    l->draws[1]->brightness = 3.0f;
    l->groups.emplace_back(0, 2, 0, S::MaskKind::None, true, false, S::BlendMode::Normal, 0.5f);
    for (std::uint32_t m = 0; m < (k ? 3 : 1); ++m) {
      const double map[6] = {1.25, 0.1, -0.1, 1.25, 0.3 * m, -0.2};
      l->seen.emplace_back(S::Affine2d(flatbuffers::span<const double, 6>(map)), 1.25);
    }
    l->z = 12.5f - 6 * k, l->blur = 0.125f * (1 + k), l->opacity = 0.75f, l->brightness = 2.5f;
    l->blend = k ? S::BlendMode::Multiply : S::BlendMode::Normal;
    s->world->layers.push_back(std::move(l));
  }
  return packed(*s);
}

void stored_bytes(const reflection::Object& o, const flatbuffers::Table& t, const std::uint8_t* base,
                  const std::string& path, std::vector<StoredByte>& out, std::set<std::string>& fields) {
  const reflection::Schema& schema = ir::schema();
  for (const reflection::Field* f : ir::fields_by_id(o)) {
    const reflection::Type& type = *f->type();
    const std::string name = o.name()->str() + "." + f->name()->str();
    const std::string at = path + "." + f->name()->str();
    const auto bytes = [&](const std::uint8_t* p, std::size_t n, const std::string& where) {
      for (std::size_t k = 0; k < n; ++k)
        out.push_back({where + "[byte " + std::to_string(k) + "]", std::size_t(p + k - base), name});
    };
    switch (type.base_type()) {
      case reflection::UType:
        continue;
      case reflection::Obj: {
        const reflection::Object& sub = *schema.objects()->Get(type.index());
        if (sub.is_struct()) {
          const std::uint8_t* p = t.GetStruct<const std::uint8_t*>(f->offset());
          if (!p) continue;
          fields.insert(name);
          bytes(p, std::size_t(sub.bytesize()), at);
        } else if (const auto* child = t.GetPointer<const flatbuffers::Table*>(f->offset())) {
          fields.insert(name);
          stored_bytes(sub, *child, base, at, out, fields);
        }
        break;
      }
      case reflection::Union: {
        const auto tag = t.GetField<std::uint8_t>(std::uint16_t(f->offset() - 2), 0);
        const auto* child = t.GetPointer<const flatbuffers::Table*>(f->offset());
        if (!child || tag == 0) continue;
        const reflection::EnumVal* member = schema.enums()->Get(type.index())->values()->LookupByKey(tag);
        fields.insert(name);
        stored_bytes(*schema.objects()->Get(member->union_type()->index()), *child, base, at, out, fields);
        break;
      }
      case reflection::Vector: {
        const auto* v = t.GetPointer<const flatbuffers::VectorOfAny*>(f->offset());
        if (!v || v->size() == 0) continue;
        fields.insert(name);
        if (type.element() == reflection::Obj && !schema.objects()->Get(type.index())->is_struct()) {
          const auto* tables = reinterpret_cast<const flatbuffers::Vector<flatbuffers::Offset<flatbuffers::Table>>*>(v);
          for (flatbuffers::uoffset_t k = 0; k < tables->size(); ++k)
            stored_bytes(*schema.objects()->Get(type.index()), *tables->Get(k), base, at + "[" + std::to_string(k) + "]",
                         out, fields);
        } else {
          const std::size_t elem = type.element() == reflection::Obj
                                       ? std::size_t(schema.objects()->Get(type.index())->bytesize())
                                       : flatbuffers::GetTypeSize(type.element());
          bytes(v->Data(), v->size() * elem, at);
        }
        break;
      }
      default: {
        const std::uint8_t* p = t.GetAddressOf(f->offset());
        if (!p) continue;
        fields.insert(name);
        bytes(p, flatbuffers::GetTypeSize(type.base_type()), at);
      }
    }
  }
}

namespace {

void reachable(const reflection::Object& o, std::set<std::string>& fields, std::set<const reflection::Object*>& seen) {
  if (!seen.insert(&o).second) return;
  const reflection::Schema& schema = ir::schema();
  for (const reflection::Field* f : ir::fields_by_id(o)) {
    const reflection::Type& t = *f->type();
    if (t.base_type() == reflection::UType) continue;
    fields.insert(o.name()->str() + "." + f->name()->str());
    if (t.base_type() == reflection::Union) {
      for (const reflection::EnumVal* v : *schema.enums()->Get(t.index())->values())
        if (v->value() != 0) reachable(*schema.objects()->Get(v->union_type()->index()), fields, seen);
    } else if ((t.base_type() == reflection::Obj ||
                (t.base_type() == reflection::Vector && t.element() == reflection::Obj)) &&
               !schema.objects()->Get(t.index())->is_struct()) {
      reachable(*schema.objects()->Get(t.index()), fields, seen);
    }
  }
}

}  // namespace

std::set<std::string> reachable_fields() {
  std::set<std::string> all;
  std::set<const reflection::Object*> seen;
  reachable(ir::object_of<S::FrameSnapshot>(), all, seen);
  return all;
}

bool names_a_light(const std::string& field) {
  static const std::set<std::string> fields = {"palladion.schema.Lamp.kind", "palladion.schema.Lamp.steps",
                                               "palladion.schema.LampValue.radius", "palladion.schema.LampValue.angle",
                                               "palladion.schema.LampValue.softness",
                                               "palladion.schema.SkyLight.steps", "palladion.schema.FillLight.steps", "palladion.schema.SentAround.steps",
                                               "palladion.schema.Tier1Draw.lamps", "palladion.schema.InWorldCard.lamps"};
  return fields.count(field) != 0;
}

bool non_semantic(const std::string& field) {
  const reflection::Object& o = ir::object(field.substr(0, field.rfind('.')));
  const std::string name = field.substr(field.rfind('.') + 1);
  for (const reflection::Field* f : *o.fields())
    if (f->name()->str() == name) return ir::has_attribute(*f, "non_semantic");
  ADD_FAILURE() << field << " is not a field of its table";
  return false;
}

// ---- The cases --------------------------------------------------------------------------------

namespace {

std::shared_ptr<const FrameDescription> describe(const std::vector<std::uint8_t>& bytes) {
  ir::Diagnostics d;
  auto out = describe_snapshot(bytes, d);
  for (const auto& item : d.items()) ADD_FAILURE() << item.message;
  return out;
}

/// Changing any one field the binary schema reaches from FrameSnapshot and does not mark
/// non_semantic changes the key; changing an entity id does not (the form of the present
/// FrameKeys.EverySemanticSnapshotFieldChangesTheKeyAndEntityIdsDoNot, over descriptions).
void every_semantic_field_changes_the_key(const KeyFn& key) {
  std::set<std::string> fields;
  std::size_t semantic = 0, entity = 0;
  const auto each_byte = [&](const std::vector<std::uint8_t>& bytes, std::uint32_t steps, std::string_view under) {
    const ir::Diagnostics valid = ir::validate_snapshot(bytes, steps);
    for (const auto& item : valid.items()) ADD_FAILURE() << "the snapshot: " << item.message;
    const auto base = describe(bytes);
    ASSERT_TRUE(base);
    const ir::Hash k0 = key(*base);
    std::vector<StoredByte> positions;
    stored_bytes(ir::object_of<S::FrameSnapshot>(), *flatbuffers::GetRoot<flatbuffers::Table>(bytes.data()),
                 bytes.data(), "snapshot", positions, fields);
    for (const StoredByte& at : positions) {
      if (!at.path.starts_with(under)) continue;
      std::vector<std::uint8_t> changed = bytes;
      changed[at.offset] ^= 0x01;
      // A light of another kind has other fields (a sun no radius), and a step names a value that is there: such a change is refused.
      if (ir::Diagnostics why; names_a_light(at.field) && !describe_snapshot(changed, why)) continue;
      const auto d = describe(changed);
      ASSERT_TRUE(d) << at.path;
      if (non_semantic(at.field)) {
        EXPECT_EQ(key(*d), k0) << at.path << " (non_semantic) changes the key";
        ++entity;
      } else {
        EXPECT_NE(key(*d), k0) << at.path << " does not change the key";
        ++semantic;
      }
    }
  };
  each_byte(rich_snapshot(), 2, "snapshot");
  each_byte(rich_snapshot(true), 2, "snapshot.tier1");  // light as it was before the lamps' kinds, which has bytes of its own
  each_byte(blended_snapshot(), 1, "snapshot.overlay");  // without 3D no camera is seen, and a key may leave it out
  each_byte(world_snapshot(), 1, "snapshot.world");
  each_byte(world_snapshot(), 1, "snapshot.overlay");
  each_byte(blended_snapshot(), 1, "snapshot.finish");
  // These hold every field the schema reaches, so each was changed above: a field added
  // to snapshot.fbs fails here until one of them, and so the description, holds it.
  std::set<std::string> ids;
  for (const std::string& f : reachable_fields()) {
    EXPECT_TRUE(fields.count(f)) << f << " is held by no snapshot";
    if (non_semantic(f)) ids.insert(f);
  }
  EXPECT_EQ(ids, (std::set<std::string>{"palladion.schema.Draw2D.entity", "palladion.schema.InWorldCard.entity",
                                        "palladion.schema.SeenLayer.entity", "palladion.schema.Tier1Draw.entity"}));

  EXPECT_GT(semantic, 1000u);
  // Entity ids of four bytes: seventeen, the 3D section's again, two layers' with their four draws', and five over them.
  EXPECT_EQ(entity, 4u * (17u + 5u + 6u + 5u));
}

Draw2 solid(std::uint8_t path, float tx, std::uint32_t entity = 0) {
  Draw2 d;
  ir::Hash h;
  for (std::size_t k = 0; k < 32; ++k) h.bytes[k] = std::uint8_t(path + k);
  d.geometry = GeometryRef::resource(h);
  d.transform = {1, 0, 0, 1, tx, 0};
  d.color = {1, 0.5f, 0.25f, 1};
  d.opacity = 1;
  d.entity = entity;
  return d;
}

View plain_view() {
  View v;
  v.frame_size = {16, 9};
  CameraStep sentinel;
  sentinel.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  v.steps.push_back(sentinel);
  return v;
}

std::shared_ptr<const FrameDescription> overlay_only(std::vector<std::vector<Draw2>> steps) {
  DescriptionBuilder b;
  b.view(plain_view());
  for (auto& s : steps) b.overlay_step(std::move(s));
  return b.finish();
}

/// Paint order is in the key: the same draws in another order are another frame.
void paint_order_changes_the_key(const KeyFn& key) {
  const Draw2 a = solid(1, 0), b = solid(2, 1);
  EXPECT_NE(key(*overlay_only({{a, b}})), key(*overlay_only({{b, a}})));
}

/// A section boundary is in the key: the same draws split across shutter steps differently, or
/// moved between a card's content and the overlay, are another frame.
void section_boundaries_change_the_key(const KeyFn& key) {
  const Draw2 a = solid(1, 0), b = solid(2, 1), c = solid(3, 2);
  EXPECT_NE(key(*overlay_only({{a, b}, {c}})), key(*overlay_only({{a}, {b, c}})));
  EXPECT_NE(key(*overlay_only({{a}})), key(*overlay_only({{a}, {a, b}})));

  const Mat4 plane = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -5, 1};
  const auto with_card = [&](std::vector<Draw2> content, std::vector<Draw2> overlay) {
    DescriptionBuilder x;
    x.view(plain_view());
    x.card({plane}, schema::RadiometricDomain::DisplayReferred, std::move(content));
    x.overlay_step(std::move(overlay));
    return x.finish();
  };
  EXPECT_NE(key(*with_card({a, b}, {})), key(*with_card({a}, {b})));
  EXPECT_NE(key(*with_card({}, {a})), key(*with_card({a}, {})));
}

/// Geometry counts by content and by kind: two Path32 objects of the same verbs and points are
/// one geometry, and a resource is never taken for a generated path of the same hash.
void geometry_counts_by_content(const KeyFn& key) {
  const std::vector<std::uint8_t> verbs = {0, 1, 1, 4};
  const std::vector<Vec2> points = {{0, 0}, {1, 0}, {1, 1}, {0, 0}};
  Draw2 x = solid(1, 0), y = solid(1, 0);
  x.geometry = GeometryRef::generated(make_path32(verbs, points));
  y.geometry = GeometryRef::generated(make_path32(verbs, points));
  EXPECT_EQ(key(*overlay_only({{x}})), key(*overlay_only({{y}})));
  Draw2 z = solid(1, 0);
  z.geometry = GeometryRef::resource(x.geometry.hash);
  EXPECT_NE(key(*overlay_only({{x}})), key(*overlay_only({{z}})));
  std::vector<Vec2> moved = points;
  moved[2][1] = 1.5f;
  y.geometry = GeometryRef::generated(make_path32(verbs, moved));
  EXPECT_NE(key(*overlay_only({{x}})), key(*overlay_only({{y}})));
}

/// How records are grouped into blocks, and what a description pins, never enter the key.
void bookkeeping_never_enters_the_key(const KeyFn& key) {
  const Draw2 a = solid(1, 0, 5), b = solid(2, 1, 6);
  const auto one_block = overlay_only({{a, b}});
  // The same draws, each in a block of its own (as resident and per-frame records are held).
  auto first = std::make_shared<std::vector<Draw2>>(std::vector<Draw2>{a});
  auto second = std::make_shared<std::vector<Draw2>>(std::vector<Draw2>{b});
  auto d = std::make_shared<FrameDescription>(*overlay_only({}));
  d->overlay = {make_overlay_step({&(*first)[0], &(*second)[0]}, {first, second}, std::nullopt)};
  d->pins.push_back(std::make_shared<int>(7));
  d->digest = sections_digest(d->view->hash, d->scene3->hash, std::vector<ir::Hash>{d->overlay[0]->hash});
  EXPECT_EQ(key(*one_block), key(*d));
  // And entity ids written by hand stay out of it too.
  EXPECT_EQ(key(*overlay_only({{solid(1, 0, 1), solid(2, 1, 2)}})), key(*one_block));
}

}  // namespace

const std::vector<KeyCase>& key_contract_cases() {
  static std::vector<KeyCase> cases = {
      {"EverySemanticSnapshotFieldChangesTheKeyAndEntityIdsDoNot", every_semantic_field_changes_the_key},
      {"PaintOrderChangesTheKey", paint_order_changes_the_key},
      {"SectionBoundariesChangeTheKey", section_boundaries_change_the_key},
      {"GeometryCountsByContentAndKind", geometry_counts_by_content},
      {"BookkeepingNeverEntersTheKey", bookkeeping_never_enters_the_key},
  };
  static const bool with_packages = [] {
    for (KeyCase& c : package_key_cases()) cases.push_back(std::move(c));
    return true;
  }();
  (void)with_packages;
  return cases;
}

namespace {

class CaseTest : public ::testing::Test {
 public:
  CaseTest(const KeyCase* c, KeyFn key) : case_(c), key_(std::move(key)) {}
  void TestBody() override { case_->run(key_); }

 private:
  const KeyCase* case_;
  KeyFn key_;
};

}  // namespace

void register_key_contract(std::string_view suite, KeyFn key) {
  const std::string name(suite);
  for (const KeyCase& c : key_contract_cases())
    ::testing::RegisterTest(name.c_str(), c.name.c_str(), nullptr, nullptr, __FILE__, __LINE__,
                            [c = &c, key]() -> ::testing::Test* { return new CaseTest(c, key); });
}

}  // namespace palladion::scene::testing
