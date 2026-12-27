#include "palladion/scene/bridge.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/verifier.h"
#include "palladion/ir/snapshot.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene {

namespace S = palladion::schema;

namespace {

// What the bridge carries, member for member: a union member appended to the schema is refused
// (describe) until a record holds it, and the reflection walk of the key tests fails until then.
static_assert(S::Geometry2D::MAX == S::Geometry2D::InlinePath, "bridge: a new Geometry2D member");
static_assert(S::Paint2D::MAX == S::Paint2D::RadialPaint, "bridge: a new Paint2D member");
static_assert(S::Tier1Geometry::MAX == S::Tier1Geometry::KernelGeometry, "bridge: a new Tier1Geometry member");

static_assert(sizeof(S::Vec2f) == sizeof(Vec2) && sizeof(S::Mat4f) == sizeof(Mat4));

template <std::size_t N, class A>
std::array<float, N> floats(const A& a) {
  std::array<float, N> out;
  for (std::size_t k = 0; k < N; ++k) out[k] = a.Get(flatbuffers::uoffset_t(k));
  return out;
}
Vec2 vec(const S::Vec2f& v) { return {v.x(), v.y()}; }
Vec3 vec(const S::Vec3f& v) { return {v.x(), v.y(), v.z()}; }
Vec4 vec(const S::Vec4f& v) { return {v.x(), v.y(), v.z(), v.w()}; }
Mat4 mat(const S::Mat4f& m) { return floats<16>(*m.m()); }
Affine2 affine(const S::Affine2f& m) { return floats<6>(*m.m()); }
Hash hash(const S::Hash256& h) {
  Hash out;
  for (std::size_t k = 0; k < 32; ++k) out.bytes[k] = h.bytes()->Get(flatbuffers::uoffset_t(k));
  return out;
}

/// Reads a snapshot into records; the first value a record cannot hold stops it.
class Reader {
 public:
  explicit Reader(ir::Diagnostics& d) : diagnostics_(d) {}

  bool failed() const { return failed_; }

  std::map<Hash, std::shared_ptr<const StopList>> lists_;

  template <class T>
  const T* need(const T* p, const std::string& path) {
    if (!p && !failed_) fail(path + ": absent; a description holds a value here");
    return p;
  }
  void fail(std::string message) {
    failed_ = true;
    diagnostics_.add(ir::code("SNAPSHOT_INVALID"), std::move(message));
  }

  /// A bool as its stored byte: the accessor reads any non-zero byte as true, which a record
  /// could not give back, so a byte above 1 is refused (validate_snapshot refuses it too).
  std::optional<bool> flag(const flatbuffers::Table& t, flatbuffers::voffset_t field, const std::string& path) {
    const std::uint8_t stored = t.GetField<std::uint8_t>(field, 0);
    if (stored > 1) {
      fail(path + ": stored as " + std::to_string(unsigned(stored)) + "; a bool is stored as 0 or 1");
      return std::nullopt;
    }
    return stored == 1;
  }

  std::vector<Mat4> mats(const flatbuffers::Vector<const S::Mat4f*>* v) {
    std::vector<Mat4> out;
    if (v) {
      out.reserve(v->size());
      for (const S::Mat4f* m : *v) out.push_back(mat(*m));
    }
    return out;
  }

  std::optional<Draw2> draw2(const S::Draw2D& d, const std::string& path) {
    Draw2 r;
    switch (d.geometry_type()) {
      case S::Geometry2D::PathGeometry: {
        const auto* g = need(d.geometry_as_PathGeometry(), path + ".geometry");
        const S::Hash256* h = g ? need(g->path(), path + ".geometry.path") : nullptr;
        if (!h) return std::nullopt;
        r.geometry = GeometryRef::resource(hash(*h));
        break;
      }
      case S::Geometry2D::InlinePath: {
        const auto* g = need(d.geometry_as_InlinePath(), path + ".geometry");
        if (!g) return std::nullopt;
        std::vector<std::uint8_t> verbs;
        if (g->verbs()) verbs.assign(g->verbs()->begin(), g->verbs()->end());
        std::vector<Vec2> points;
        if (g->points()) {
          points.resize(g->points()->size());
          if (!points.empty()) std::memcpy(points.data(), g->points()->Data(), points.size() * sizeof(Vec2));
        }
        r.geometry = GeometryRef::generated(make_path32(verbs, points, g->widths() ? std::vector<float>(g->widths()->begin(), g->widths()->end()) : std::vector<float>{}));
        break;
      }
      default:
        fail(path + ".geometry: member " + std::to_string(unsigned(d.geometry_type())) + " is not one a description holds");
        return std::nullopt;
    }
    const S::Affine2f* t = need(d.transform(), path + ".transform");
    if (!t) return std::nullopt;
    r.transform = affine(*t);
    if (d.scene_map()) {
      r.place = Place::Own;
      r.scene_map = affine(*d.scene_map());
    }
    r.fill_rule = d.fill_rule();
    if (const S::Stroke* s = d.stroke()) r.stroke = Stroke{s->width(), s->join(), s->cap(), s->miter_limit()};
    switch (d.paint_type()) {
      case S::Paint2D::SolidPaint: {
        const auto* paint = need(d.paint_as_SolidPaint(), path + ".paint");
        const S::Vec4f* color = paint ? need(paint->color(), path + ".paint.color") : nullptr;
        if (!color) return std::nullopt;
        r.paint = PaintKind::Solid;
        r.color = vec(*color);
        break;
      }
      case S::Paint2D::LinearPaint:
      case S::Paint2D::RadialPaint: {
        const bool radial = d.paint_type() == S::Paint2D::RadialPaint;
        const auto* held = radial ? d.paint_as_RadialPaint()->gradient() : d.paint_as_LinearPaint()->gradient();
        const S::GradientPaint* g = need(held, path + ".paint.gradient");
        if (!g || !gradient(*g, path + ".paint.gradient", r)) return std::nullopt;
        r.paint = radial ? PaintKind::Radial : PaintKind::Linear;
        break;
      }
      default:
        fail(path + ".paint: member " + std::to_string(unsigned(d.paint_type())) + " is not one a description holds");
        return std::nullopt;
    }
    r.blend = d.blend().value_or(S::BlendMode::Normal);
    r.opacity = d.opacity();
    r.brightness = d.brightness().value_or(1.0f);
    r.entity = d.entity();
    return r;
  }

