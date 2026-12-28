// What a kernel walks through (a cloud, later a gas and an author's shader in space), for the views that are seen through it.
//
//   engine.clouds.noise   what eats billows into clouds, the same for all of them and for good
//   engine.clouds.sent    how a cloud's droplets throw light from a sun toward the eye: a table, the same for good
//   engine.clouds.shape   of a frame's clouds alone: a grid for each, how far below its surface a place lies, or how far from
//                         it, and how torn and thin it is there. It follows from
//                         their shapes, so what only moves or is only seen from elsewhere makes none again
//   engine.clouds.grown   the same of a frame in which one of them grows, with how far what is there has come, or is drawn out
//   engine.clouds.gas     either of a frame that has a gas too (gas.h), whose form stands in the same pictures in bricks; and so there are
//                         kinds of the light, the walk and the shade that can read those, with the same name and .gas
//   engine.clouds.light   the light in those that lamps light, a grid for each: it follows from where they stand to the
//                         lamps and to each other, and not from the camera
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
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/gas.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kBodies[] = "engine.bodies", kCloudShapes[] = "engine.clouds.shape", kCloudsGrown[] = "engine.clouds.grown", kCloudsGas[] = "engine.clouds.gas", kCloudsGrownGas[] = "engine.clouds.grown.gas", kCloudsAllGas[] = "engine.clouds.gas.alone", kCloudNoise[] = "engine.clouds.noise", kCloudSent[] = "engine.clouds.sent",
                      kCloudLight[] = "engine.clouds.light", kCloudLightGas[] = "engine.clouds.light.gas", kBodiesGas[] = "engine.bodies.gas", kSpace[] = "engine.space";
inline constexpr char kBodiesForm[] = "bodies.v4", kCloudShapesForm[] = "clouds.shape.v10", kCloudsGrownForm[] = "clouds.grown.v6", kCloudsAllGasForm[] = "clouds.gas.v1", kCloudNoiseForm[] = "clouds.noise.v4", kCloudSentForm[] = "clouds.sent.v1",
                      kCloudLightForm[] = "clouds.light.v4", kBodiesPort[] = "bodies";
enum BodiesComponent : std::uint32_t { BodiesWhole, BodiesPlaces };

/// How the grids of a frame's clouds lie in one picture: slice beside slice, `per_row` of them.
struct CloudAtlas {
  struct Grid {
    const scene::Cloud* cloud;
    std::array<std::uint32_t, 3> cells;
    std::uint32_t per_row, x, y;  // of a gas, groups of blocks; the blocks of those begin in this row of eight texels of the picture's, and its bricks in that one of ten
    std::uint32_t blocks_row, row;
    const GasForm* gas;         // or null
    std::array<double, 3> low;  // where its first cell begins, in the cloud's own space
    double cell;                // a cell's side
    double blend;               // over which way the surfaces of its balls run into each other; 0 without billows
    double top;                 // of its highest ball
    bool comes;                 // what the noise makes there is another place's: it grows, or its sheet is drawn out
    bool travels;               // its balls go about, and nobody says where they ever are
  };
  std::vector<Grid> grids;       // of each shape once
  std::vector<std::uint32_t> of; // by the clouds' order in the frame
  std::uint32_t width = 0, height = 0;
};
/// Whether one of its clouds is a gas.
bool has_gas(const scene::Scene3&);
/// Where the scene has a gas, its samples come with it; throws std::invalid_argument without them.
CloudAtlas cloud_atlas(const scene::Scene3&, const Gases* = nullptr);

/// The grids of the light in those that are lit, a cell for each of their shapes' or for 2 x 2 x 2 of them, in one picture. Clouds of
/// one shape that stand alike toward suns alone, and are as thick for their size, have one, wherever they are: what others take of
/// its light a cloud asks of the pictures of those that stand in its way, each as a sun sees it (`casts`).
struct CloudLights {
  struct Grid {
    std::uint32_t density;  // which of the frame's densities, the first of them
    std::array<std::uint32_t, 3> cells;
    std::uint32_t per_row, x, y;
    std::uint32_t across;   // cells of its shape that one of these is long
    std::uint64_t work;     // floats, from where its cells' numbers begin while it is worked out
    bool bare = false;      // nobody asks how light it is: no lamp lights it, and it stands in others' light
  };
  std::vector<Grid> grids;
  /// A grid as one of the suns sees it, below all of these in the light's picture. In cells of the grid: the middle of the picture, its
  /// sides' ways and the one toward the sun.
  struct Cast {
    std::uint32_t grid, sun, x, y, width, height;
    std::array<double, 3> middle, across, down, way;
    double texel, metres;   // cells; and metres a cell on the way to the sun, for the first of its clouds
    std::uint64_t work;     // floats, from the beginning of all
  };
  std::vector<Cast> casts;             // `suns` of each grid, by its place; none where a cloud is alone
  std::vector<std::uint32_t> of;       // by the clouds' order in the frame
  std::uint32_t suns = 0, panels = 0;  // how many lamps are told apart
  std::uint32_t width = 0, rows = 0;   // and the rows once for each sun, below each other
  std::uint32_t below = 0;             // the casts' rows
  std::uint64_t floats = 0;
  std::uint32_t height() const { return rows * std::max(suns, 1u) + below; }
};
CloudLights cloud_lights(const scene::Scene3&, const CloudAtlas&, std::uint32_t step);

/// The nodes that make the clouds' shapes and the noise: whoever reads the first reads the second.
std::array<graph::Input, 2> add_cloud_shapes(graph::GraphBuilder&, const scene::Scene3&, const CloudAtlas&);
/// Adds what makes the frame's bodies as a step sees them, for the port.
std::vector<graph::NodeRef> add_bodies(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t step, const Gases* = nullptr);
/// Their form, where the registry has it not yet; whoever reads it asks for it first.
void ensure_bodies_form(graph::Registry&);
/// The kinds, their forms and what makes them; after register_today_kinds.
void register_bodies(graph::Registry&);

}  // namespace palladion::render::view3d
