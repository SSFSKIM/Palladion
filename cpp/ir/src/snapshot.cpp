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
};

}  // namespace

Diagnostics validate_snapshot(const S::FrameSnapshot& snapshot, std::uint32_t shutter_steps) {
  Diagnostics out;
  if (shutter_steps == 0) {
    out.add(code("SNAPSHOT_INVALID"), "shutter_steps: 0; a preset has at least one shutter step");
    return out;
  }
  Checker c{out, shutter_steps};
  c.tables<S::CameraStep>("view.steps", snapshot.view() == nullptr ? nullptr : snapshot.view()->steps());
  if (const S::Tier1Section* t = snapshot.tier1()) {
    if (const auto* draws = t->draws()) {
      for (flatbuffers::uoffset_t i = 0; i < draws->size(); ++i) {
        const S::Tier1Draw& d = *draws->Get(i);
        const std::string at = "tier1.draws[" + std::to_string(i) + "]";
        c.matrices(at + ".model", d.model());
        if (const S::KernelGeometry* k = d.geometry_as_KernelGeometry()) c.kernel_params(at + ".geometry.params", *k);
      }
    }
    if (const auto* cards = t->cards())
      for (flatbuffers::uoffset_t i = 0; i < cards->size(); ++i)
        c.matrices("tier1.cards[" + std::to_string(i) + "].plane", cards->Get(i)->plane());
  }
  if (const S::OverlaySection* o = snapshot.overlay()) c.tables<S::OverlayStep>("overlay.steps", o->steps());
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
