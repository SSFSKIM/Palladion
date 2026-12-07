#include "palladion/ir/snapshot.h"

#include <cstring>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::ir {

namespace S = palladion::schema;

namespace {

struct Checker {
  Diagnostics& out;
  std::uint32_t n;

  void fail(const std::string& path, const std::string& what) {
    out.add(code("SNAPSHOT_INVALID"), path + ": " + what);
  }

  /// A per-step vector of `length` entries, `same(i)` telling whether entry i is
  /// bit-identical to entry 0.
  template <class Same>
  void steps(const std::string& path, std::size_t length, Same&& same) {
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
  void tables(const std::string& path, const flatbuffers::Vector<flatbuffers::Offset<T>>* v) {
    const std::size_t length = v == nullptr ? 0 : v->size();
    if (length <= 1) return steps(path, length, [](std::size_t) { return true; });
    const reflection::Object& type = object_of<T>();
    auto encode = [&](std::size_t i) {
      return canonical_encoding(type, reinterpret_cast<const flatbuffers::Table&>(*v->Get(static_cast<flatbuffers::uoffset_t>(i))));
    };
    const std::vector<std::uint8_t> first = encode(0);
    steps(path, length, [&](std::size_t i) { return encode(i) == first; });
  }

  void matrices(const std::string& path, const flatbuffers::Vector<const S::Mat4f*>* v) {
    const std::size_t length = v == nullptr ? 0 : v->size();
    steps(path, length, [&](std::size_t i) {
      return std::memcmp(v->Get(static_cast<flatbuffers::uoffset_t>(i)), v->Get(0), sizeof(S::Mat4f)) == 0;
    });
  }

  void kernel_params(const std::string& path, const S::KernelGeometry& k) {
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

  void domain(const std::string& path, S::RadiometricDomain d) {
    if (d == S::RadiometricDomain::Inherit)
      fail(path, "Inherit; a snapshot holds the resolved domain (DisplayReferred or SceneReferred)");
  }

  /// A field every snapshot carries: absent, it would encode the same pixels as
  /// some present value.
  bool present(const std::string& path, const void* field) {
    if (field == nullptr) fail(path, "absent; the field is required (one frame has one encoding)");
    return field != nullptr;
  }

  void draw2d(const std::string& path, const S::Draw2D& d) {
    if (d.geometry_type() == S::Geometry2D::NONE)
      fail(path + ".geometry", "absent; the field is required (one frame has one encoding)");
    if (const S::PathGeometry* g = d.geometry_as_PathGeometry()) present(path + ".geometry.path", g->path());
    present(path + ".transform", d.transform());
    if (d.paint_type() == S::Paint2D::NONE)
      fail(path + ".paint", "absent; the field is required (one frame has one encoding)");
    if (const S::SolidPaint* p = d.paint_as_SolidPaint()) present(path + ".paint.color", p->color());
    if (const S::Stroke* st = d.stroke(); st != nullptr && st->join() != S::LineJoin::Miter && st->miter_limit() != 4.0f)
      fail(path + ".stroke.miter_limit", "set with a join that is not Miter; it holds its default, 4");
  }

  void draws2d(const std::string& path, const flatbuffers::Vector<flatbuffers::Offset<S::Draw2D>>* v) {
    if (v == nullptr) return;
    for (flatbuffers::uoffset_t i = 0; i < v->size(); ++i) draw2d(path + "[" + std::to_string(i) + "]", *v->Get(i));
  }

  void view(const S::ViewSection& v) {
    present("view.background", v.background());
    present("view.frame_size", v.frame_size());
    tables<S::CameraStep>("view.steps", v.steps());
    if (const auto* steps = v.steps())
      for (flatbuffers::uoffset_t i = 0; i < steps->size(); ++i) {
        const S::CameraStep& c = *steps->Get(i);
        const std::string at = "view.steps[" + std::to_string(i) + "]";
        present(at + ".view_from_world", c.view_from_world());
        const bool perspective = c.projection() == S::Projection::Perspective;
        if (!zero_bits(perspective ? c.ortho_height() : c.vertical_fov()))
          fail(at + (perspective ? ".ortho_height" : ".vertical_fov"),
               "set on a camera that does not use it; it holds zero");
      }
  }

  void tier1(const S::Tier1Section& t, const S::ViewSection* v) {
    const bool has_lights = t.lights() != nullptr && t.lights()->size() != 0;
    const bool has_draws = t.draws() != nullptr && t.draws()->size() != 0;
    const bool has_cards = t.cards() != nullptr && t.cards()->size() != 0;
    if (present("tier1.environment", t.environment()) && !has_draws && !has_cards) {
      static constexpr std::uint8_t kZero[sizeof(S::Vec3f)] = {};
      if (std::memcmp(t.environment(), kZero, sizeof kZero) != 0)
        fail("tier1.environment", "not zero in a section with no draws and no cards; the empty Tier-1 section "
                                  "has no lights and a zero environment");
    }
    if (has_lights && !has_draws && !has_cards)
      fail("tier1.lights", "lights in a section with no draws and no cards; the empty Tier-1 section has no lights");
    if (v != nullptr && !has_draws && !has_cards && !zero_bits(v->exposure_ev100()))
      fail("view.exposure_ev100", "not zero with an empty Tier-1 section, which it cannot expose; it holds zero");
    if (has_lights)
      for (flatbuffers::uoffset_t i = 0; i < t.lights()->size(); ++i) {
        const std::string at = "tier1.lights[" + std::to_string(i) + "]";
        present(at + ".direction", t.lights()->Get(i)->direction());
        present(at + ".color", t.lights()->Get(i)->color());
      }
    if (has_draws)
      for (flatbuffers::uoffset_t i = 0; i < t.draws()->size(); ++i) {
        const S::Tier1Draw& d = *t.draws()->Get(i);
        const std::string at = "tier1.draws[" + std::to_string(i) + "]";
        matrices(at + ".model", d.model());
        if (d.geometry_type() == S::Tier1Geometry::NONE)
          fail(at + ".geometry", "absent; the field is required (one frame has one encoding)");
        if (const S::MeshGeometry* m = d.geometry_as_MeshGeometry()) present(at + ".geometry.mesh", m->mesh());
        if (const S::KernelGeometry* k = d.geometry_as_KernelGeometry()) {
          present(at + ".geometry.kernel", k->kernel());
          present(at + ".geometry.domain", k->domain());
          kernel_params(at + ".geometry.params", *k);
        }
        domain(at + ".domain", d.domain());
        if (const S::Material* m = d.material(); present(at + ".material", m)) {
          present(at + ".material.base_color", m->base_color());
          present(at + ".material.emission", m->emission());
        }
      }
    if (has_cards)
      for (flatbuffers::uoffset_t i = 0; i < t.cards()->size(); ++i) {
        const std::string at = "tier1.cards[" + std::to_string(i) + "]";
        matrices(at + ".plane", t.cards()->Get(i)->plane());
        domain(at + ".domain", t.cards()->Get(i)->domain());
        draws2d(at + ".draws", t.cards()->Get(i)->draws());
      }
  }

  void overlay(const S::OverlaySection& o) {
    tables<S::OverlayStep>("overlay.steps", o.steps());
    if (const auto* steps = o.steps())
      for (flatbuffers::uoffset_t i = 0; i < steps->size(); ++i)
        draws2d("overlay.steps[" + std::to_string(i) + "].draws", steps->Get(i)->draws());
  }
};

}  // namespace

Diagnostics validate_snapshot(const S::FrameSnapshot& snapshot, std::uint32_t shutter_steps) {
  Diagnostics out;
  if (shutter_steps == 0) {
    out.add(code("SNAPSHOT_INVALID"), "shutter_steps: 0; a preset has at least one shutter step");
    return out;
  }
  Checker c{out, shutter_steps};
  if (c.present("view", snapshot.view())) c.view(*snapshot.view());
  if (c.present("tier1", snapshot.tier1())) c.tier1(*snapshot.tier1(), snapshot.view());
  if (c.present("overlay", snapshot.overlay())) c.overlay(*snapshot.overlay());
  return out;
}

Diagnostics validate_snapshot(std::span<const std::uint8_t> buffer, std::uint32_t shutter_steps) {
  flatbuffers::Verifier verifier(buffer.data(), buffer.size());
  if (!verifier.VerifyBuffer<S::FrameSnapshot>(nullptr)) {
    Diagnostics out;
    out.add(code("SNAPSHOT_INVALID"), "buffer: not a FrameSnapshot FlatBuffer");
    return out;
  }
  return validate_snapshot(*flatbuffers::GetRoot<S::FrameSnapshot>(buffer.data()), shutter_steps);
}

}  // namespace palladion::ir