  std::shared_ptr<const StopList> stop_list(const S::GradientStops& stops, const std::string& path) {
    const std::size_t n = stops.places() ? stops.places()->size() : 0;
    if ((stops.colors() ? stops.colors()->size() : 0) != n) {
      fail(path + ": not a colour a place");
      return nullptr;
    }
    std::vector<GradientStop> list(n);
    for (std::size_t k = 0; k < n; ++k) list[k] = {stops.places()->Get(unsigned(k)), vec(*stops.colors()->Get(unsigned(k)))};
    auto made = make_stop_list(std::move(list), stops.interpolation(), stops.premultiplied());
    auto& kept = lists_[made->hash];  // each distinct list once
    if (!kept) kept = std::move(made);
    return kept;
  }

  bool gradient(const S::GradientPaint& g, const std::string& path, Draw2& r) {
    const S::GradientStops* stops = need(g.stops(), path + ".stops");
    const S::Affine2d* place = need(g.place(), path + ".place");
    const S::Vec2* from = need(g.from(), path + ".from");
    const S::Vec2* to = need(g.to(), path + ".to");
    if (!stops || !place || !from || !to) return false;
    auto out = std::make_shared<Gradient>();
    if (!(out->stops = stop_list(*stops, path + ".stops"))) return false;
    out->spread = g.spread();
    std::copy_n(place->m()->data(), 6, out->place.begin());
    out->from = {from->x(), from->y()};
    out->to = {to->x(), to->y()};
    out->from_radius = g.from_radius();
    out->to_radius = g.to_radius();
    r.gradient = std::move(out);
    r.color = {0, 0, 0, g.alpha()};
    return true;
  }

  std::optional<std::vector<Draw2>> draws2(const flatbuffers::Vector<flatbuffers::Offset<S::Draw2D>>* v,
                                           const std::string& path) {
    std::vector<Draw2> out;
    if (!v) return out;
    out.reserve(v->size());
    for (flatbuffers::uoffset_t k = 0; k < v->size(); ++k) {
      auto d = draw2(*v->Get(k), path + "[" + std::to_string(k) + "]");
      if (!d) return std::nullopt;
      out.push_back(std::move(*d));
    }
    return out;
  }

  std::vector<DrawGroup> groups(const flatbuffers::Vector<const S::DrawGroup*>* v) {
    std::vector<DrawGroup> out;
    if (v)
      for (const S::DrawGroup* g : *v)
        out.push_back({g->first(), g->last(), g->mask_first(), g->mask(), g->clipped(), g->isolate(), g->blend(), g->opacity()});
    return out;
  }

  /// A layer in the world, all but its content.
  SeenLayer layer(const S::SeenLayer& l) {
    SeenLayer r;
    if (l.seen())
      for (const S::LayerMap* m : *l.seen()) {
        OverlayHeader& h = r.seen.emplace_back();
        std::copy_n(m->transform().m()->data(), 6, h.transform.begin());
        h.stroke_scale = m->stroke_scale();
      }
    r.z = l.z(), r.blur = l.blur(), r.opacity = l.opacity(), r.brightness = l.brightness(), r.blend = l.blend();
    r.entity = l.entity();
    return r;
  }

  std::optional<View> view(const S::ViewSection& v) {
    View r;
    const S::Vec3f* background = need(v.background(), "view.background");
    const S::Vec2f* frame_size = need(v.frame_size(), "view.frame_size");
    if (!background || !frame_size) return std::nullopt;
    r.background = vec(*background);
    r.frame_size = vec(*frame_size);
    r.exposure_ev100 = v.exposure_ev100();
    r.look = v.look();
    if (const auto* steps = v.steps())
      for (flatbuffers::uoffset_t k = 0; k < steps->size(); ++k) {
        const S::CameraStep& c = *steps->Get(k);
        const S::Mat4f* m = need(c.view_from_world(), "view.steps[" + std::to_string(k) + "].view_from_world");
        if (!m) return std::nullopt;
        r.steps.push_back({mat(*m), c.projection(), c.vertical_fov(), c.ortho_height(), c.near(), c.far(),
                           c.shift() ? vec(*c.shift()) : Vec2{}, c.aperture().value_or(0), c.focus().value_or(0)});
      }
    return r;
  }

