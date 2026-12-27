#include "palladion/ir/snapshot.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

#include "palladion/ir/draw_groups.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/light.h"
#include "palladion/ir/self_check.h"
#include "palladion/ir/verifier.h"

namespace palladion::ir {

namespace S = palladion::schema;

namespace {

/// A field's path, as a chain of the enclosing paths on the stack: a name appended
/// to its parent's, or an index. It becomes text only for a check that fails.
struct At {
  const At* parent = nullptr;
  const char* name = nullptr;  // appended as is; null for an index
  std::size_t index = 0;

  At operator()(const char* field) const { return {this, field}; }
  At operator[](std::size_t i) const { return {this, nullptr, i}; }

  std::string text() const {
    std::string out = parent != nullptr ? parent->text() : std::string();
    if (name != nullptr)
      out += name;
    else
      out += "[" + std::to_string(index) + "]";
    return out;
  }
};

struct Checker {
  Diagnostics& out;
  std::uint32_t n;
  bool full;  // SnapshotChecks::Full; otherwise per-step tables are not compared by encoding

  void fail(const At& path, const std::string& what) {
    out.add(code("SNAPSHOT_INVALID"), path.text() + ": " + what);
  }

  /// A per-step vector of `length` entries, `same(i)` telling whether entry i is
  /// bit-identical to entry 0.
  template <class Same>
  void steps(const At& path, std::size_t length, Same&& same) {
    if (length != 1 && length != n) {
      fail(path, std::to_string(length) + " entries; a per-step vector holds 1, or " + std::to_string(n) +
                     " (the preset's shutter steps) when the steps differ");
      return;
    }
    if (length == 1) return;
    for (std::size_t i = 1; i < length; ++i)
      if (!same(i)) return;
    fail(path, std::to_string(n) + " bit-identical entries; store them once (one frame has one encoding)");
  }

  template <class T>
  void tables(const At& path, const flatbuffers::Vector<flatbuffers::Offset<T>>* v) {
    const std::size_t length = v == nullptr ? 0 : v->size();
    // Without `full`, the length alone: the comparison encodes every step.
    if (length <= 1 || !full) return steps(path, length, [](std::size_t) { return false; });
    const reflection::Object& type = object_of<T>();
    auto encode = [&](std::size_t i) {
      return canonical_encoding(type, reinterpret_cast<const flatbuffers::Table&>(*v->Get(static_cast<flatbuffers::uoffset_t>(i))));
    };
    const std::vector<std::uint8_t> first = encode(0);
    steps(path, length, [&](std::size_t i) { return encode(i) == first; });
  }

  /// A transform's entries are finite: a NaN or infinite one places nothing a
  /// renderer can agree on.
  void finite(const At& path, const float* m, std::size_t n) {
    for (std::size_t k = 0; k < n; ++k)
      if (!std::isfinite(m[k])) {
        fail(path, "holds a non-finite entry; a transform is finite");
        return;
      }
  }

  void matrices(const At& path, const flatbuffers::Vector<const S::Mat4f*>* v) {
    const std::size_t length = v == nullptr ? 0 : v->size();
    for (std::size_t i = 0; i < length; ++i) {
      const float* m = v->Get(static_cast<flatbuffers::uoffset_t>(i))->m()->data();
      bool ok = true;
      for (int k = 0; k < 16; ++k) ok = ok && std::isfinite(m[k]);
      if (!ok) {
        fail(path, "holds a non-finite entry; a transform is finite");
        break;
      }
    }
    steps(path, length, [&](std::size_t i) {
      return std::memcmp(v->Get(static_cast<flatbuffers::uoffset_t>(i)), v->Get(0), sizeof(S::Mat4f)) == 0;
    });
  }

  void kernel_params(const At& path, const S::KernelGeometry& k) {
    const std::uint64_t leaves = k.leaf_count();
    const std::uint64_t length = k.params() == nullptr ? 0 : k.params()->size();
    if (leaves == 0) {
      if (length != 0) fail(path, std::to_string(length) + " values for a kernel of no leaves");
      return;
    }
    if (length != leaves && length != leaves * n) {
      fail(path, std::to_string(length) + " values for " + std::to_string(leaves) + " leaves; params hold " +
                     std::to_string(leaves) + ", or " + std::to_string(leaves * n) +
                     " (one slice per shutter step) when the steps differ");
      return;
    }
    const auto* data = reinterpret_cast<const std::uint8_t*>(k.params()->data());
    const std::size_t slice = leaves * sizeof(float);
    steps(path, length / leaves, [&](std::size_t i) { return std::memcmp(data + i * slice, data, slice) == 0; });
  }

  static bool zero_bits(float v) {
    std::uint32_t b;
    std::memcpy(&b, &v, sizeof b);
    return b == 0;
  }

  /// An enum field: one of the values this validator knows, given explicitly, so a
  /// value appended to the schema is refused until the validator learns it.
  template <class E>
  bool one_of(const At& path, E value, std::initializer_list<E> known) {
    for (E k : known)
      if (value == k) return true;
    fail(path, std::to_string(static_cast<unsigned>(value)) + ", not a value a snapshot holds");
    return false;
  }

  /// A required union field: a member this validator knows, with its value.
  /// Returns whether both hold, so the caller may read the member.
  template <class E>
  bool member(const At& path, E type, const void* value, std::initializer_list<E> known) {
    if (type == E::NONE) {
      fail(path, "absent; the field is required (one frame has one encoding)");
      return false;
    }
    bool is_known = false;
    for (E k : known) is_known = is_known || type == k;
    if (!is_known) {
      fail(path, "member " + std::to_string(static_cast<unsigned>(type)) + " is not one a snapshot holds");
      return false;
    }
    if (value == nullptr) {
      fail(path, "member " + std::to_string(static_cast<unsigned>(type)) + " has no value");
      return false;
    }
    return true;
  }

