// The tile variant where there is no Metal: none (tile_mtl.mm is the variant).
#include "internal.h"

namespace palladion::render::tier1::detail {

std::unique_ptr<TilePass> make_tile_pass(rhi::Device&, std::uint32_t, std::uint32_t, bool, bool, bool) { return nullptr; }

}  // namespace palladion::render::tier1::detail
