// What a frame's clouds keep of the lamps' light from what stands behind them: the shadow of a cloud on the land.
//
//   engine.clouds.shade   of each lit cloud, for each lamp that lights it and casts shadows, a picture of the cloud as the lamp sees
//                         it: how much of the light stays in it, a quarter of the way through it, half, three quarters and all of it;
//                         and the same in smaller sizes, for the soft edge that a shadow has far behind what casts it. It
//                         follows from the clouds' shapes and from where the lamps stand to them, not from the camera, nor from
//                         where a cloud is under a sun, so that a wind which moves clouds makes none again; and clouds that are
//                         the same but for place and size have one of a sun, as those of a sky
//
// Who asks how much of a lamp's light arrives at a place (cpp/render/shadows) multiplies it by that (shaders/view3d/cloud_shades.slang).
// A lamp that stands in a cloud, or right beside it, has no such picture.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kCloudShade[] = "engine.clouds.shade", kCloudShadeGas[] = "engine.clouds.shade.gas", kCloudShadeForm[] = "clouds.shade.v1";
/// Clouds in a lamp's way that the surfaces of a frame are told of, each of them once for each lamp (clouds.slang's kMostShades). Of
/// more the largest are: what is left out is the shade of the smallest.
inline constexpr std::uint32_t kMostCloudShades = 4096;

/// cloud_shades.slang's CloudShade: a map as a place asks it.
struct CloudShadeRecord {
  float across[4], down[4];  // the frame's world to texels
  float along[4];            // to 0 where the cloud begins, 1 where it ends
  float over[4];             // what the first two are over
  std::uint32_t at[2], size[2];
  float wide[2];             // the radius of the soft edge in metres: the second times how far along, and the first
  std::uint32_t levels, lamp;  // `lamp`: the scene's
  float much, pad[3] = {};   // how much of the cloud shows
};
static_assert(sizeof(CloudShadeRecord) == 112);

struct CloudShades {
  struct Map {
    std::uint32_t density, lamp;             // which of the frame's; the first of the clouds that have it
    std::uint32_t grid;                      // the atlas's
    std::uint32_t x, y, width, height, levels;  // the largest; the smaller ones stand below each other to its right
    // In the cloud's cells: the picture's sides and the way from the lamp, unit and at right angles; of a lamp that isn't far, where it is.
    std::array<std::array<double, 3>, 3> axes;
    std::array<double, 3> eye;
    bool far;                                // the lamp's rays are parallel
    double side, first[2];                   // a texel's, and where the first begins; of a lamp that isn't far on the plane 1 before it
    double begins, through;                  // along the way: where the cloud's box begins, and how thick that is
  };
  struct Cast {
    std::uint32_t density, grid, map;        // a cloud, its shape in the atlas, and its picture
  };
  std::vector<Map> maps;
  std::vector<Cast> casts;                   // of each lamp together, and those near each other
  std::vector<CloudShadeRecord> records;     // of each of these
  std::uint32_t width = 0, height = 0;
};
/// Worked out once for a step of a frame, whoever asks: the last few are kept.
std::shared_ptr<const CloudShades> cloud_shades(const scene::FrameDescription&, std::uint32_t step, const Gases* = nullptr);

/// Whether a frame's clouds may keep light from its surfaces: one is lit, and a lamp casts.
bool clouds_shade(const scene::Scene3&);

/// cloud_shades.slang's CloudShadeGroup: so many shades one after the other, the last of them fewer, and where in the frame's world
/// their clouds lie, so that a place which none of them can shade asks none of them.
struct CloudShadeGroup {
  float middle[3], round;    // a ball around their clouds
  float away[3], wider;      // the way of a sun's light, unit, and by how much its shade gets wider on it; below 0: they are asked always
};
static_assert(sizeof(CloudShadeGroup) == 32);
inline constexpr std::uint32_t kShadeGroup = 16;
/// `of`: which of the casts, as whoever asks has them.
std::vector<CloudShadeGroup> shade_groups(const scene::FrameDescription&, const CloudShades&, std::span<const std::uint32_t> of, std::uint32_t step, const Gases* = nullptr);

/// Adds the node that makes them; none where no cloud has any.
std::optional<graph::NodeRef> add_cloud_shades(graph::GraphBuilder&, const scene::FrameDescription&, std::uint32_t step, const Gases* = nullptr);
void register_cloud_shades(graph::Registry&);  // register_bodies' part
void ensure_cloud_shade_form(graph::Registry&);  // for who reads them in a registry that may not have them

}  // namespace palladion::render::view3d