  std::optional<Lamp> lamp(const S::Lamp& l, const std::string& path) {
    Lamp r;
    r.kind = l.kind();
    r.angular_size = l.angular_size(), r.width = l.width(), r.height = l.height();
    const auto& table = reinterpret_cast<const flatbuffers::Table&>(l);
    const auto two_sided = flag(table, S::Lamp::VT_TWO_SIDED, path + ".two_sided");
    const auto casts_shadows = flag(table, S::Lamp::VT_CASTS_SHADOWS, path + ".casts_shadows");
    if (!two_sided || !casts_shadows) return std::nullopt;
    r.two_sided = *two_sided, r.casts_shadows = *casts_shadows;
    r.value.values.clear();
    if (const auto* values = l.values())
      for (flatbuffers::uoffset_t k = 0; k < values->size(); ++k) {
        const S::LampValue& v = *values->Get(k);
        const std::string at = path + ".values[" + std::to_string(k) + "]";
        const S::Vec3f* direction = need(v.direction(), at + ".direction");
        const S::Vec3f* color = need(v.color(), at + ".color");
        const bool panel = r.kind == S::LightKind::Rectangle, ball = r.kind == S::LightKind::Ball;
        if (!direction || !color || (ball && !need(v.at(), at + ".at")) || (panel && !need(v.place(), at + ".place"))) return std::nullopt;
        if (!panel && v.place()) return fail(at + ".place: present on a lamp that is no Rectangle"), std::nullopt;
        if (!ball && (v.at() || v.radius() != 0 || v.angle() != 0 || v.softness() != 0)) return fail(at + ": what a Ball has, on a lamp that is none"), std::nullopt;
        r.value.values.push_back({vec(*direction), panel ? mat(*v.place()) : Mat4{}, vec(*color), v.strength(), ball ? vec(*v.at()) : Vec3{}, v.radius(), v.angle(), v.softness()});
      }
    if (l.stands_in()) r.stands_in.assign(l.stands_in()->begin(), l.stands_in()->end());
    if (!within(r.value, l.steps(), path)) return std::nullopt;
    return r;
  }

  std::optional<Within<SkyValue>> sky(const S::SkyLight& s) {
    Within<SkyValue> r;
    r.values.clear();
    if (s.values())
      for (const S::SkyValue* v : *s.values()) r.values.push_back({vec(v->overhead()), vec(v->horizon()), vec(v->ground())});
    if (!within(r, s.steps(), "tier1.sky")) return std::nullopt;
    return r;
  }

  std::optional<Within<FillValue>> fill(const S::FillLight& f) {
    Within<FillValue> r;
    r.values.clear();
    if (f.values())
      for (const S::Vec3f* v : *f.values()) r.values.push_back({vec(*v)});
    if (!within(r, f.steps(), "tier1.fill")) return std::nullopt;
    return r;
  }

  std::optional<ir::SentAround> sent(const S::SentAround& s) {
    ir::SentAround r;
    if (s.places())
      for (const S::Vec3f* p : *s.places()) r.places.push_back(vec(*p));
    if (!s.reaches() || s.reaches()->size() != r.places.size()) return fail("tier1.sent.reaches: not one for each place"), std::nullopt;
    r.reaches.assign(s.reaches()->begin(), s.reaches()->end()), r.near = s.near(), r.light.values.clear();
    const std::size_t each = 3 * ir::SentValue::kNumbers * r.places.size(), n = s.values() ? s.values()->size() : 0;
    if (!each || r.places.size() > ir::kMostSentPlaces || n % each) return fail("tier1.sent.values: not fifteen for each place of a value"), std::nullopt;
    for (std::size_t from = 0; from < n; from += each) {
      ir::SentValue v;
      for (std::size_t i = 0; i < each; ++i) v.at[i / (3 * ir::SentValue::kNumbers)][i / ir::SentValue::kNumbers % 3][i % ir::SentValue::kNumbers] = s.values()->Get(flatbuffers::uoffset_t(from + i));
      r.light.values.push_back(v);
    }
    const std::size_t sides = s.from() ? s.from()->size() : 0, one = 3 * ir::kSentWays * r.places.size();
    if (sides && sides != one * r.light.values.size()) return fail("tier1.sent.from: not a colour for each way of each place of a value"), std::nullopt;
    for (std::size_t i = 0; i < sides; ++i) {
      ir::SentValue& v = r.light.values[i / one];
      v.from[i % one / (3 * ir::kSentWays)][i / 3 % ir::kSentWays][i % 3] = s.from()->Get(flatbuffers::uoffset_t(i)), v.sides = 1;
    }
    if (!within(r.light, s.steps(), "tier1.sent")) return std::nullopt;
    return r;
  }

