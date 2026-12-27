// Strands: hair, fur, grass, fibres (package.fbs, Lines with `strand`). A body of them is lit by cells in its own space and drawn as strands, as few and
// as wide as a picture can show. docs/doperpowers/ledgers/2026-12-27-3d-picture-study-fine-things.md is the study, shaders/strands has the kernels.
//
//   engine.strands.body   once for a body: how much of it there is where, what is near each of its points, and its answer to light from many ways
//   engine.strands        for a frame: which strands are drawn, where their points are at the shutter's opening, middle and close, and their light
//   engine.strands.tiles  which pieces come into which tile of the picture, the nearest first
//   engine.strands.drawn  for each pixel, what they cover of it and send to it, in view3d's lines_drawn.v1
//
// Vulkan alone as yet, on a device with rays.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::strands {

inline constexpr char kBody[] = "engine.strands.body", kBodyForm[] = "strands_body.v1";
/// head      BodyHead (shaders/strands/strands.h.slang)
/// list      the active cells
/// near      PointNear of each point
/// answers   Answer of each active cell and way
/// look      tables of its look
/// cells     RGBA16Float: its volumes, kCellVolumes of them with their levels
enum BodyComponent : std::uint32_t { BodyHeadOf, BodyList, BodyNear, BodyAnswers, BodyLook, BodyCells };

namespace abi {
struct BodyHead {
  float from[3], cell;
  std::uint32_t active, room, strands, each;
  std::uint32_t groups[3];
  float width;
  float least[3];
  std::uint32_t pad1;
  float most[3];
  std::uint32_t pad2;
  float per[3];
  std::uint32_t pad3;
};
static_assert(sizeof(BodyHead) == 96);
inline constexpr std::uint32_t kGrid = 88, kSlices = 11, kLevels = 3, kCellVolumes = 6, kWays = 48, kLookBytes = 5 * 33 * 129 * 20 + 33 * 68 + 33 * 129 * 12;
inline constexpr std::uint32_t kVolumeWidth = kGrid * kSlices, kVolumeHeight = kGrid * (kGrid / kSlices), kLevelsHeight = kVolumeHeight + kVolumeHeight / 4 + kVolumeHeight / 16;
}  // namespace abi

/// What a body's product is found by: its rows' places and looks (scene::Lines), how many points a strand has, and its look.
/// A node for each, whose inputs are the rows' products. `rounds`: how many times the light goes round in it, in its finest cells, the next and the coarsest,
/// a byte each from the lowest; 0: as many as it takes (body.cpp).
graph::NodeRef add_body(graph::GraphBuilder&, const scene::Lines&, std::uint32_t rounds = 0);
/// The kind and what makes it, for Vulkan. After rows::register_rows.
void register_body(graph::Registry&);

}  // namespace palladion::render::strands