  /// A bool field stored as 0 or 1: any other byte reads as true but hashes apart.
  template <class T>
  void boolean(const At& path, const T& table, flatbuffers::voffset_t field) {
    const auto stored = reinterpret_cast<const flatbuffers::Table&>(table).GetField<std::uint8_t>(field, 0);
    if (stored > 1) fail(path, "stored as " + std::to_string(stored) + "; a bool is stored as 0 or 1");
  }

  void domain(const At& path, S::RadiometricDomain d) {
    if (d == S::RadiometricDomain::Inherit)
      fail(path, "Inherit; a snapshot holds the resolved domain (DisplayReferred or SceneReferred)");
    else
      one_of(path, d, {S::RadiometricDomain::DisplayReferred, S::RadiometricDomain::SceneReferred});
  }

  /// A field every snapshot carries: absent, it would encode the same pixels as
  /// some present value.
  bool present(const At& path, const void* field) {
    if (field == nullptr) fail(path, "absent; the field is required (one frame has one encoding)");
    return field != nullptr;
  }

  void gradient(const At& path, const S::GradientPaint* g, bool radial) {
    if (!present(path, g)) return;
    const auto numbers = [&](const At& at, std::initializer_list<double> v) {
      for (const double x : v)
        if (!std::isfinite(x)) return fail(at, "holds a number that is not finite");
    };
    one_of(path(".spread"), g->spread(), {S::Spread::Pad, S::Spread::Reflect, S::Spread::Repeat});
    if (present(path(".place"), g->place())) {
      const auto& m = *g->place()->m();
      numbers(path(".place"), {m[0], m[1], m[2], m[3], m[4], m[5]});
    }
    if (present(path(".from"), g->from())) numbers(path(".from"), {g->from()->x(), g->from()->y()});
    if (present(path(".to"), g->to())) numbers(path(".to"), {g->to()->x(), g->to()->y()});
    if (!(g->from_radius() >= 0 && g->to_radius() >= 0 && std::isfinite(g->from_radius()) && std::isfinite(g->to_radius())))
      fail(path, "a radius that is negative or not finite");
    if (!radial && (g->from_radius() != 0 || g->to_radius() != 0)) fail(path, "a radius on a linear gradient");
    const S::GradientStops* s = g->stops();
    if (!present(path(".stops"), s)) return;
    one_of(path(".stops")(".interpolation"), s->interpolation(),
           {S::Interpolation::Encoded, S::Interpolation::Linear, S::Interpolation::OkLab});
    boolean(path(".stops")(".premultiplied"), *s, S::GradientStops::VT_PREMULTIPLIED);
    const std::size_t count = s->places() ? s->places()->size() : 0;
    if (count == 0 || !s->colors() || s->colors()->size() != count) return fail(path(".stops"), "empty, or not a colour a place");
    float last = 0;
    for (const float p : *s->places()) {
      if (!(p >= last && p <= 1)) return fail(path(".stops")(".places"), "outside [0, 1], or falling");
      last = p;
    }
    for (const S::Vec4f* c : *s->colors())
      for (const float v : {c->x(), c->y(), c->z(), c->w()})
        if (!(v >= 0 && v <= 1)) return fail(path(".stops")(".colors"), "a colour outside [0, 1]");
  }

  /// The groups of a step's draws: runs that nest, each with an effect, and no border of a mask crossed.
  template <class Step>  // an overlay's, a card, or a layer in the world
  void groups(const At& path, const Step& s) {
    const auto* v = s.groups();
    if (!v) return;
    const std::uint32_t draws = s.draws() ? s.draws()->size() : 0;
    std::vector<const S::DrawGroup*> open;
    std::uint32_t from = 0;
    for (flatbuffers::uoffset_t k = 0; k < v->size(); ++k) {
      const S::DrawGroup& g = *v->Get(k);
      const At at = path[k];
      if (g.first() < from || g.last() <= g.first() || g.last() > draws)
        return fail(at, "not a run of the draws, in paint order");
      from = g.first();
      one_of(at(".mask"), g.mask(), {S::MaskKind::None, S::MaskKind::Alpha, S::MaskKind::Luminance});
      one_of(at(".blend"), g.blend(),
             {S::BlendMode::Normal, S::BlendMode::Plus, S::BlendMode::Screen, S::BlendMode::Multiply, S::BlendMode::Darken,
              S::BlendMode::Lighten, S::BlendMode::Overlay, S::BlendMode::SoftLight, S::BlendMode::Atop, S::BlendMode::ColorDodge,
              S::BlendMode::ColorBurn, S::BlendMode::HardLight, S::BlendMode::Difference, S::BlendMode::Exclusion,
              S::BlendMode::Hue, S::BlendMode::Saturation, S::BlendMode::Color, S::BlendMode::Luminosity, S::BlendMode::PlusLighter});
      std::uint8_t flags[2];  // read as they are stored: the accessor takes any byte but 0 as true
      std::memcpy(flags, reinterpret_cast<const std::uint8_t*>(&g) + 13, 2);
      if (flags[0] > 1 || flags[1] > 1) fail(at, "a bool is stored as 0 or 1");
      if (!(g.opacity() >= 0 && g.opacity() <= 1)) fail(at(".opacity"), "outside [0, 1]");
      if (!g.clipped() && !isolates(g.isolate(), g.opacity(), g.blend(), g.mask()))
        fail(at, "a group without an effect, which is absent");
      if (g.clipped() && s.draws()->Get(g.first())->stroke()) fail(at(".clipped"), "a clip that is a stroke");
      if (g.mask() == S::MaskKind::None ? g.mask_first() != 0
                                        : g.mask_first() < g.first() + g.clipped() || g.mask_first() > g.last())
        return fail(at(".mask_first"), "outside its group, or set without a mask");
      while (!open.empty() && open.back()->last() <= g.first()) open.pop_back();
      if (!open.empty()) {
        const S::DrawGroup& around = *open.back();
        if (g.last() > around.last() || g.first() < around.first() + around.clipped() ||
            (around.mask() != S::MaskKind::None && g.first() < around.mask_first() && g.last() > around.mask_first()))
          return fail(at, "crosses the group around it");
      }
      open.push_back(&g);
    }
  }

