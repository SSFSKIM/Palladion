// The light round the lines that glow (scene::Lines::glow): one picture of it for the whole shutter, on a grid whose cells are some pixels wide, however the
// frame's views are made. It looks as 2D's glow does (mobject/effects.py), and is light: whoever lays it over a picture adds it, and asks at each pixel how much
// of it what stands there leaves to be seen, by where the grid says that it comes from (shaders/view3d/lines_halo.h.slang).
//
//   engine.lines.halo        kLineHaloForm. Input: engine.lines of the whole shutter. One node for the lines that are light, one for those that are shown as they are,
//                            each only where some of them glow. A frame that needs more splats than it was given is drawn again
//   engine.lines.halo.asks   kHaloAsksForm, for frames whose shutter is looked up in few views: which tiles of engine.solids the light asks. Inputs: the halo, and
//                            engine.solids.tiles
//
// Parameters: the view's hash, the 3D section's, `shown`, 1 for the lines that are shown as they are, and the picture's width and height; the first has the
// grid's too.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/render/view3d/air.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kLinesHalo[] = "engine.lines.halo", kHaloAsks[] = "engine.lines.halo.asks";
/// light   RGBA16Float: what a pixel gets of it, nobody standing before it
/// where   RGBA32Float: up to which nearness a thing leaves half of it to be seen, over how much more or less that goes, and how far off, px, the lines are
inline constexpr char kLineHaloForm[] = "line_halo.v1", kHaloAsksForm[] = "line_halo_asks.v1";
enum LineHaloComponent : std::uint32_t { HaloLight, HaloWhere };

/// The grids, the finest first, each of cells twice as wide as the one's before it, with some beyond the picture's edges.
struct HaloShape {
  static constexpr std::uint32_t kLevels = 7, kMargin = 8;
  struct Level {
    float from[2];
    float cell, blur;
    std::uint32_t at[2], size[2];
  };
  std::array<Level, kLevels> of{};
  std::uint32_t levels = 1, width = 0, height = 0;  // of the picture that has all of them
};
/// Of the lines of a frame that are light, or `shown` as they are, in a picture of this size. None where none of them glows.
std::optional<HaloShape> halo_shape(const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, bool shown);

namespace abi {
/// lines_halo.h.slang's.
struct HaloAt {
  float from[2]{}, per_cell[2]{};
  float per_pixel = 0, pad = 0;
  std::uint64_t light = 0, where = 0, between = 0;
};
static_assert(sizeof(HaloAt) == 48);
}  // namespace abi
/// For a reader whose picture lies `margin` px within its own. Without the handles.
abi::HaloAt halo_at(const HaloShape&, std::uint32_t margin = 0);

/// The halo of a frame in which such lines glow, and engine.lines of the whole shutter with it.
graph::NodeRef add_halo(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, bool shown);
graph::NodeRef add_halo_asks(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t width, std::uint32_t height, bool shown, graph::NodeRef halo, const graph::Input& solids);

void ensure_halo_form(graph::Registry&);
void register_lines_halo(graph::Registry&);  // after register_lines
/// engine.lines.halo.asks, for register_lines_tiles, which says who reads engine.solids.
void register_halo_asks_form(graph::Registry&);
void register_halo_asks(graph::Registry&);

}  // namespace palladion::render::view3d
