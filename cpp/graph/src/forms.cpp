#include "palladion/graph/forms.h"

namespace palladion::graph {

void register_engine_forms(Registry& r) {
  constexpr std::uint32_t usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  const auto tex = [&](const char* name, gpu::Format f) {
    Component c;
    c.name = name;
    c.kind = gpu::SlotKind::Texture;
    c.format = f;
    c.usage = usage;
    return c;
  };
  Component store;
  store.name = "store";
  store.kind = gpu::SlotKind::Bytes;
  store.record_bytes = 64;
  r.add_form({kY10,
              {tex("ow", gpu::Format::RGBA16Float), tex("s", gpu::Format::RGBA16Float), tex("edge", gpu::Format::R32Uint),
               tex("depth", gpu::Format::R32Float), store},
              "roundHalf",
              false});
  r.add_form({kStoredView,
              {tex("ow", gpu::Format::RGBA16Float), tex("s", gpu::Format::RGBA16Float), tex("edge", gpu::Format::R32Uint), store},
              "roundHalf",
              false});
  r.add_form({kIds, {tex("entity", gpu::Format::R32Uint)}, "", false});
}

}  // namespace palladion::graph