  /// `most`: the brightness it may have.
  void draw2d(const At& path, const S::Draw2D& d, float most = 1) {
    if (member(path(".geometry"), d.geometry_type(), d.geometry(),
               {S::Geometry2D::PathGeometry, S::Geometry2D::InlinePath}))
      if (const S::PathGeometry* g = d.geometry_as_PathGeometry()) present(path(".geometry")(".path"), g->path());
    if (present(path(".transform"), d.transform())) finite(path(".transform"), d.transform()->m()->data(), 6);
    if (d.scene_map()) finite(path(".scene_map"), d.scene_map()->m()->data(), 6);
    one_of(path(".fill_rule"), d.fill_rule(), {S::FillRule::NonZero, S::FillRule::EvenOdd});
    if (member(path(".paint"), d.paint_type(), d.paint(),
               {S::Paint2D::SolidPaint, S::Paint2D::LinearPaint, S::Paint2D::RadialPaint})) {
      if (const auto* s = d.paint_as_SolidPaint()) present(path(".paint")(".color"), s->color());
      if (const auto* g = d.paint_as_LinearPaint()) gradient(path(".paint")(".gradient"), g->gradient(), false);
      if (const auto* g = d.paint_as_RadialPaint()) gradient(path(".paint")(".gradient"), g->gradient(), true);
    }
    if (d.blend())
      one_of(path(".blend"), *d.blend(),
             {S::BlendMode::Plus, S::BlendMode::Screen, S::BlendMode::Multiply, S::BlendMode::Darken,
              S::BlendMode::Lighten, S::BlendMode::Overlay, S::BlendMode::SoftLight, S::BlendMode::Atop, S::BlendMode::ColorDodge,
              S::BlendMode::ColorBurn, S::BlendMode::HardLight, S::BlendMode::Difference, S::BlendMode::Exclusion,
              S::BlendMode::Hue, S::BlendMode::Saturation, S::BlendMode::Color, S::BlendMode::Luminosity, S::BlendMode::PlusLighter});
    if (d.brightness() && !(*d.brightness() >= 0 && *d.brightness() <= most && *d.brightness() != 1))
      fail(path(".brightness"), "below 0, above what its place allows, or 1, which is absent");
    if (const S::Stroke* st = d.stroke()) {
      const At stroke = path(".stroke");
      one_of(stroke(".join"), st->join(), {S::LineJoin::Miter, S::LineJoin::Round, S::LineJoin::Bevel});
      one_of(stroke(".cap"), st->cap(), {S::LineCap::Butt, S::LineCap::Round, S::LineCap::Square});
      if (st->join() != S::LineJoin::Miter && st->miter_limit() != 4.0f)
        fail(stroke(".miter_limit"), "set with a join that is not Miter; it holds its default, 4");
      if (d.fill_rule() == S::FillRule::EvenOdd)  // an unlisted value is named once, above
        fail(path(".fill_rule"), "EvenOdd on a stroked draw; a stroke is filled NonZero, so it holds NonZero");
    }
  }

  void draws2d(const At& path, const flatbuffers::Vector<flatbuffers::Offset<S::Draw2D>>* v, float most = 1) {
    if (v == nullptr) return;
    for (flatbuffers::uoffset_t i = 0; i < v->size(); ++i) draw2d(path[i], *v->Get(i), most);
  }

  /// The layers in the world (snapshot.fbs SeenLayer).
  void world(const At& at, const S::WorldSection& w) {
    const At layers = at(".layers");
    if (!w.layers() || w.layers()->size() == 0) return fail(layers, "none; the section is then absent");
    for (flatbuffers::uoffset_t k = 0; k < w.layers()->size(); ++k) {
      const S::SeenLayer& l = *w.layers()->Get(k);
      const At path = layers[k], draws = path(".draws");
      if (!l.draws() || l.draws()->size() == 0) fail(draws, "none; a layer that shows nothing is absent");
      for (flatbuffers::uoffset_t i = 0; l.draws() && i < l.draws()->size(); ++i) {
        draw2d(draws[i], *l.draws()->Get(i), std::numeric_limits<float>::max());
        if (l.draws()->Get(i)->scene_map()) fail(draws[i](".scene_map"), "in a layer's picture, whose draws have none");
      }
      groups(path(".groups"), l);
      const std::size_t n = l.seen() ? l.seen()->size() : 0;
      if (n != 1 && n != 3) {
        fail(path(".seen"), std::to_string(n) + " maps; one, or three over the shutter");
      } else {
        const std::size_t size = sizeof(S::LayerMap);
        const auto* data = l.seen()->Data();
        if (n == 3 && std::memcmp(data, data + size, size) == 0 && std::memcmp(data, data + 2 * size, size) == 0)
          fail(path(".seen"), "three equal maps; store one");
        for (const S::LayerMap* m : *l.seen()) {
          bool ok = std::isfinite(m->stroke_scale());
          for (const double v : *m->transform().m()) ok = ok && std::isfinite(v);
          if (!ok) fail(path(".seen"), "holds a non-finite entry; a transform is finite");
        }
      }
      if (!(l.z() > 0 && std::isfinite(l.z()))) fail(path(".z"), "not a number above 0");
      if (!(l.blur() >= 0 && std::isfinite(l.blur()))) fail(path(".blur"), "below 0, or not a number");
      if (!(l.opacity() > 0 && l.opacity() <= 1)) fail(path(".opacity"), "not over 0 and at most 1");
      if (!(l.brightness() >= 0 && std::isfinite(l.brightness()))) fail(path(".brightness"), "below 0, or not a number");
      one_of(path(".blend"), l.blend(), {S::BlendMode::Normal, S::BlendMode::Plus, S::BlendMode::Multiply});
    }
  }

