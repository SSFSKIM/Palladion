// The light and mist in a frame's air (scene::Density) as shaders/view3d/air.slang reads them: one block of bytes, made by
// the processor alone, that stands wherever the kernel that asks for it finds it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::render::view3d {

namespace abi {
struct AirHead {
  std::uint32_t layers, covering, across, moments;
  float scale[2], first[2];
  float depth[2], half[2];
  std::uint32_t perspective, kinds, down, pad;
};
struct AirLayer {
  float colour[3];
  std::uint32_t kind;
  float gain, a, b, pad;
};
struct AirRow {
  float p[3], at, px[3], inv, py[3], pad0, d[3], pad1;
};
static_assert(sizeof(AirHead) == 64 && sizeof(AirLayer) == 32 && sizeof(AirRow) == 64);
inline constexpr std::uint32_t kAirTile = 16;  // px
}  // namespace abi

/// A picture that shows the frame: its size in pixels, and how many of them lie beyond the frame on each side.
struct AirPicture {
  std::uint32_t width, height, margin = 0;
};
/// Whether what lies in the air, or how the camera sees it, changes from step to step.
bool air_moves(const scene::FrameDescription&);
/// A multiple of 16; 0 where the frame's air holds nothing. `paced`: with a word for each tile that says how much what lies
/// there changes (air.slang's airPace).
std::uint64_t air_bytes(const scene::FrameDescription&, const AirPicture&, std::uint32_t moments = 1, bool paced = false);
/// The air at these steps of the shutter. `records`: PreparedView::air_records. `reach`: paced, for surfaces that come from
/// up to so many px away.
void put_air(const scene::FrameDescription&, const AirPicture&, std::span<const std::uint32_t> steps, std::uint32_t records, std::span<std::byte> to,
             std::optional<std::uint32_t> reach = std::nullopt);
/// The picture's tiles of 8 px, by their place in its rows, in order: those whose air may hold something at these steps,
/// and the others. `among`: these alone, unless there are none.
struct AirTiles {
  std::vector<std::uint32_t> some, none;
};
AirTiles air_tiles(const scene::FrameDescription&, const AirPicture&, std::span<const std::uint32_t> steps, std::span<const std::uint32_t> among);

}  // namespace palladion::render::view3d