  std::optional<Draw3> draw3(const S::Tier1Draw& d, const std::string& path) {
    Draw3 r;
    switch (d.geometry_type()) {
      case S::Tier1Geometry::MeshGeometry: {
        const auto* g = need(d.geometry_as_MeshGeometry(), path + ".geometry");
        const S::Hash256* h = g ? need(g->mesh(), path + ".geometry.mesh") : nullptr;
        if (!h) return std::nullopt;
        r.kind = Draw3::Kind::Mesh;
        r.mesh = hash(*h);
        break;
      }
      case S::Tier1Geometry::KernelGeometry: {
        const auto* g = need(d.geometry_as_KernelGeometry(), path + ".geometry");
        const S::Hash256* h = g ? need(g->kernel(), path + ".geometry.kernel") : nullptr;
        const S::Vec4f* domain = g ? need(g->domain(), path + ".geometry.domain") : nullptr;
        if (!h || !domain) return std::nullopt;
        r.kind = Draw3::Kind::Kernel;
        Kernel& k = r.kernel;
        k.kernel = hash(*h);
        if (g->outputs()) k.outputs.assign(g->outputs()->begin(), g->outputs()->end());
        k.leaf_count = g->leaf_count();
        if (g->params()) k.params.assign(g->params()->begin(), g->params()->end());
        k.u_samples = g->u_samples();
        k.v_samples = g->v_samples();
        k.domain = vec(*domain);
        break;
      }
      default:
        fail(path + ".geometry: member " + std::to_string(unsigned(d.geometry_type())) + " is not one a description holds");
        return std::nullopt;
    }
    for (const Mat4& m : mats(d.model())) r.model.push_back(m);  // in the view-relative world, whose origin stays zero
    const S::Material* m = need(d.material(), path + ".material");
    const S::Vec4f* base = m ? need(m->base_color(), path + ".material.base_color") : nullptr;
    const S::Vec3f* emission = m ? need(m->emission(), path + ".material.emission") : nullptr;
    if (!base || !emission) return std::nullopt;
    r.material = {vec(*base), m->metalness(), m->roughness(), vec(*emission)};
    if (const S::ValueColor* c = m->color_by()) {
      const S::GradientStops* stops = need(c->stops(), path + ".material.color_by.stops");
      auto list = stops ? stop_list(*stops, path + ".material.color_by.stops") : nullptr;
      if (!list) return std::nullopt;
      r.color_by = ValueColor{c->value(), c->low(), c->high(), std::move(list), c->share()};
    }
    const auto& table = reinterpret_cast<const flatbuffers::Table&>(d);  // a table's private base
    const auto translucent = flag(table, S::Tier1Draw::VT_TRANSLUCENT, path + ".translucent");
    const auto double_sided = flag(table, S::Tier1Draw::VT_DOUBLE_SIDED, path + ".double_sided");
    const auto casts_shadows = flag(table, S::Tier1Draw::VT_CASTS_SHADOWS, path + ".casts_shadows");
    const auto glass = flag(table, S::Tier1Draw::VT_GLASS, path + ".glass");
    if (!translucent || !double_sided || !casts_shadows || !glass) return std::nullopt;
    r.glass = *glass;
    r.casts_shadows = *casts_shadows;
    r.translucent = *translucent;
    r.domain = d.domain();
    r.double_sided = *double_sided;
    r.entity = d.entity();
    return r;
  }

 private:
  /// `steps` into `r`, whose values it names: what a record cannot read is refused here, the rest by validation.
  template <class V>
  bool within(Within<V>& r, const flatbuffers::Vector<std::uint16_t>* steps, const std::string& path) {
    if (steps) r.steps.assign(steps->begin(), steps->end());
    if (r.values.empty())
      fail(path + ".values: none; what gives no light is not in the frame");
    else if (std::any_of(r.steps.begin(), r.steps.end(), [&](std::uint16_t s) { return s >= r.values.size(); }))
      fail(path + ".steps: a place past the values");
    else if (!r.steps.empty() && light_steps_ && light_steps_ != r.steps.size())
      fail(path + ".steps: " + std::to_string(r.steps.size()) + " entries, and another light has " + std::to_string(light_steps_));
    else if (!r.steps.empty())
      light_steps_ = r.steps.size();
    return !failed_;
  }

  ir::Diagnostics& diagnostics_;
  bool failed_ = false;
  std::size_t light_steps_ = 0;  // of the lights before, 0 where each holds still
};

// ---- to_snapshot ------------------------------------------------------------------------------

S::Hash256 hash256(const Hash& h) { return S::Hash256(flatbuffers::span<const std::uint8_t, 32>(h.bytes)); }
std::unique_ptr<S::Affine2f> affine2f(const Affine2& a) {
  return std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(a));
}
S::Mat4f mat4f(const Mat4& m) { return S::Mat4f(flatbuffers::span<const float, 16>(m)); }
std::unique_ptr<S::Vec3f> vec3f(const Vec3& v) { return std::make_unique<S::Vec3f>(v[0], v[1], v[2]); }
std::unique_ptr<S::Vec4f> vec4f(const Vec4& v) { return std::make_unique<S::Vec4f>(v[0], v[1], v[2], v[3]); }
std::vector<S::Mat4f> mat4fs(const std::vector<Mat4>& v) {
  std::vector<S::Mat4f> out;
  out.reserve(v.size());
  for (const Mat4& m : v) out.push_back(mat4f(m));
  return out;
}

std::unique_ptr<S::GradientStopsT> gradient_stops(const StopList& list) {
  auto out = std::make_unique<S::GradientStopsT>();
  for (const GradientStop& s : list.stops) {
    out->places.push_back(s.place);
    out->colors.push_back(*vec4f(s.color));
  }
  out->interpolation = list.interpolation;
  out->premultiplied = list.premultiplied;
  return out;
}