  /// The camera of a frame with an empty Tier-1 section, which nothing observes:
  /// an identity view_from_world, Perspective, and zero for every other field.
  static bool sentinel_camera(const S::CameraStep& c) {
    static constexpr float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return c.view_from_world() != nullptr && std::memcmp(c.view_from_world(), kIdentity, sizeof kIdentity) == 0 &&
           c.projection() == S::Projection::Perspective && zero_bits(c.vertical_fov()) &&
           zero_bits(c.ortho_height()) && zero_bits(c.near()) && zero_bits(c.far()) && !c.shift() && !c.aperture() && !c.focus();
  }

  /// `tier1_empty`: the Tier-1 section is present with no draws and no cards, so
  /// neither the camera nor the exposure shows in the frame. `lit`: it has scene-referred content.
  void view(const At& at, const S::ViewSection& v, bool tier1_empty, bool lit) {
    const auto* steps = v.steps();
    present(at(".background"), v.background());
    present(at(".frame_size"), v.frame_size());
    if (v.look() > S::Look::MAX) fail(at(".look"), std::to_string(unsigned(v.look())) + ", not a look");
    if (!lit && v.look() != S::Look::Film)
      fail(at(".look"), "set in a frame without scene-referred 3D content, which alone has one; it holds Film");
    if (tier1_empty) {
      if (!zero_bits(v.exposure_ev100()))
        fail(at(".exposure_ev100"), "not zero with an empty Tier-1 section, which it cannot expose; it holds zero");
      const std::size_t length = steps == nullptr ? 0 : steps->size();
      if (length != 1)
        fail(at(".steps"), std::to_string(length) + " entries with an empty Tier-1 section; it holds one sentinel "
                           "camera step (identity view_from_world, Perspective, every other field zero)");
      else if (!sentinel_camera(*steps->Get(0)))
        fail(at(".steps")[0], "not the sentinel camera an empty Tier-1 section holds (identity view_from_world, "
                              "Perspective, every other field zero)");
      return;
    }
    const At all = at(".steps");
    tables<S::CameraStep>(all, steps);
    if (steps == nullptr) return;
    for (flatbuffers::uoffset_t i = 0; i < steps->size(); ++i) {
      const S::CameraStep& c = *steps->Get(i);
      const At step = all[i];
      if (present(step(".view_from_world"), c.view_from_world()))
        finite(step(".view_from_world"), c.view_from_world()->m()->data(), 16);
      if (!one_of(step(".projection"), c.projection(), {S::Projection::Perspective, S::Projection::Orthographic}))
        continue;
      const bool perspective = c.projection() == S::Projection::Perspective;
      if (!zero_bits(perspective ? c.ortho_height() : c.vertical_fov()))
        fail(step(perspective ? ".ortho_height" : ".vertical_fov"), "set on a camera that does not use it; it holds zero");
      if (const S::Vec2f* shift = c.shift()) {
        const float v[2] = {shift->x(), shift->y()};
        finite(step(".shift"), v, 2);
        if (v[0] == 0 && v[1] == 0) fail(step(".shift"), "no shift of the lens; it is then absent");
      }
      const auto above = [](flatbuffers::Optional<float> v) { return !v || (*v > 0 && std::isfinite(*v)); };
      if (!above(c.aperture())) fail(step(".aperture"), "not finite and above 0; a camera without a lens has none");
      if (!perspective && c.aperture()) fail(step(".aperture"), "present on an Orthographic camera, whose rays are parallel");
      if (!above(c.focus()) || c.focus().has_value() != c.aperture().has_value())
        fail(step(".focus"), "not finite and above 0, or present without an aperture or absent beside one");
    }
  }

  /// A light's values and each step's place among them (snapshot.fbs header).
  template <class V>
  void within(const At& at, Within<V>& w, const flatbuffers::Vector<std::uint16_t>* steps) {
    if (steps) w.steps.assign(steps->begin(), steps->end());
    if (const char* why = w.problem(n)) return fail(at, why);
    if (w.dark()) fail(at, "gives no light at any step; it is then not in the frame");
    for (const V& v : w.values)
      if (!finite_light(v)) return fail(at, "holds a number that is not finite");
  }

