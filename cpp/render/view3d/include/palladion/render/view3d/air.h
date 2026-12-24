// The light and mist in a frame's air (scene::Density) as shaders/view3d/air.slang reads them: one block of bytes, made by
// the processor alone, that stands wherever the kernel that asks for it finds it.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/render/view3d/developed.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

namespace abi {
struct AirHead {
  std::uint32_t layers, covering, across, down;
  float scale[2], first[2];
  float depth[2], half[2];
  std::uint32_t perspective, kinds, look, pad0;
  float behind[3], pad1, developed[3], pad2;
};
struct AirLayer {
  float colour[3];
  std::uint32_t kind;
  float gain, a, b, start;
};
struct AirRow {
  float p[3], at, px[3], inv, py[3], pad0, d[3], pad1;
};
static_assert(sizeof(AirHead) == 96 && sizeof(AirLayer) == 32 && sizeof(AirRow) == 64);
inline constexpr std::uint32_t kAirTile = 16;  // px
}  // namespace abi

/// A picture that shows the frame: its size in pixels, and how many of them lie beyond the frame on each side.
struct AirPicture {
  std::uint32_t width, height, margin = 0;
};
/// How the light in the air is developed with a bare background: by which look, the light that it develops to the background or
/// the nearest to it, and what it makes of that.
struct AirLook {
  Developer by = Developer::None;
  std::array<float, 3> behind{}, developed{};
  static AirLook of(const scene::FrameDescription&, std::string_view asked);  // `asked`: the preset's view transform
};
/// A multiple of 16; 0 where the frame's air holds nothing.
std::uint64_t air_bytes(const scene::FrameDescription&, const AirPicture&);
/// The air at a step of the shutter. `records`: PreparedView::air_draws; `look`: its air_look.
void put_air(const scene::FrameDescription&, const AirPicture&, std::uint32_t step, std::uint32_t records, const AirLook& look, std::span<std::byte> to);
/// The picture's tiles of 8 px, by their place in its rows, in order: those whose air may hold something at this step,
/// and the others. `among`: these alone, unless there are none.
struct AirTiles {
  std::vector<std::uint32_t> some, none;
};
AirTiles air_tiles(const scene::FrameDescription&, const AirPicture&, std::uint32_t step, std::span<const std::uint32_t> among);

}  // namespace palladion::render::view3d