S::DrawGroup group_of(const DrawGroup& g) { return {g.first, g.last, g.mask_first, g.mask, g.clipped, g.isolate, g.blend, g.opacity}; }

std::unique_ptr<S::Draw2DT> draw2d(const Draw2& r) {
  if (needs_pictures(r) || r.rest)
    throw std::invalid_argument("a snapshot holds no pictures, no fields, no forms, no edges, no grain and no paints at rest");
  auto d = std::make_unique<S::Draw2DT>();
  d->entity = r.entity;
  if (r.geometry.kind == GeometryRef::Kind::Resource) {
    S::PathGeometryT g;
    g.path = std::make_unique<S::Hash256>(hash256(r.geometry.hash));
    d->geometry.Set(std::move(g));
  } else if (r.geometry.path) {
    S::InlinePathT g;
    g.verbs.assign(r.geometry.path->verbs.begin(), r.geometry.path->verbs.end());
    g.points.resize(r.geometry.path->points.size());
    if (!g.points.empty()) std::memcpy(g.points.data(), r.geometry.path->points.data(), g.points.size() * sizeof(Vec2));
    g.widths.assign(r.geometry.path->widths.begin(), r.geometry.path->widths.end());
    d->geometry.Set(std::move(g));
  }
  d->transform = affine2f(r.transform);
  d->fill_rule = r.fill_rule;
  if (r.stroke) {
    d->stroke = std::make_unique<S::StrokeT>();
    d->stroke->width = r.stroke->width;
    d->stroke->join = r.stroke->join;
    d->stroke->cap = r.stroke->cap;
    d->stroke->miter_limit = r.stroke->miter_limit;
  }
  if (r.gradient && r.paint != PaintKind::Solid) {
    const Gradient& g = *r.gradient;
    auto paint = std::make_unique<S::GradientPaintT>();
    paint->stops = g.stops ? gradient_stops(*g.stops) : std::make_unique<S::GradientStopsT>();
    paint->spread = g.spread;
    paint->place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(g.place));
    paint->from = std::make_unique<S::Vec2>(g.from[0], g.from[1]);
    paint->to = std::make_unique<S::Vec2>(g.to[0], g.to[1]);
    paint->from_radius = g.from_radius;
    paint->to_radius = g.to_radius;
    paint->alpha = r.color[3];
    if (r.paint == PaintKind::Radial) {
      S::RadialPaintT p;
      p.gradient = std::move(paint);
      d->paint.Set(std::move(p));
    } else {
      S::LinearPaintT p;
      p.gradient = std::move(paint);
      d->paint.Set(std::move(p));
    }
  } else {
    S::SolidPaintT paint;
    paint.color = vec4f(r.color);
    d->paint.Set(std::move(paint));
  }
  if (r.blend != S::BlendMode::Normal) d->blend = r.blend;
  if (r.brightness != 1) d->brightness = r.brightness;
  d->opacity = r.opacity;
  if (r.scene_map) d->scene_map = affine2f(*r.scene_map);
  return d;
}

}  // namespace

