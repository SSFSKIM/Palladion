// The keys of the new path (C12 N3, contract NX2), BLAKE3-256 with N1's part encoder (palladion/scene/encoder.h), each
// under a domain string never reused for another meaning:
//
//   node hash     = H("palladion.graph.node.v1", ...)                      graph.h
//   frame key     = H("palladion.frame-key.v2", hash of the picture node)
//   product key   = H("palladion.graph.product.v1", node hash, u8 port, preset key, render epoch,
//                     hash of the stored layout, opt(u64 first sample, u64 sample count))
//   render epoch  = H("palladion.render-epoch.v2", engine build id, shader pack hash, colour configuration hash,
//                     device fingerprint hash, math library identity)
//   render key    = ir::render_key(frame key, preset key, render epoch), unchanged
//
// The frame key is the picture's: roots (the output encode, a cache write, the sink's kind, the ids port) hang off the
// picture node and name no part of it, so a frame keeps its key whatever was asked of it. The preset key is
// canonical_hash(ClassPreset) (preset.h). The stored layout is a form's id and how its components are split into slots
// (tuning's slot_bytes_limit), in no other key; the sample range is absent in Phase 1, there so that a partial frame
// needs no new key. The render epoch's inputs are parameters: whoever renders supplies them.
#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

#include "palladion/gpu/device_class.h"
#include "palladion/graph/graph.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/keys.h"

namespace palladion::graph {

inline constexpr std::string_view kNodeDomain = "palladion.graph.node.v1";
inline constexpr std::string_view kFrameKeyDomain = "palladion.frame-key.v2";
inline constexpr std::string_view kProductKeyDomain = "palladion.graph.product.v1";
inline constexpr std::string_view kRenderEpochDomain = "palladion.render-epoch.v2";

ir::Hash frame_key(const ir::Hash& picture_node);
ir::Hash frame_key(const Graph& g);

struct SampleRange {
  std::uint64_t first = 0, count = 0;
};
ir::Hash product_key(const ir::Hash& node, Port port, const ir::Hash& preset_key, const ir::Hash& render_epoch,
                     const ir::Hash& stored_layout, std::optional<SampleRange> samples = std::nullopt);

struct RenderEpochInputs {
  ir::Hash engine_build_id, shader_pack, colour_config, device_fingerprint, math_library;
};
ir::Hash render_epoch(const RenderEpochInputs& in);

/// The present path's device fingerprint hash (ir::device_fingerprint_hash) of a device's facts, so a device keeps one
/// fingerprint on both paths.
ir::Hash device_fingerprint_hash(const gpu::DeviceFacts& facts);

using ir::render_key;

}  // namespace palladion::graph
