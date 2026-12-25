// What a kernel walks through (a cloud, later a gas and an author's shader in space), for the views that are seen through it.
//
//   engine.clouds.shape   of a frame's clouds alone: a grid for each, how thick it is by itself. It follows from their
//                         shapes, so what only moves or is only seen from elsewhere makes none again
//   engine.bodies         a step of the shutter: all of the frame's clouds of one kind of light, walked through. For each line
//                         of sight of a picture as large as the view, or a half or a quarter of it a side, how light and
//                         cover grow at eight places along it (shaders/view3d/body.slang)
//
//   engine.space          one thing that a shader of the package draws, likewise (cpp/render/materials/src/space.cpp)
//
// A view's last port, "bodies", has a product of the form kBodiesForm for each of these: whoever makes another gives it the
// same form, and the air (air.h, air.slang) one more BodyArea. To the air it is a layer like a glow or a haze: a solid's
// samples, a pane, a card and the air's other layers each ask what of it lies before them.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/view3d/air.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kBodies[] = "engine.bodies", kCloudShapes[] = "engine.clouds.shape", kSpace[] = "engine.space";
inline constexpr char kBodiesForm[] = "bodies.v1", kCloudShapesForm[] = "clouds.shape.v1", kBodiesPort[] = "bodies";
enum BodiesComponent : std::uint32_t { BodiesWhole, BodiesPlaces };

/// How the grids of a frame's clouds lie in one picture: slice beside slice, `per_row` of them.
struct CloudAtlas {
  struct Grid {
    const scene::Cloud* cloud;
    std::array<std::uint32_t, 3> cells;
    std::uint32_t per_row, x, y;
    std::array<double, 3> low;  // where its first cell begins, in the cloud's own space
    double cell;                // a cell's side
  };
  std::vector<Grid> grids;       // of each shape once
  std::vector<std::uint32_t> of; // by the clouds' order in the frame
  std::uint32_t width = 0, height = 0;
};
CloudAtlas cloud_atlas(const scene::Scene3&);

/// Adds what makes the frame's bodies as a step sees them, for the port.
std::vector<graph::NodeRef> add_bodies(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t step);
/// Their form, where the registry has it not yet; whoever reads it asks for it first.
void ensure_bodies_form(graph::Registry&);
/// The kinds, their forms and what makes them; after register_today_kinds.
void register_bodies(graph::Registry&);

}  // namespace palladion::render::view3d