  void lamp(const At& at, const S::Lamp& l, std::size_t draws) {
    if (!one_of(at(".kind"), l.kind(), {S::LightKind::Directional, S::LightKind::Rectangle, S::LightKind::Ball})) return;
    boolean(at(".two_sided"), l, S::Lamp::VT_TWO_SIDED);
    boolean(at(".casts_shadows"), l, S::Lamp::VT_CASTS_SHADOWS);
    const bool panel = l.kind() == S::LightKind::Rectangle, ball = l.kind() == S::LightKind::Ball;
    const char* other = "a value on a lamp of another kind; it holds zero";
    if (panel) {
      if (!zero_bits(l.angular_size())) fail(at(".angular_size"), other);
      if (!(l.width() > 0) || !std::isfinite(l.width())) fail(at(".width"), "not finite and above 0");
      if (!(l.height() > 0) || !std::isfinite(l.height())) fail(at(".height"), "not finite and above 0");
    } else {
      if (ball && !zero_bits(l.angular_size())) fail(at(".angular_size"), other);
      if (!(l.angular_size() >= 0) || !std::isfinite(l.angular_size())) fail(at(".angular_size"), "not finite and at least 0");
      if (!zero_bits(l.width())) fail(at(".width"), other);
      if (!zero_bits(l.height())) fail(at(".height"), other);
      if (l.two_sided()) fail(at(".two_sided"), other);
    }
    Within<LampValue> w;
    w.values.clear();
    for (flatbuffers::uoffset_t i = 0; l.values() && i < l.values()->size(); ++i) {
      const S::LampValue& v = *l.values()->Get(i);
      const At values = at(".values"), value = values[i];
      const bool direction = present(value(".direction"), v.direction()), color = present(value(".color"), v.color());
      if ((v.place() != nullptr) != panel)
        return fail(value(".place"), panel ? "absent on a Rectangle" : "present on a lamp that is no Rectangle");
      if ((v.at() != nullptr) != ball) return fail(value(".at"), ball ? "absent on a Ball" : "present on a lamp that is no Ball");
      if (!direction || !color) return;
      LampValue x;
      x.direction = {v.direction()->x(), v.direction()->y(), v.direction()->z()};
      x.color = {v.color()->x(), v.color()->y(), v.color()->z()};
      x.strength = v.strength();
      if (panel) {
        std::memcpy(x.place.data(), v.place()->m()->data(), sizeof x.place);
        if (x.direction != std::array<float, 3>{}) fail(value(".direction"), other);
        if (!square_panel(x.place)) fail(value(".place"), "a sheared panel; its sides are at right angles");
      }
      x.radius = v.radius(), x.angle = v.angle(), x.softness = v.softness();
      if (ball) {
        x.at = {v.at()->x(), v.at()->y(), v.at()->z()};
        const bool cone = !(x.angle == float(2 * std::numbers::pi)) || x.softness != 0;
        if (!same_light(x, LampValue{})) {
          if (!(x.radius >= 0)) fail(value(".radius"), "below 0");
          if (!(x.angle > 0 && x.angle <= float(2 * std::numbers::pi))) fail(value(".angle"), "not above 0 and at most 2 pi");
          if (!(x.softness >= 0 && x.softness <= 1)) fail(value(".softness"), "outside [0, 1]");
          if (!cone && x.direction != std::array<float, 3>{}) fail(value(".direction"), "a way on a ball that shines every way; it holds zero");
        }
      } else if (!zero_bits(x.radius) || !zero_bits(x.angle) || !zero_bits(x.softness)) {
        fail(value, "a Ball's radius or cone on a lamp that is none; they hold zero");
      }
      const float light = std::max({std::fabs(x.color[0] * x.strength), std::fabs(x.color[1] * x.strength), std::fabs(x.color[2] * x.strength)});
      if (light == 0 && !same_light(x, LampValue{})) fail(value, "gives no light, and holds more than zeros");
      w.values.push_back(x);
    }
    within(at(".values"), w, l.steps());
    if (const auto* in = l.stands_in(); in && in->size()) {
      if (!ball || !l.casts_shadows()) fail(at(".stands_in"), "on a lamp that is no Ball, or that casts no shadows");
      for (flatbuffers::uoffset_t i = 0; i < in->size(); ++i)
        if (in->Get(i) >= draws || (i && in->Get(i) <= in->Get(i - 1))) return fail(at(".stands_in"), "not draws of the section, each once and ascending");
    }
  }

