#include "palladion/graph/key.h"

#include "palladion/scene/encoder.h"

namespace palladion::graph {

ir::Hash frame_key(const ir::Hash& picture_node) { return scene::Encoder(kFrameKeyDomain).hash(picture_node).done(); }

ir::Hash frame_key(const Graph& g) { return frame_key(g.picture().hash); }

ir::Hash product_key(const ir::Hash& node, Port port, const ir::Hash& preset_key, const ir::Hash& render_epoch,
                     const ir::Hash& stored_layout, std::optional<SampleRange> samples) {
  scene::Encoder e(kProductKeyDomain);
  e.hash(node).u8(std::uint8_t(port)).hash(preset_key).hash(render_epoch).hash(stored_layout).present(samples.has_value());
  if (samples) e.u64(samples->first).u64(samples->count);
  return e.done();
}

ir::Hash render_epoch(const RenderEpochInputs& in) {
  return scene::Encoder(kRenderEpochDomain)
      .hash(in.engine_build_id)
      .hash(in.shader_pack)
      .hash(in.colour_config)
      .hash(in.device_fingerprint)
      .hash(in.math_library)
      .done();
}

ir::Hash device_fingerprint_hash(const gpu::DeviceFacts& f) {
  return ir::device_fingerprint_hash(
      {f.backend == gpu::Backend::Metal ? schema::Backend::Metal : schema::Backend::Vulkan, f.adapter, f.driver});
}

}  // namespace palladion::graph
