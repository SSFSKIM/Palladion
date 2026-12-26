// The keys of a rendered frame (C1 FD6, binding; root I3): BLAKE3-256 throughout,
// each over a domain string and fixed-width inputs, so no two compositions collide.
//
//   section hash  = canonical_hash(section)           view, tier1, overlay of a FrameSnapshot
//   frame key     = H("palladion.frame-key.v1",  view hash, tier1 hash, overlay hash; the world's hash, of a
//                     frame with a layer in the world; the finish's under "finish", of a frame that has one)
//   preset key    = canonical_hash(ResolvedPreset)    its output-affecting fields (FD8)
//   render epoch  = H("palladion.render-epoch.v1", engine build id, shader pack hash,
//                     colour configuration hash, device fingerprint hash)
//   device fingerprint hash = H("palladion.device.v1", backend, adapter name, driver
//                     version), the strings length-prefixed
//   render key    = H("palladion.render-key.v1", frame key, preset key, render epoch)
//
// The frame key names every resource and blob a frame reads by hash, since the
// snapshot does; it holds values, never timestamps, so a held frame and a beat
// shifted by whole frames keep their keys. The render epoch's inputs come from
// whoever renders (K2's device, K6's shader pack and colour configuration, K9's
// executable): here they are parameters.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::ir {

/// The canonical hash of each section of a snapshot (FD6): `C5`'s static-view reuse
/// keys on `view` and `tier1`.
struct SectionHashes {
  Hash view, tier1, overlay;
  std::optional<Hash> world = std::nullopt;  // of a frame with a layer in the world
  std::optional<Hash> finish = std::nullopt;  // of a frame that has one
  bool operator==(const SectionHashes&) const = default;
};

/// The section hashes of a snapshot whose three sections are present (one that
/// passed validate_snapshot); an absent section hashes as the empty table would.
SectionHashes section_hashes(const schema::FrameSnapshot& snapshot);
/// Over the three, and what else the frame has.
Hash frame_key(const SectionHashes& sections);
Hash frame_key(const schema::FrameSnapshot& snapshot);
/// The frame key of a serialized snapshot (root FrameSnapshot), verified first;
/// nothing when the buffer is not a FrameSnapshot.
std::optional<Hash> frame_key(std::span<const std::uint8_t> snapshot);

/// The preset key: the canonical hash of the preset resolved for a device, which
/// skips its non_semantic name and tuning.
Hash preset_key(const schema::ResolvedPreset& preset);

/// The device a frame is rendered on (FD6): its backend, the adapter's name and the
/// driver's version, as the device reports them.
struct DeviceFingerprint {
  schema::Backend backend = schema::Backend::Vulkan;
  std::string adapter;
  std::string driver;
};
Hash device_fingerprint_hash(const DeviceFingerprint& device);

/// What a render epoch hashes (FD6). The engine build id is the BLAKE3-256 of the
/// executable image of the process that renders.
struct RenderEpochInputs {
  Hash engine_build_id;
  Hash shader_pack;
  Hash colour_config;
  DeviceFingerprint device;
};
Hash render_epoch(const RenderEpochInputs& inputs);

Hash render_key(const Hash& frame_key, const Hash& preset_key, const Hash& render_epoch);

}  // namespace palladion::ir