  void tier1(const At& at, const S::Tier1Section& t, bool lit) {
    const bool has_draws = t.draws() != nullptr && t.draws()->size() != 0;
    const bool has_cards = t.cards() != nullptr && t.cards()->size() != 0;
    const bool has_lamps = t.lamps() != nullptr && t.lamps()->size() != 0;
    if (!lit) {
      const char* dark = "present in a section without scene-referred content, which light shows nothing of";
      if (has_lamps) fail(at(".lamps"), dark);
      if (t.sky()) fail(at(".sky"), dark);
      if (t.fill()) fail(at(".fill"), dark);
      if (t.sent()) fail(at(".sent"), dark);
    }
    const At lamps = at(".lamps");
    if (has_lamps)
      for (flatbuffers::uoffset_t i = 0; i < t.lamps()->size(); ++i) lamp(lamps[i], *t.lamps()->Get(i), t.draws() ? t.draws()->size() : 0);
    const auto floats = [](const S::Vec3f& v) { return std::array{v.x(), v.y(), v.z()}; };
    if (const S::SkyLight* s = t.sky()) {
      Within<SkyValue> w;
      w.values.clear();
      if (s->values())
        for (const S::SkyValue* v : *s->values()) w.values.push_back({floats(v->overhead()), floats(v->horizon()), floats(v->ground())});
      within(at(".sky"), w, s->steps());
    }
    if (const S::FillLight* f = t.fill()) {
      Within<FillValue> w;
      w.values.clear();
      if (f->values())
        for (const S::Vec3f* v : *f->values()) w.values.push_back({floats(*v)});
      within(at(".fill"), w, f->steps());
    }
    if (const S::SentAround* s = t.sent()) {
      const At sent = at(".sent");
      const std::size_t places = s->places() ? s->places()->size() : 0, each = 3 * SentValue::kNumbers * places, all = s->values() ? s->values()->size() : 0;
      if (!places || places > kMostSentPlaces) fail(sent(".places"), "not 1 to " + std::to_string(kMostSentPlaces) + " places");
      else if (all % each) fail(sent(".values"), "not fifteen numbers for each place of a value");
      else {
        if (!s->reaches() || s->reaches()->size() != places) fail(sent(".reaches"), "not one for each place");
        else if (std::ranges::any_of(*s->reaches(), [](float r) { return !(r > 0) || !std::isfinite(r); })) fail(sent(".reaches"), "one that is not finite and above 0");
        if (!(s->near() > 0) || !std::isfinite(s->near())) fail(sent(".near"), "not finite and above 0");
        for (const S::Vec3f* p : *s->places())
          if (!std::isfinite(p->x()) || !std::isfinite(p->y()) || !std::isfinite(p->z())) return fail(sent(".places"), "a place that is not finite");
        Within<SentValue> w;
        w.values.assign(all / each, {});
        for (std::size_t i = 0; i < all; ++i) w.values[i / each].at[i % each / (3 * SentValue::kNumbers)][i / SentValue::kNumbers % 3][i % SentValue::kNumbers] = s->values()->Get(flatbuffers::uoffset_t(i));
        const std::size_t sides = s->from() ? s->from()->size() : 0, one = 3 * kSentWays * places;
        if (sides && sides != one * w.values.size()) return fail(sent(".from"), "not a colour for each way of each place of a value");
        for (std::size_t i = 0; i < sides; ++i) {
          const float x = s->from()->Get(flatbuffers::uoffset_t(i));
          if (!(x >= 0)) return fail(sent(".from"), "one that is below 0");
          w.values[i / one].from[i % one / (3 * kSentWays)][i / 3 % kSentWays][i % 3] = x, w.values[i / one].sides = 1;
        }
        within(sent, w, s->steps());
      }
    }
    {
      std::vector<DrawLamps> rows;
      std::vector<std::uint16_t> of;
      std::vector<std::array<bool, 2>> told;  // whether light shows on it, and whether it casts
      if (t.draw_lamps())
        for (const S::DrawLamps* r : *t.draw_lamps()) rows.push_back({r->lights(), r->casts()});
      if (has_draws)
        for (const S::Tier1Draw* d : *t.draws()) of.push_back(d->lamps()), told.push_back({d->domain() == S::RadiometricDomain::SceneReferred, d->casts_shadows()});
      if (has_cards)
        for (const S::InWorldCard* c : *t.cards()) of.push_back(c->lamps()), told.push_back({c->domain() == S::RadiometricDomain::SceneReferred, false});
      std::uint64_t shadowless = 0;
      if (has_lamps && t.lamps()->size() <= kMostLampBits)
        for (flatbuffers::uoffset_t i = 0; i < t.lamps()->size(); ++i) shadowless |= std::uint64_t(!t.lamps()->Get(i)->casts_shadows()) << i;
      if (const char* why = reach_problem(rows, of, has_lamps ? t.lamps()->size() : 0, shadowless, [&](std::size_t k) { return told[k][0]; }, [&](std::size_t k) { return told[k][1]; }))
        fail(at(".draw_lamps"), why);
    }
    const At draws = at(".draws"), cards = at(".cards");
    if (has_draws)
      for (flatbuffers::uoffset_t i = 0; i < t.draws()->size(); ++i) {
        const S::Tier1Draw& d = *t.draws()->Get(i);
        const At draw = draws[i];
        matrices(draw(".model"), d.model());
        tier1_draw(draw, d);
      }
    if (has_cards)
      for (flatbuffers::uoffset_t i = 0; i < t.cards()->size(); ++i) {
        const At card = cards[i];
        matrices(card(".plane"), t.cards()->Get(i)->plane());
        domain(card(".domain"), t.cards()->Get(i)->domain());
        draws2d(card(".draws"), t.cards()->Get(i)->draws());
        groups(card(".groups"), *t.cards()->Get(i));
        // A card's draw has `transform` as its map to scene units (snapshot.fbs Draw2D.scene_map).
        if (const auto* v = t.cards()->Get(i)->draws())
          for (flatbuffers::uoffset_t k = 0; k < v->size(); ++k)
            if (v->Get(k)->scene_map())
              fail(card(".draws")[k](".scene_map"), "present on a card's draw; only an overlay draw carries one");
      }
  }

  void kernel_grid(const At& geometry, const S::KernelGeometry& k) {
    if (k.u_samples() < 2) fail(geometry(".u_samples"), "fewer than 2: one sample spans no cell");
    if (k.v_samples() < 2) fail(geometry(".v_samples"), "fewer than 2: one sample spans no cell");
  }

