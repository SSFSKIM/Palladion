#include "palladion/ir/snapshot.h"

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/self_check.h"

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
  bool full;  // SnapshotChecks::Full; otherwise only what user data can trip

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
    if (length <= 1) return steps(path, length, [](std::size_t) { return true; });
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
    if (!full) return;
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

  void draw2d(const At& path, const S::Draw2D& d) {
    if (!full) {  // what user data can trip: the transform, and the path's fill rule
      if (const S::Affine2f* t = d.transform()) finite(path(".transform"), t->m()->data(), 6);
      one_of(path(".fill_rule"), d.fill_rule(), {S::FillRule::NonZero, S::FillRule::EvenOdd});
      return;
    }
    if (member(path(".geometry"), d.geometry_type(), d.geometry(),
               {S::Geometry2D::PathGeometry, S::Geometry2D::InlinePath}))
      if (const S::PathGeometry* g = d.geometry_as_PathGeometry()) present(path(".geometry")(".path"), g->path());
    if (present(path(".transform"), d.transform())) finite(path(".transform"), d.transform()->m()->data(), 6);
    one_of(path(".fill_rule"), d.fill_rule(), {S::FillRule::NonZero, S::FillRule::EvenOdd});
    if (member(path(".paint"), d.paint_type(), d.paint(), {S::Paint2D::SolidPaint}))
      present(path(".paint")(".color"), d.paint_as_SolidPaint()->color());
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

  void draws2d(const At& path, const flatbuffers::Vector<flatbuffers::Offset<S::Draw2D>>* v) {
    if (v == nullptr) return;
    for (flatbuffers::uoffset_t i = 0; i < v->size(); ++i) draw2d(path[i], *v->Get(i));
  }

  /// The camera of a frame with an empty Tier-1 section, which nothing observes:
  /// an identity view_from_world, Perspective, and zero for every other field.
  static bool sentinel_camera(const S::CameraStep& c) {
    static constexpr float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return c.view_from_world() != nullptr && std::memcmp(c.view_from_world(), kIdentity, sizeof kIdentity) == 0 &&
           c.projection() == S::Projection::Perspective && zero_bits(c.vertical_fov()) &&
           zero_bits(c.ortho_height()) && zero_bits(c.near()) && zero_bits(c.far());
  }

  /// `tier1_empty`: the Tier-1 section is present with no draws and no cards, so
  /// neither the camera nor the exposure shows in the frame.
  void view(const At& at, const S::ViewSection& v, bool tier1_empty) {
    const auto* steps = v.steps();
    if (!full) {  // what user data can trip: the camera's transform and its projection
      if (tier1_empty || steps == nullptr) return;  // the sentinel camera is the producer's
      const At all = at(".steps");
      for (flatbuffers::uoffset_t i = 0; i < steps->size(); ++i) {
        const S::CameraStep& c = *steps->Get(i);
        if (const S::Mat4f* m = c.view_from_world()) finite(all[i](".view_from_world"), m->m()->data(), 16);
        one_of(all[i](".projection"), c.projection(), {S::Projection::Perspective, S::Projection::Orthographic});
      }
      return;
    }
    present(at(".background"), v.background());
    present(at(".frame_size"), v.frame_size());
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
    }
  }

  void tier1(const At& at, const S::Tier1Section& t) {
    const bool has_lights = t.lights() != nullptr && t.lights()->size() != 0;
    const bool has_draws = t.draws() != nullptr && t.draws()->size() != 0;
    const bool has_cards = t.cards() != nullptr && t.cards()->size() != 0;
    if (full) {
      if (present(at(".environment"), t.environment()) && !has_draws && !has_cards) {
        static constexpr std::uint8_t kZero[sizeof(S::Vec3f)] = {};
        if (std::memcmp(t.environment(), kZero, sizeof kZero) != 0)
          fail(at(".environment"), "not zero in a section with no draws and no cards; the empty Tier-1 section "
                                   "has no lights and a zero environment");
      }
      if (has_lights && !has_draws && !has_cards)
        fail(at(".lights"), "lights in a section with no draws and no cards; the empty Tier-1 section has no lights");
      const At lights = at(".lights");
      if (has_lights)
        for (flatbuffers::uoffset_t i = 0; i < t.lights()->size(); ++i) {
          const At light = lights[i];
          present(light(".direction"), t.lights()->Get(i)->direction());
          present(light(".color"), t.lights()->Get(i)->color());
        }
    }
    const At draws = at(".draws"), cards = at(".cards");
    if (has_draws)
      for (flatbuffers::uoffset_t i = 0; i < t.draws()->size(); ++i) {
        const S::Tier1Draw& d = *t.draws()->Get(i);
        const At draw = draws[i];
        matrices(draw(".model"), d.model());
        if (full) {
          tier1_draw(draw, d);
        } else {  // what user data can trip: the domain and a kernel's grid
          if (const S::KernelGeometry* k = d.geometry_as_KernelGeometry()) kernel_grid(draw(".geometry"), *k);
          domain(draw(".domain"), d.domain());
        }
      }
    if (has_cards)
      for (flatbuffers::uoffset_t i = 0; i < t.cards()->size(); ++i) {
        const At card = cards[i];
        matrices(card(".plane"), t.cards()->Get(i)->plane());
        domain(card(".domain"), t.cards()->Get(i)->domain());
        draws2d(card(".draws"), t.cards()->Get(i)->draws());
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
    const At material = at(".material");
    if (const S::Material* m = d.material(); present(material, m)) {
      present(material(".base_color"), m->base_color());
      const bool emission = present(material(".emission"), m->emission());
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

  void overlay(const At& at, const S::OverlaySection& o) {
    if (full) tables<S::OverlayStep>(at(".steps"), o.steps());
    if (const auto* steps = o.steps())
      for (flatbuffers::uoffset_t i = 0; i < steps->size(); ++i)
        draws2d(at(".steps")[i](".draws"), steps->Get(i)->draws());
  }
};

}  // namespace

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
  // Absent sections are the producer's defect, named by the full check alone.
  if (snapshot.view() != nullptr || c.full) {
    if (c.present(view, snapshot.view())) c.view(view, *snapshot.view(), tier1_empty);
  }
  if (t != nullptr || c.full) {
    if (c.present(tier1, t)) c.tier1(tier1, *t);
  }
  if (snapshot.overlay() != nullptr || c.full) {
    if (c.present(overlay, snapshot.overlay())) c.overlay(overlay, *snapshot.overlay());
  }
  return out;
}

Diagnostics validate_snapshot(std::span<const std::uint8_t> buffer, std::uint32_t shutter_steps,
                              SnapshotChecks checks) {
  // A buffer its producer built verifies, unless it holds more tables than the
  // verifier admits (a million): each takes at least 4 bytes, so only a buffer of
  // 4 MB or more can, and that one is verified under either checks.
  if (checks == SnapshotChecks::Full || buffer.size() >= 4'000'000) {
    flatbuffers::Verifier verifier(buffer.data(), buffer.size());
    if (!verifier.VerifyBuffer<S::FrameSnapshot>(nullptr)) {
      Diagnostics out;
      out.add(code("SNAPSHOT_INVALID"), "buffer: not a FrameSnapshot FlatBuffer");
      return out;
    }
  }
  return validate_snapshot(*flatbuffers::GetRoot<S::FrameSnapshot>(buffer.data()), shutter_steps, checks);
}

SnapshotChecks producer_snapshot_checks() {
  return self_check() ? SnapshotChecks::Full : SnapshotChecks::UserData;
}

}  // namespace palladion::ir