std::shared_ptr<const FrameDescription> describe_snapshot(const S::FrameSnapshot& snapshot,
                                                          ir::Diagnostics& diagnostics) {
  Reader in(diagnostics);
  DescriptionBuilder out;
  const S::ViewSection* view = in.need(snapshot.view(), "view");
  const S::Tier1Section* tier1 = in.need(snapshot.tier1(), "tier1");
  const S::OverlaySection* overlay = in.need(snapshot.overlay(), "overlay");
  if (in.failed()) return nullptr;

  auto v = in.view(*view);
  if (!v) return nullptr;
  out.view(std::move(*v));

  if (const auto* lamps = tier1->lamps())
    for (flatbuffers::uoffset_t k = 0; k < lamps->size(); ++k) {
      auto l = in.lamp(*lamps->Get(k), "tier1.lamps[" + std::to_string(k) + "]");
      if (!l) return nullptr;
      out.lamp(std::move(*l));
    }
  if (const S::SkyLight* s = tier1->sky()) {
    auto sky = in.sky(*s);
    if (!sky) return nullptr;
    out.sky(std::move(*sky));
  }
  if (const S::FillLight* f = tier1->fill()) {
    auto fill = in.fill(*f);
    if (!fill) return nullptr;
    out.fill(std::move(*fill));
  }
  if (const S::SentAround* s = tier1->sent()) {
    auto sent = in.sent(*s);
    if (!sent) return nullptr;
    out.sent(std::move(*sent));
  }
  if (const auto* draws = tier1->draws())
    for (flatbuffers::uoffset_t k = 0; k < draws->size(); ++k) {
      auto d = in.draw3(*draws->Get(k), "tier1.draws[" + std::to_string(k) + "]");
      if (!d) return nullptr;
      out.draw3(std::move(*d));
    }
  if (const auto* cards = tier1->cards())
    for (flatbuffers::uoffset_t k = 0; k < cards->size(); ++k) {
      const S::InWorldCard& c = *cards->Get(k);
      const std::string at = "tier1.cards[" + std::to_string(k) + "]";
      auto content = in.draws2(c.draws(), at + ".draws");
      if (!content) return nullptr;
      out.card({.plane = in.mats(c.plane()), .domain = c.domain(), .entity = c.entity()}, std::move(*content), in.groups(c.groups()));
    }

  {
    std::vector<ir::DrawLamps> lamps;
    if (tier1->draw_lamps())
      for (const S::DrawLamps* r : *tier1->draw_lamps()) lamps.push_back({r->lights(), r->casts()});
    std::vector<std::uint16_t> of;
    if (tier1->draws())
      for (const S::Tier1Draw* d : *tier1->draws()) of.push_back(d->lamps());
    if (tier1->cards())
      for (const S::InWorldCard* c : *tier1->cards()) of.push_back(c->lamps());
    if (std::ranges::any_of(of, [&](std::uint16_t k) { return k > lamps.size(); })) return in.fail("tier1.draws: a place past tier1.draw_lamps"), nullptr;
    if (!lamps.empty()) out.draw_lamps(std::move(lamps), std::move(of));
  }

  if (const auto* layers = snapshot.world() ? snapshot.world()->layers() : nullptr)
    for (flatbuffers::uoffset_t k = 0; k < layers->size(); ++k) {
      const S::SeenLayer& l = *layers->Get(k);
      auto draws = in.draws2(l.draws(), "world.layers[" + std::to_string(k) + "].draws");
      if (!draws) return nullptr;
      out.world_layer(in.layer(l), std::move(*draws), in.groups(l.groups()));
    }

  if (const auto* steps = overlay->steps())
    for (flatbuffers::uoffset_t k = 0; k < steps->size(); ++k) {
      auto draws = in.draws2(steps->Get(k)->draws(), "overlay.steps[" + std::to_string(k) + "].draws");
      if (!draws) return nullptr;
      const S::Vec3f* base = steps->Get(k)->base();
      out.overlay_step(std::move(*draws), std::nullopt, base ? std::optional(vec(*base)) : std::nullopt,
                       in.groups(steps->Get(k)->groups()));
    }
  if (const S::FinishSection* x = snapshot.finish()) {
    Finish f;
    f.bloom = x->bloom(), f.bloom_from = x->bloom_from(), f.halation = x->halation(), f.glare = x->glare(), f.vignette = x->vignette();
    f.contrast = x->contrast(), f.contrast_around = x->contrast_around(), f.saturation = x->saturation();
    if (x->tint_darks()) f.tint_darks = vec(*x->tint_darks());
    if (x->tint_lights()) f.tint_lights = vec(*x->tint_lights());
    f.grain = x->grain(), f.exposure = x->exposure(), f.time = x->time();
    if (const S::OverlayStep* s = x->fixed()) {
      auto draws = in.draws2(s->draws(), "finish.fixed.draws");
      if (!draws) return nullptr;
      f.fixed = own_overlay_step(std::move(*draws), in.groups(s->groups()));
    }
    if (static_cast<const eval::FinishNumbers&>(f) != eval::FinishNumbers{} || f.fixed) out.finished(std::move(f));
    out.above_white(x->above_white(), x->overlay_above());
  }
  return out.finish();
}

std::shared_ptr<const FrameDescription> describe_snapshot(std::span<const std::uint8_t> snapshot,
                                                          ir::Diagnostics& diagnostics) {
  // cpp/ir's own limits (a frame of 800,016 draws is past FlatBuffers' default table limit).
  flatbuffers::Verifier verifier(snapshot.data(), snapshot.size(), ir::verifier_options());
  if (!verifier.VerifyBuffer<S::FrameSnapshot>(nullptr)) {
    diagnostics.add(ir::code("SNAPSHOT_INVALID"), "buffer: not a FrameSnapshot FlatBuffer");
    return nullptr;
  }
  return describe_snapshot(*flatbuffers::GetRoot<S::FrameSnapshot>(snapshot.data()), diagnostics);
}