  /// A Tier-1 draw's checks but its model's.
  void tier1_draw(const At& at, const S::Tier1Draw& d) {
    const At geometry = at(".geometry");
    if (member(geometry, d.geometry_type(), d.geometry(),
               {S::Tier1Geometry::MeshGeometry, S::Tier1Geometry::KernelGeometry})) {
      if (const S::MeshGeometry* m = d.geometry_as_MeshGeometry()) present(geometry(".mesh"), m->mesh());
      if (const S::KernelGeometry* k = d.geometry_as_KernelGeometry()) {
        present(geometry(".kernel"), k->kernel());
        present(geometry(".domain"), k->domain());
        kernel_params(geometry(".params"), *k);
        kernel_grid(geometry, *k);
      }
    }
    domain(at(".domain"), d.domain());
    boolean(at(".translucent"), d, S::Tier1Draw::VT_TRANSLUCENT);
    boolean(at(".double_sided"), d, S::Tier1Draw::VT_DOUBLE_SIDED);
    boolean(at(".casts_shadows"), d, S::Tier1Draw::VT_CASTS_SHADOWS);
    boolean(at(".glass"), d, S::Tier1Draw::VT_GLASS);
    if (d.glass() && (!d.translucent() || d.domain() != S::RadiometricDomain::SceneReferred))
      fail(at(".glass"), "set on a draw that is opaque, or display-referred; it holds false");
    if (d.casts_shadows() && d.domain() == S::RadiometricDomain::DisplayReferred)
      fail(at(".casts_shadows"), "set on a display-referred draw, which throws no shadow; it holds false");
    const At material = at(".material");
    if (const S::Material* m = d.material(); present(material, m)) {
      present(material(".base_color"), m->base_color());
      const bool emission = present(material(".emission"), m->emission());
      if (const S::ValueColor* c = m->color_by()) {
        const At by = material(".color_by");
        if (c->value() > S::SurfaceValue::Z) fail(by(".value"), "is not drawn; X, Y or Z");
        if (!std::isfinite(c->low())) fail(by(".low"), "is not finite");
        if (!std::isfinite(c->high())) fail(by(".high"), "is not finite");
        if (const S::GradientStops* s = c->stops(); present(by(".stops"), s) && (!s->places() || !s->colors() || !s->places()->size() || s->places()->size() != s->colors()->size()))
          fail(by(".stops"), "not one colour a place, or none");
        else if (s) {
          float before = 0;
          for (const float place : *s->places()) {
            if (!(place >= before && place <= 1)) {
              fail(by(".stops"), "its places fall, or lie outside 0 to 1");
              break;
            }
            before = place;
          }
        }
        if (!(c->share() > 0 && c->share() <= 1)) fail(by(".share"), "over 0 and at most 1");
        if (c->share() == 1 && m->base_color() && !(zero_bits(m->base_color()->x()) && zero_bits(m->base_color()->y()) && zero_bits(m->base_color()->z())))
          fail(material(".base_color"), "a colour that color_by hides; it holds zero");
      }
      if (d.domain() == S::RadiometricDomain::DisplayReferred) {  // drawn unlit
        const char* unlit = "set on a display-referred draw, which renders unlit; it holds zero";
        if (!zero_bits(m->metalness())) fail(material(".metalness"), unlit);
        if (!zero_bits(m->roughness())) fail(material(".roughness"), unlit);
        if (emission && !(zero_bits(m->emission()->x()) && zero_bits(m->emission()->y()) &&
                          zero_bits(m->emission()->z())))
          fail(material(".emission"), unlit);
      }
    }
  }

  /// The frame's finish (snapshot.fbs FinishSection).
  void finish(const At& at, const S::FinishSection& f) {
    const auto held = [&](const char* name, float v, float low, float high = std::numeric_limits<float>::max()) {
      if (!(v >= low && v <= high)) fail(at(name), "outside its range, or no number");
    };
    held(".bloom", f.bloom(), 0, 1), held(".bloom_from", f.bloom_from(), 0), held(".halation", f.halation(), 0), held(".glare", f.glare(), 0), held(".vignette", f.vignette(), 0);
    held(".contrast", f.contrast(), 0), held(".contrast_around", f.contrast_around(), std::numeric_limits<float>::min());
    held(".saturation", f.saturation(), 0), held(".grain", f.grain(), 0), held(".exposure", f.exposure(), std::numeric_limits<float>::min());
    bool tints = false;
    const auto tint = [&](const char* name, const S::Vec3f* v) {
      if (!present(at(name), v)) return;
      for (const float x : {v->x(), v->y(), v->z()}) held(name, x, -1, 1), tints = tints || x != 0;
    };
    tint(".tint_darks", f.tint_darks()), tint(".tint_lights", f.tint_lights());
    const S::FinishSectionT base;
    const bool spreads = f.bloom() > 0 || f.halation() > 0, grain = f.grain() > 0;
    if (!spreads && f.bloom_from() != base.bloom_from) fail(at(".bloom_from"), "stated where nothing glows");
    if (f.contrast() == 1 && f.contrast_around() != base.contrast_around) fail(at(".contrast_around"), "stated without a contrast");
    if (!grain && f.time() != 0) fail(at(".time"), "stated without grain");
    if (f.overlay_above() && !f.above_white()) fail(at(".overlay_above"), "stated where the picture may not pass white");
    const S::OverlayStep* s = f.fixed();
    if (!spreads && !(f.glare() > 0) && !(f.vignette() > 0) && !tints && !grain && f.contrast() == 1 && f.saturation() == 1 && f.exposure() == 1 && !s && !f.above_white())
      fail(at, "changes nothing; the section is then absent, or only says what lies over it, or that the picture may pass white");
    if (!s) return;
    const At fixed = at(".fixed");
    if (!s->draws() || s->draws()->size() == 0) return fail(fixed(".draws"), "none; the step is then absent");
    draws2d(fixed(".draws"), s->draws());
    groups(fixed(".groups"), *s);
    if (s->base()) fail(fixed(".base"), "present; these draws lie on the finished picture");
  }

