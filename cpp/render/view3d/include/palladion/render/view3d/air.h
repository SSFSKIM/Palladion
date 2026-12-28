// The light and mist in a frame's air (scene::Density) as shaders/view3d/air.slang reads them: one block of bytes, made by
// the processor alone, that stands wherever the kernel that asks for it finds it.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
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
  std::uint32_t perspective, own, look, bodies;
  std::uint32_t table, bare;
  float kr, focus;
};
// Of a shutter (air.slang): a frame's air at `moments` instants.
struct AirShutter {
  std::uint32_t moments, stride, layers, needs, overlays, pad[3];
};
struct AirNeed {
  float way, soft;
};
struct AirLayer {
  float colour[3];
  std::uint32_t kind;
  float gain, a, b, start;
};
struct AirRow {
  float p[3], at, px[3], inv, py[3], pad0, d[3], pad1;
};
static_assert(sizeof(AirHead) == 80 && sizeof(AirShutter) == 32 && sizeof(AirLayer) == 32 && sizeof(AirRow) == 64);
inline constexpr std::uint32_t kAirTile = 16;  // px
inline constexpr std::uint32_t kBareView = 1;   // AirHead::bare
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
inline bool asks_air(const scene::FrameDescription& d) { return d.scene3 && !(d.scene3->densities.empty() && d.scene3->lines.empty()); }
inline constexpr std::uint32_t kBodySide = 8;  // texels of a tile
inline constexpr std::uint64_t kBodyTileBytes = kBodySide * kBodySide * 32;
/// Where in the picture of a view a body may show, and between which distances: the same for whoever walks through it and for
/// whoever reads what that left.
struct BodyArea {
  schema::RadiometricDomain domain = schema::RadiometricDomain::SceneReferred;
  bool covers = true;
  static constexpr std::uint32_t kNone = ~0u;
  std::uint32_t shader = kNone;               // which of the scene's densities, that a shader draws; kNone: clouds
  bool drawn() const { return shader != kNone; }
  std::vector<std::uint32_t> clouds;          // these of the scene's densities, the nearest first
  std::vector<std::uint32_t> of_tile, met;    // of the clouds, which may show in each tile of `list`: met[of_tile[k] .. of_tile[k + 1]]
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
  std::uint32_t reads() const;         // these two, which the other steps have a say in, as a part of its key
  std::uint64_t places() const { return (std::uint64_t(tiles) + 7) / 8 * 32; }  // bytes, before the first record
  std::uint64_t bytes() const { return places() + walked * kBodyTileBytes + (std::uint64_t(tiles) + 7) / 8 * 32; }  // in all, with where in each tile it lies
  float octaves() const;               // of each of the 65535 steps from near to far
};
/// Of a frame, an element for each of a view's bodies; of the clouds, those that are light in the scene before those that are
/// shown as they are, each kind apart by how much of its clouds' picture shows, and then each thing that a shader draws.
std::uint32_t body_count(const scene::Scene3&);
/// Of a body, by its place among them: the step whose walk this one reads.
std::uint32_t walk_of(const scene::FrameDescription&, std::uint32_t body, std::uint32_t step);
/// Whether one walk of each serves all steps: of what is lit, by light that is the mean of theirs.
bool one_walk(const scene::FrameDescription&);
/// Null in a frame without a 3D scene. It is asked for many times a frame, and a sky takes a while to go through: what the last few
/// frames got is kept, by their view's and their scene's hashes.
std::shared_ptr<const std::vector<BodyArea>> body_areas(const scene::FrameDescription&, const AirPicture&, std::uint32_t step);

/// How the lines of sight of a step's walk lie in the picture of one that was made at another moment of the scene (scene::Walked): a place of the
/// picture q (-1 to 1 and up, as if the lens weren't moved) and a distance s are h = (s q, s, 1) together, or (q, s, 1) where the lines
/// are parallel; of one of them the same place of the body is for the other at rows h.
struct WalkedWay {
  double to[3][4], back[3][4];  // from the step's to the moment's, and the other way
};
/// `body`: by its place among the frame's, which the moment has as well. `area`: of it, of the step whose walk it is. `picture`: the moment's, which sees `margin` px more than the view on
/// each side.
WalkedWay walked_way(const scene::FrameDescription&, const AirPicture&, std::uint32_t body, const BodyArea& area, const scene::FrameDescription& at, const AirPicture& picture);
/// How many px that is: what a texel's neighbours need, and a little for a camera that shakes between two moments (scene/src/walked.h, WalkRules::rim).
constexpr std::uint32_t walk_margin(std::uint32_t height) { return (height * 12 / 1000 + 8 + 3) / 4 * 4; }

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
/// By how many px of the picture a layer spreads that lies between these distances along the view, through a lens.
using AirSpread = std::function<double(double near, double far)>;
/// The air of a frame whose shutter is open, for whoever asks at any moment of it and up to any distance (air.slang, AirShutter): one block of as many
/// instants, 8 to 64, as nothing of it but its bodies goes farther between two of them than it is soft. The k-th is at (k + 1/2) / moments() of the
/// shutter. Between the description's steps the camera and what moves are mixed, so that it is the same block for a frame of two steps, three or eight.
/// A body keeps the walk of the step in whose part of the shutter an instant lies. All instants share one table of the picture's tiles, which holds what
/// any of them has there. Empty where nothing is in the air: a frame's lines aren't in it.
class AirShutter {
 public:
  static constexpr std::uint32_t kLeastMoments = 8, kMostMoments = 64;
  AirShutter(const scene::FrameDescription&, const AirPicture&);
  std::uint32_t moments() const { return moments_; }
  std::uint64_t bytes() const;  // a multiple of 16
  /// As put_air; of the bodies' products it takes those of all steps, one step's after another's. `spread`: how much wider than itself the tiles take each layer, through a lens; none: as it is.
  void put(std::uint32_t own, std::uint32_t look, std::uint32_t bodies, std::span<std::byte> to, const AirSpread& spread = {}) const;

 private:
  std::uint64_t stride() const;
  const scene::FrameDescription* frame_;
  AirPicture picture_;
  std::uint32_t layers_ = 0, moments_ = kLeastMoments;
  std::vector<abi::AirNeed> needs_;  // of each layer
};
/// The picture's tiles of 8 px, by their place in its rows, in order: those whose air may hold a body at this step (a walked
/// cloud), those where it may hold something else, and the others. `among`: these alone, unless there are none.
struct AirTiles {
  std::vector<std::uint32_t> bodies, some, none;
};
AirTiles air_tiles(const scene::FrameDescription&, const AirPicture&, std::uint32_t step, std::span<const std::uint32_t> among);

}  // namespace palladion::render::view3d