std::vector<std::uint8_t> to_snapshot(const FrameDescription& d) {
  S::FrameSnapshotT s;
  if (const View* v = d.view.get()) {
    s.view = std::make_unique<S::ViewSectionT>();
    s.view->background = vec3f(v->background);
    s.view->frame_size = std::make_unique<S::Vec2f>(v->frame_size[0], v->frame_size[1]);
    s.view->exposure_ev100 = v->exposure_ev100;
    s.view->look = v->look;
    for (const CameraStep& c : v->steps) {
      auto step = std::make_unique<S::CameraStepT>();
      step->view_from_world = std::make_unique<S::Mat4f>(mat4f(c.view_from_world));
      step->projection = c.projection;
      step->vertical_fov = c.vertical_fov;
      step->ortho_height = c.ortho_height;
      step->near = c.near;
      step->far = c.far;
      if (c.shift != Vec2{}) step->shift = std::make_unique<S::Vec2f>(c.shift[0], c.shift[1]);
      if (c.aperture != 0) step->aperture = c.aperture, step->focus = c.focus;
      s.view->steps.push_back(std::move(step));
    }
  }
  if (const Scene3* t = d.scene3.get()) {
    s.tier1 = std::make_unique<S::Tier1SectionT>();
    for (const Lamp& l : t->lamps) {
      auto lamp = std::make_unique<S::LampT>();
      lamp->kind = l.kind;
      lamp->angular_size = l.angular_size, lamp->width = l.width, lamp->height = l.height;
      lamp->two_sided = l.two_sided, lamp->casts_shadows = l.casts_shadows;
      for (const LampValue& v : l.value.values) {
        auto value = std::make_unique<S::LampValueT>();
        value->direction = vec3f(v.direction);
        if (l.kind == S::LightKind::Rectangle) value->place = std::make_unique<S::Mat4f>(mat4f(v.place));
        value->color = vec3f(v.color);
        value->strength = v.strength;
        if (l.kind == S::LightKind::Ball) value->at = vec3f(v.at), value->radius = v.radius, value->angle = v.angle, value->softness = v.softness;
        lamp->values.push_back(std::move(value));
      }
      lamp->steps = l.value.steps, lamp->stands_in = l.stands_in;
      s.tier1->lamps.push_back(std::move(lamp));
    }
    for (const ir::DrawLamps& r : t->draw_lamps) s.tier1->draw_lamps.push_back(S::DrawLamps(r.lights, r.casts));
    if (!t->sky.dark()) {
      s.tier1->sky = std::make_unique<S::SkyLightT>();
      for (const SkyValue& v : t->sky.values)
        s.tier1->sky->values.push_back(S::SkyValue(*vec3f(v.overhead), *vec3f(v.horizon), *vec3f(v.ground)));
      s.tier1->sky->steps = t->sky.steps;
    }
    if (!t->fill.dark()) {
      s.tier1->fill = std::make_unique<S::FillLightT>();
      for (const FillValue& v : t->fill.values) s.tier1->fill->values.push_back(*vec3f(v.color));
      s.tier1->fill->steps = t->fill.steps;
    }
    if (!t->sent.places.empty()) s.tier1->sent = ir::sent_table(t->sent);
    t->each_draw([&](std::uint32_t number, const Draw3& r) {
      auto draw = std::make_unique<S::Tier1DrawT>();
      draw->entity = r.entity;
      if (!t->lamps_of.empty()) draw->lamps = t->lamps_of[number];
      if (r.kind == Draw3::Kind::Mesh) {
        S::MeshGeometryT g;
        g.mesh = std::make_unique<S::Hash256>(hash256(r.mesh));
        draw->geometry.Set(std::move(g));
      } else if (r.kind == Draw3::Kind::Shape) {
        throw std::invalid_argument("a snapshot holds no mesh whose points are given over time");
      } else {
        const Kernel& k = r.kernel;
        S::KernelGeometryT g;
        g.kernel = std::make_unique<S::Hash256>(hash256(k.kernel));
        g.outputs = k.outputs;
        g.params = k.params;
        g.leaf_count = k.leaf_count;
        g.u_samples = k.u_samples;
        g.v_samples = k.v_samples;
        g.domain = vec4f(k.domain);
        draw->geometry.Set(std::move(g));
      }
      if (r.copied) throw std::invalid_argument("a snapshot holds no copies");
      if (!r.maps.empty()) throw std::invalid_argument("a snapshot holds no images on surfaces");
      if (r.vertex_colors || (r.color_by && r.color_by->value > S::SurfaceValue::Z)) throw std::invalid_argument("a snapshot holds no colour by a formula or by vertices");
      if (r.lines) throw std::invalid_argument("a snapshot holds no lines on surfaces");
      if (r.layers || r.material.specular != 1) throw std::invalid_argument("a snapshot holds no gloss of a surface but by its metalness and roughness");
      if (!r.cut_by.empty()) throw std::invalid_argument("a snapshot holds no solid that is cut");
      for (const Pose& p : r.model) draw->model.push_back(mat4f(seen_from(p, t->origin)));
      draw->material = std::make_unique<S::MaterialT>();
      draw->material->base_color = vec4f(r.material.base_color);
      draw->material->metalness = r.material.metalness;
      draw->material->roughness = r.material.roughness;
      draw->material->emission = vec3f(r.material.emission);
      if (r.color_by) {
        auto c = std::make_unique<S::ValueColorT>();
        c->value = r.color_by->value;
        c->low = r.color_by->low;
        c->high = r.color_by->high;
        c->share = r.color_by->share;
        c->stops = gradient_stops(*r.color_by->stops);
        draw->material->color_by = std::move(c);
      }
      draw->translucent = r.translucent;
      draw->domain = r.domain;
      draw->double_sided = r.double_sided;
      draw->casts_shadows = r.casts_shadows;
      draw->glass = r.glass;
      s.tier1->draws.push_back(std::move(draw));
    });
    for (const Card& c : t->cards) {
      auto card = std::make_unique<S::InWorldCardT>();
      card->entity = c.entity;
      card->plane = mat4fs(c.plane);
      card->domain = c.domain;
      if (!t->lamps_of.empty()) card->lamps = t->lamps_of[t->draw_count + s.tier1->cards.size()];
      if (c.content) {
        for (const Draw2& r : c.content->draws) card->draws.push_back(draw2d(r));
        for (const DrawGroup& g : c.content->groups) card->groups.push_back(group_of(g));
      }
      s.tier1->cards.push_back(std::move(card));
    }
  }
  if (!d.world.empty()) s.world = std::make_unique<S::WorldSectionT>();
  for (const SeenLayer& l : d.world) {
    if (l.leans) continue;  // a snapshot has its card, as it has those on planes, and says nothing of how they are laid down
    auto layer = std::make_unique<S::SeenLayerT>();
    layer->entity = l.entity;
    if (l.content) {
      for (const Draw2* r : l.content->draws) layer->draws.push_back(draw2d(*r));
      for (const DrawGroup& g : l.content->groups) layer->groups.push_back(group_of(g));
    }
    for (const OverlayHeader& m : l.seen)
      layer->seen.emplace_back(S::Affine2d(flatbuffers::span<const double, 6>(m.transform)), m.stroke_scale);
    layer->z = l.z, layer->blur = l.blur, layer->opacity = l.opacity, layer->brightness = l.brightness, layer->blend = l.blend;
    s.world->layers.push_back(std::move(layer));
  }
  s.overlay = std::make_unique<S::OverlaySectionT>();
  bool dropped = false;  // a draw, by composing
  const auto written = [&](const std::shared_ptr<const OverlayStep>& step) {
    auto o = std::make_unique<S::OverlayStepT>();
    if (step) {
      std::vector<std::uint32_t> at;  // for the groups: where each draw is among those left
      for (const Draw2* r : step->draws) {  // a draw in view composed (D18): as production writes it
        if (!step->groups.empty()) at.push_back(std::uint32_t(o->draws.size()));
        if (r->place != Place::InView)
          o->draws.push_back(draw2d(*r));
        else if (const std::optional<Draw2> c = composed_draw(*r, step->header))
          o->draws.push_back(draw2d(*c));
        else
          dropped = true;
      }
      at.push_back(std::uint32_t(o->draws.size()));
      const auto left = [&](std::uint32_t i) { return i < at.size() ? at[i] : i; };  // past its end: as it stands
      for (const DrawGroup& g : step->groups)  // as production writes them: none without a draw, or without an effect
        if (left(g.first) != left(g.last) && (g.clipped || g.isolated()))
          o->groups.emplace_back(left(g.first), left(g.last), g.mask == MaskKind::None ? g.mask_first : left(g.mask_first),
                                 g.mask, g.clipped, g.isolate, g.blend, g.opacity);
      if (step->base) o->base = vec3f(*step->base);
    }
    return o;
  };
  for (const auto& step : d.overlay) s.overlay->steps.push_back(written(step));
  if (d.finish || d.above_white) {
    const Finish f = d.finish ? *d.finish : Finish{};
    s.finish = std::make_unique<S::FinishSectionT>();
    S::FinishSectionT& x = *s.finish;
    x.bloom = f.bloom, x.bloom_from = f.bloom_from, x.halation = f.halation, x.glare = f.glare, x.vignette = f.vignette;
    x.contrast = f.contrast, x.contrast_around = f.contrast_around, x.saturation = f.saturation;
    x.tint_darks = vec3f(f.tint_darks), x.tint_lights = vec3f(f.tint_lights);
    x.grain = f.grain, x.exposure = f.exposure, x.time = f.time;
    if (f.fixed) x.fixed = written(f.fixed);
    x.above_white = d.above_white, x.overlay_above = d.overlay_above;
  }
  const auto blends = [](const auto& o) {
    return ir::blends_with_ground(
        o->draws.size(), [&](std::size_t i) { return o->draws[i]->blend.value_or(S::BlendMode::Normal); },
        [&](const auto& take) {
          for (const S::DrawGroup& g : o->groups)
            take(g.first(), g.last(), ir::isolates(g.isolate(), g.opacity(), g.blend(), g.mask()), g.blend());
        });
  };
  if (dropped && std::none_of(s.overlay->steps.begin(), s.overlay->steps.end(), blends))
    // The draws that blended show nothing, so the frame lies on no base.
    for (auto& o : s.overlay->steps) o->base.reset();
  // Steps that differ only by what composing removes (a header whose strokes all fail to show, or
  // equal products from different headers) are one step in production's encoding: stored once.
  const bool composed = std::any_of(d.overlay.begin(), d.overlay.end(), [](const auto& st) { return st && st->header; });
  if (composed && s.overlay->steps.size() > 1) {
    // Compared as production's same_draw compares: every field but the non-semantic entity. The
    // step kept is the first, with its entities.
    const auto packed = [](S::OverlayStepT& st) {
      std::vector<std::uint32_t> entities;
      for (auto& d : st.draws) entities.push_back(std::exchange(d->entity, 0u));
      flatbuffers::FlatBufferBuilder b;
      b.ForceDefaults(true);
      b.Finish(S::OverlayStep::Pack(b, &st));
      for (std::size_t k = 0; k < st.draws.size(); ++k) st.draws[k]->entity = entities[k];
      return std::vector<std::uint8_t>(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    };
    const std::vector<std::uint8_t> first = packed(*s.overlay->steps[0]);
    if (std::all_of(s.overlay->steps.begin() + 1, s.overlay->steps.end(),
                    [&](auto& st) { return packed(*st) == first; }))
      s.overlay->steps.resize(1);
  }
  flatbuffers::FlatBufferBuilder fbb(4096);
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &s));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

}  // namespace palladion::scene