  /// `above`: its light may pass white (FinishSection.overlay_above).
  void overlay(const At& at, const S::OverlaySection& o, bool above) {
    tables<S::OverlayStep>(at(".steps"), o.steps());
    if (const auto* steps = o.steps())
      for (flatbuffers::uoffset_t i = 0; i < steps->size(); ++i) {
        draws2d(at(".steps")[i](".draws"), steps->Get(i)->draws(), above ? std::numeric_limits<float>::max() : 1);
        groups(at(".steps")[i](".groups"), *steps->Get(i));
      }
  }
};

}  // namespace

std::unique_ptr<S::LampT> still_sun(const std::array<float, 3>& direction, const std::array<float, 3>& color, float lux) {
  auto lamp = std::make_unique<S::LampT>();
  lamp->angular_size = float(kSunAngularSize);
  lamp->casts_shadows = true;
  auto value = std::make_unique<S::LampValueT>();
  value->direction = std::make_unique<S::Vec3f>(direction[0], direction[1], direction[2]);
  value->color = std::make_unique<S::Vec3f>(color[0], color[1], color[2]);
  value->strength = lux;
  lamp->values.push_back(std::move(value));
  return lamp;
}

std::unique_ptr<S::SkyLightT> even_sky(const std::array<float, 3>& radiance) {
  auto sky = std::make_unique<S::SkyLightT>();
  const S::Vec3f r(radiance[0], radiance[1], radiance[2]);
  sky->values.push_back(S::SkyValue(r, r, r));
  return sky;
}

std::unique_ptr<S::SentAroundT> sent_table(const SentAround& s) {
  auto out = std::make_unique<S::SentAroundT>();
  for (const auto& p : s.places) out->places.push_back(S::Vec3f(p[0], p[1], p[2]));
  out->reaches = s.reaches, out->near = s.near, out->steps = s.light.steps;
  for (const SentValue& v : s.light.values)
    for (std::size_t k = 0; k < s.places.size(); ++k)
      for (const auto& four : v.at[k]) out->values.insert(out->values.end(), four.begin(), four.end());
  for (const SentValue& v : s.light.values)
    for (std::size_t k = 0; v.sides != 0 && k < s.places.size(); ++k)
      for (const auto& way : v.from[k]) out->from.insert(out->from.end(), way.begin(), way.end());
  return out;
}

Diagnostics validate_snapshot(const S::FrameSnapshot& snapshot, std::uint32_t shutter_steps, SnapshotChecks checks) {
  Diagnostics out;
  if (shutter_steps == 0) {
    out.add(code("SNAPSHOT_INVALID"), "shutter_steps: 0; a preset has at least one shutter step");
    return out;
  }
  Checker c{out, shutter_steps, checks == SnapshotChecks::Full};
  const S::Tier1Section* t = snapshot.tier1();
  const bool tier1_empty = t != nullptr && (t->draws() == nullptr || t->draws()->size() == 0) &&
                           (t->cards() == nullptr || t->cards()->size() == 0);
  const At view{nullptr, "view"}, tier1{nullptr, "tier1"}, overlay{nullptr, "overlay"};
  const auto scene_referred = [](const auto* v) {
    return v && std::any_of(v->begin(), v->end(), [](const auto* x) { return x->domain() == S::RadiometricDomain::SceneReferred; });
  };
  const bool lit = t != nullptr && (scene_referred(t->draws()) || scene_referred(t->cards()));
  if (c.present(view, snapshot.view())) c.view(view, *snapshot.view(), tier1_empty, lit);
  if (c.present(tier1, t)) c.tier1(tier1, *t, lit);
  if (snapshot.world()) c.world(At{nullptr, "world"}, *snapshot.world());
  if (snapshot.finish()) c.finish(At{nullptr, "finish"}, *snapshot.finish());
  if (c.present(overlay, snapshot.overlay())) {
    c.overlay(overlay, *snapshot.overlay(), snapshot.finish() && snapshot.finish()->overlay_above());
    if (snapshot.world() && snapshot.overlay()->steps() && snapshot.overlay()->steps()->size() != 1)
      c.fail(overlay(".steps"), "more than one in a frame with a layer in the world, which has one instant");
    if (const auto* steps = snapshot.overlay()->steps()) {
      const bool based = tier1_empty && !snapshot.world() && std::any_of(steps->begin(), steps->end(), [](const S::OverlayStep* s) {
        return blends_with_ground(
            s->draws() ? s->draws()->size() : 0,
            [&](std::size_t k) { return s->draws()->Get(unsigned(k))->blend().value_or(S::BlendMode::Normal); },
            [&](const auto& take) {
              if (s->groups())
                for (const S::DrawGroup* g : *s->groups())
                  take(g->first(), g->last(), isolates(g->isolate(), g->opacity(), g->blend(), g->mask()), g->blend());
            });
      });
      for (flatbuffers::uoffset_t i = 0; i < steps->size(); ++i) {
        const S::Vec3f* base = steps->Get(i)->base();
        if ((base != nullptr) != based)
          c.fail(overlay(".steps")[i](".base"),
                 based ? "absent in a frame without 3D that blends" : "present in a frame that has 3D or does not blend");
        else if (base && snapshot.view() && snapshot.view()->background() &&
                 std::memcmp(base, snapshot.view()->background(), sizeof *base) != 0)
          c.fail(overlay(".steps")[i](".base"), "is not the view's background");
      }
    }
  }
  return out;
}

Diagnostics validate_snapshot(std::span<const std::uint8_t> buffer, std::uint32_t shutter_steps,
                              SnapshotChecks checks) {
  // A buffer its producer built (by the object API's Pack, which shares no table) verifies,
  // unless it holds more tables than the verifier admits (kVerifierMaxTables): each takes at
  // least 4 bytes, so only a buffer with room for one more than that can, and that one is
  // verified under either checks. At the limit verifier.h sets, no FlatBuffer (under 2 GiB)
  // has that room, so `Producer` verifies none.
  if (checks == SnapshotChecks::Full || buffer.size() >= 4 * (std::uint64_t(kVerifierMaxTables) + 1)) {
    flatbuffers::Verifier verifier(buffer.data(), buffer.size(), verifier_options());
    if (!verifier.VerifyBuffer<S::FrameSnapshot>(nullptr)) {
      Diagnostics out;
      out.add(code("SNAPSHOT_INVALID"), "buffer: not a FrameSnapshot FlatBuffer");
      return out;
    }
  }
  return validate_snapshot(*flatbuffers::GetRoot<S::FrameSnapshot>(buffer.data()), shutter_steps, checks);
}

SnapshotChecks producer_snapshot_checks() {
  return self_check() ? SnapshotChecks::Full : SnapshotChecks::Producer;
}

}  // namespace palladion::ir
