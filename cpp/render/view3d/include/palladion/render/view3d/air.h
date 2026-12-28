// The light and mist in a frame's air (scene::Density) as shaders/view3d/air.slang reads them: one block of bytes, made by
// the processor alone, that stands wherever the kernel that asks for it finds it.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/scene/strands.h"

namespace palladion::render::view3d {

namespace abi {
struct AirHead {
  std::uint32_t layers, covering, across, down;
  float scale[2], first[2];
  float depth[2], half[2];
  std::uint32_t perspective, own, look, bodies;
  std::uint32_t glows, halos, pad[2];
};
struct AirLayer {
  float colour[3];
  std::uint32_t kind;
  float gain, a, b, start;
};
struct AirRow {
  float p[3], at, px[3], inv, py[3], pad0, d[3], pad1;
};
static_assert(sizeof(AirHead) == 80 && sizeof(AirLayer) == 32 && sizeof(AirRow) == 64);
inline constexpr std::uint32_t kAirTile = 16;  // px
}  // namespace abi

/// A picture that shows the frame: its size in pixels, and how many of them lie beyond the frame on each side.
struct AirPicture {
  std::uint32_t width, height, margin = 0;
  bool lines = true;  // it draws the frame's lines, which may then be anywhere in it
};
/// By which look scene light in the air is developed where it meets what is shown as it is, a bare background or a card:
/// developed.slang's number, 0 where the air holds none. By the preset's view transform. One that has no formula there
/// (ACES) is taken for the default look. Above its bit 15 the exposure that the look sees the light by, as a half, but where that is 1.
std::uint32_t air_look(const scene::FrameDescription&, const schema::PresetSettingsT&);
/// Whether a view of the frame asks what lies before a thing: light and mist, or lines (lines.h).
inline bool asks_air(const scene::FrameDescription& d) { return d.scene3 && (!d.scene3->densities.empty() || scene::has_threads(*d.scene3)); }
/// The light round its lines that glow (lines_halo.h), which a view that draws them has in its air: a bit where some of those glow that are light, and one where
/// some do that are shown as they are.
inline std::uint32_t halos_of(const scene::FrameDescription& d) {
  std::uint32_t out = 0;
  if (d.scene3)
    for (const scene::Lines& l : d.scene3->lines) out |= l.glow == schema::LineGlow::None ? 0 : l.domain == schema::RadiometricDomain::DisplayReferred ? 2 : 1;
  return out;
}
inline constexpr std::uint32_t kBodySide = 8;  // texels of a tile
inline constexpr std::uint64_t kBodyTileBytes = kBodySide * kBodySide * 32;
/// Where in the picture of a view a body may show, and between which distances: the same for whoever walks through it and for
/// whoever reads what that left.
inline constexpr std::uint32_t kBodyClouds = 32;  // that one walk tells apart: a bit each
struct BodyArea {
  schema::RadiometricDomain domain = schema::RadiometricDomain::SceneReferred;
  bool covers = true;
  const scene::Density* shader = nullptr;  // what a shader draws; null: clouds
  std::vector<const scene::Density*> clouds;  // these, at most kBodyClouds
  std::uint32_t divide = 1;            // pixels a texel, along a side
  float shown = 1;                     // of clouds, how much of their picture there is to see
  std::uint32_t width = 0, height = 0; // texels
  std::uint32_t across = 0, tiles = 0; // tiles of kBodySide texels: in a row, and in all
  std::vector<std::uint32_t> list;     // first `walked` that may show it, then those around them, which are nothing
  std::uint32_t walked = 0;
  bool nothing = false;                // of it is in the picture of its walk, which goes through one tile all the same
  float near = 0, far = 0;             // along the view; near > 0
  std::vector<bool> shows;             // the air's tiles (abi::kAirTile) that ask it
  /// A walk serves several steps of the shutter where it may: that of `step`, whose picture is `wide` times as wide and high as
  /// the view's. `way`: from the reading step's place and distance to its (air.slang, BodyWay), with `middle`, how far away the
  /// middle of it is there; 0: the walk is the step's own. It may lie between two distances of the reading step, and is read by up to `slabs`,
  /// each by its middle's place, where one place for all of it would miss (served_by_one).
  std::uint32_t step = 0;
  double wide = 1, middle = 0, way[3][4] = {}, from = 0, to = 0;
  std::uint32_t slabs = 1;
  bool shared = false;                 // more than one step reads it
  std::uint64_t places() const { return (std::uint64_t(tiles) + 7) / 8 * 32; }  // bytes, before the first record
  std::uint64_t bytes() const { return places() + walked * kBodyTileBytes + (std::uint64_t(tiles) + 7) / 8 * 32; }  // in all, with where in each tile it lies
  float octaves() const;               // of each of the 65535 steps from near to far
};
/// Of a frame, an element for each of a view's bodies; of the clouds, those that are light in the scene before those that are
/// shown as they are, each kind apart by how much of its clouds' picture shows, and then each thing that a shader draws.
std::uint32_t body_count(const scene::Scene3&);
/// Of a body, by its place among them: the step whose walk this one reads.
std::uint32_t walk_of(const scene::FrameDescription&, std::uint32_t body, std::uint32_t step);
std::vector<BodyArea> body_areas(const scene::FrameDescription&, const AirPicture&, std::uint32_t step);

/// The lines of sight of a step's camera, in the view's own world: at the distance s along the view and the place q of the
/// picture, -1 to 1 and up, at eye + s (ahead + q.x across + q.y up) in perspective, and eye + s ahead + q.x across + q.y up else.
/// The lens shows that place at q + moved.
struct AirSight {
  std::array<double, 3> eye, across, up, ahead;
  std::array<double, 2> moved;
  bool perspective;
};
AirSight air_sight(const scene::FrameDescription&, const AirPicture&, std::uint32_t step);
/// Those of the walk through a body.
AirSight walk_sight(const scene::FrameDescription&, const AirPicture&, const BodyArea&);
/// From the view's own world to a density's own space, by rows. Zeros where it has no thickness.
std::array<std::array<double, 4>, 3> air_inverse(const scene::FrameDescription&, const scene::Density&, std::uint32_t step);

/// A multiple of 16; 0 where the frame's air holds nothing.
std::uint64_t air_bytes(const scene::FrameDescription&, const AirPicture&);
/// The air at a step of the shutter. `own`, `look`: PreparedView's air_draw and air_look. `bodies`: from which word of the
/// view's table its bodies' products follow, two words each.
void put_air(const scene::FrameDescription&, const AirPicture&, std::uint32_t step, std::uint32_t own, std::uint32_t look, std::uint32_t bodies, std::span<std::byte> to);
/// The picture's tiles of 8 px, by their place in its rows, in order: those whose air may hold a body at this step (a walked
/// cloud), those where it may hold something else, and the others. `among`: these alone, unless there are none.
struct AirTiles {
  std::vector<std::uint32_t> bodies, some, none;
};
AirTiles air_tiles(const scene::FrameDescription&, const AirPicture&, std::uint32_t step, std::span<const std::uint32_t> among);

}  // namespace palladion::render::view3d
