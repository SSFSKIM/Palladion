// The texels of copies of flat pictures whose light their author's own shader says (crowd_tiles.h.slang): the layout and the
// form between the crowd's list, which asks for them once a frame, and the node that works them out.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::view3d {

inline constexpr char kCrowdTilesForm[] = "crowd_tiles.v1";
enum CrowdTilesComponent : std::uint32_t { CrowdTilesList, CrowdTilesBlocks };

namespace abi {
inline constexpr std::uint32_t kTileBlock = 64;
struct CrowdTiles {
  std::uint32_t groups[3], tiles, texels, pad[3];
};
static_assert(sizeof(CrowdTiles) == 32 && offsetof(CrowdTiles, texels) == 16);
struct CrowdTile {
  float corner[3];
  std::uint32_t draw;
  float across[3];
  std::uint32_t row;
  float up[3];
  std::uint32_t first, size, child, at[2];
};
static_assert(sizeof(CrowdTile) == 64);
}  // namespace abi

/// Declares the form where nobody has yet.
inline bool ensure_crowd_tiles_form(graph::Registry& r, std::string* error = nullptr) {
  if (r.form(kCrowdTilesForm)) return true;
  const auto bytes = [](const char* name, std::uint32_t record) { return graph::Component{name, gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, record}; };
  return r.add_form({kCrowdTilesForm, {bytes("tiles", 16), bytes("blocks", 4)}, ""}, error);
}

}  // namespace palladion::render::view3d
