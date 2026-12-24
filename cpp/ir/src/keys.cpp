#include "palladion/ir/keys.h"

#include <string_view>

#include <blake3.h>

#include "palladion/ir/verifier.h"

namespace palladion::ir {

namespace {

/// BLAKE3 over a domain string and parts, each part fixed-width or length-prefixed.
class Hasher {
 public:
  explicit Hasher(std::string_view domain) {
    blake3_hasher_init(&h_);
    text(domain);
  }
  Hasher& hash(const Hash& v) {
    blake3_hasher_update(&h_, v.bytes.data(), v.bytes.size());
    return *this;
  }
  Hasher& byte(std::uint8_t v) {
    blake3_hasher_update(&h_, &v, 1);
    return *this;
  }
  /// A string, prefixed by its length as 8 little-endian bytes.
  Hasher& text(std::string_view s) {
    std::uint8_t length[8];
    for (int i = 0; i < 8; ++i) length[i] = std::uint8_t(std::uint64_t(s.size()) >> (8 * i));
    blake3_hasher_update(&h_, length, sizeof length);
    blake3_hasher_update(&h_, s.data(), s.size());
    return *this;
  }
  Hash done() {
    Hash out;
    blake3_hasher_finalize(&h_, out.bytes.data(), out.bytes.size());
    return out;
  }

 private:
  blake3_hasher h_;
};

/// The canonical hash of a section, or of an empty table of its type when absent.
template <class T>
Hash section(const T* table) {
  if (table != nullptr) return canonical_hash(*table);
  static const std::vector<std::uint8_t> empty = [] {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(flatbuffers::Offset<void>(fbb.EndTable(fbb.StartTable())));
    return std::vector<std::uint8_t>(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  }();
  return canonical_hash(object_of<T>(), *flatbuffers::GetRoot<flatbuffers::Table>(empty.data()));
}

}  // namespace

SectionHashes section_hashes(const schema::FrameSnapshot& snapshot) {
  return {section(snapshot.view()), section(snapshot.tier1()), section(snapshot.overlay()),
          snapshot.world() ? std::optional(canonical_hash(*snapshot.world())) : std::nullopt,
          snapshot.finish() ? std::optional(canonical_hash(*snapshot.finish())) : std::nullopt};
}

Hash frame_key(const SectionHashes& s) {
  Hasher h("palladion.frame-key.v1");
  h.hash(s.view).hash(s.tier1).hash(s.overlay);
  if (s.world) h.hash(*s.world);
  if (s.finish) h.text("finish").hash(*s.finish);
  return h.done();
}

Hash frame_key(const schema::FrameSnapshot& snapshot) { return frame_key(section_hashes(snapshot)); }

std::optional<Hash> frame_key(std::span<const std::uint8_t> snapshot) {
  flatbuffers::Verifier verifier(snapshot.data(), snapshot.size(), verifier_options());
  if (!verifier.VerifyBuffer<schema::FrameSnapshot>(nullptr)) return std::nullopt;
  return frame_key(*flatbuffers::GetRoot<schema::FrameSnapshot>(snapshot.data()));
}

Hash preset_key(const schema::ResolvedPreset& preset) { return canonical_hash(preset); }

Hash device_fingerprint_hash(const DeviceFingerprint& d) {
  return Hasher("palladion.device.v1").byte(std::uint8_t(d.backend)).text(d.adapter).text(d.driver).done();
}

Hash render_epoch(const RenderEpochInputs& in) {
  return Hasher("palladion.render-epoch.v1")
      .hash(in.engine_build_id)
      .hash(in.shader_pack)
      .hash(in.colour_config)
      .hash(device_fingerprint_hash(in.device))
      .done();
}

Hash render_key(const Hash& frame_key, const Hash& preset_key, const Hash& render_epoch) {
  return Hasher("palladion.render-key.v1").hash(frame_key).hash(preset_key).hash(render_epoch).done();
}

}  // namespace palladion::ir
