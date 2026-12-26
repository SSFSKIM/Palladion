// The light and mist in a frame's air (scene::Density) as shaders/view3d/air.slang reads them: one block of bytes, made by
// the processor alone, that stands wherever the kernel that asks for it finds it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::render::view3d {

namespace abi {
struct AirHead {
  std::uint32_t layers, covering, across, down;
  float scale[2], first[2];
  float depth[2], half[2];
  std::uint32_t perspective, own, look, pad0;
};
struct AirLayer {
  float colour[3];
  std::uint32_t kind;
  float gain, a, b, start;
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
/// By which look scene light in the air is developed where it meets what is shown as it is, a bare background or a card:
/// developed.slang's number, 0 where the air holds none. `asked`: the preset's view transform. One that has no formula there
/// (ACES) is taken for the default look.
std::uint32_t air_look(const scene::FrameDescription&, const schema::PresetSettingsT&);
/// Whether a view of the frame asks what lies before a thing: light and mist, or lines (lines.h).
inline bool asks_air(const scene::FrameDescription& d) { return d.scene3 && !(d.scene3->densities.empty() && d.scene3->lines.empty()); }
/// A multiple of 16; 0 where the frame's air holds nothing.
std::uint64_t air_bytes(const scene::FrameDescription&, const AirPicture&);
/// The air at a step of the shutter. `own`, `look`: PreparedView's air_draw and air_look.
void put_air(const scene::FrameDescription&, const AirPicture&, std::uint32_t step, std::uint32_t own, std::uint32_t look, std::span<std::byte> to);
/// The picture's tiles of 8 px, by their place in its rows, in order: those whose air may hold something at this step,
/// and the others. `among`: these alone, unless there are none.
struct AirTiles {
  std::vector<std::uint32_t> some, none;
};
AirTiles air_tiles(const scene::FrameDescription&, const AirPicture&, std::uint32_t step, std::span<const std::uint32_t> among);

}  // namespace palladion::render::view3d
