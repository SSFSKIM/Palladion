// Layers in the world as a frame reads them (C4; docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The
// graph"): of each scene::SeenLayer the one picture that shows it, the lens's copies of that picture, and where they lie.
//
//  * A layer whose content is one draw, a kept picture without a blend (scene::PictureUse::kept), is read from that
//    picture's parts (coverage2d's engine.layer2d). Any other is drawn for the frame (its engine.layers2d), as the middle of
//    the shutter shows it: on the frame's pixels, as far around the frame as blur and shutter look, or on coarser cells
//    where the lens blurs it widely.
//  * Blurred by a disc of 0.7 pixels or more, it is read from a copy of its picture, blurred by a disc of that width
//    (engine.lens2d). The copy is in the layer's own units, so it holds while the layer moves across, and its cells are an
//    eighteenth of a wide disc. From there to 1.4 pixels the picture itself passes over into it, evenly. Of a layer that comes
//    nearer or goes away over the shutter, whose disc changes with every frame, a disc under 6 pixels is mixed from two
//    copies of widths that go in steps of the eighth root of two, so that those last for some frames.
//  * What else spreads light in a copy, its cells and how they are read, is counted into its disc; what it spreads there
//    stands for the pixel's own square.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/drawn_layers.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/world2d/light.h"
#include "palladion/render/world2d/planes.h"
#include "palladion/render/world2d/world_layout.h"

namespace palladion::render::world2d {

using coverage2d::CpuResources;
using coverage2d::LayerCells;
using coverage2d::LayerName;
using coverage2d::LayerPlace;

/// All that a copy depends on: a part of a kept picture, blurred.
struct CopyName {
  ir::Hash content;
  std::array<float, 2> cells{};  // of the picture that it is made from, to a unit
  std::array<float, 2> cell{};   // the copy's own, units
  std::array<float, 2> disc{};   // the disc's diameters, units
  std::int32_t x = 0, y = 0;     // the part, of COPY_PART tiles each way
  ir::Hash light{};              // of a layer that is lit, by its run's light and the copy's place
  bool operator==(const CopyName&) const = default;
};
graph::Params copy_params(const CopyName&);
CopyName copy_name(std::span<const graph::Value>);

/// A part of a copy, and what it is made from.
struct Copy {
  CopyName name;
  LayerPlace place;             // its tiles, by the copy's grid (`drawn` and `skip` say nothing)
  std::vector<LayerName> from;  // the picture's parts that it reads; or it reads one drawn for the frame:
  const coverage2d::DrawnLayers::Picture* drawn = nullptr;
  std::vector<std::uint32_t> table;  // for the kernels: the parts of `from`, then the disc (world_layout.h), and from
  std::uint32_t lit = 0;             // this word on, where it isn't 0, the light: COPY_LIT_WORDS
  std::array<std::int64_t, 2> first{};  // the picture's cell that its table's first part, or itself, begins with
  std::array<std::uint32_t, 2> parts{};
  std::array<std::uint32_t, 2> reach{};  // of the disc, cells of the copy
  bool adding = false;                   // the picture holds draws that add light (WORLD_IS_ADDING)
  float most = 1;                        // WORLD_MOST
  std::uint32_t across() const { return place.across * COPY_TILE + 2; }  // cells, with those beside
  std::uint32_t down() const { return place.down * COPY_TILE + 2; }
  std::uint64_t words() const { return place.first() + 2 * std::uint64_t(across()) * down(); }
};
struct Disc {
  std::array<std::uint32_t, 2> reach{};
  std::vector<std::uint32_t> words;
};
/// An elliptic disc with these radii, in cells, about the middle of one, by rows (world_layout.h).
Disc disc_rows(double rx, double ry);

/// How much coarser than they should be the cells of layers' copies are, by layer, for all together to take `most` bytes: in
/// steps of the square root of two, first where a disc has the most cells across and makes up for what they spread, so that
/// it stays as wide and only its edge gets softer. A disc of a pixel or two comes last.
struct Blurred {
  double disc = 0, area = 0;  // px; and px² of the layer that the frame sees
  int copies = 1;
};
std::vector<double> coarser(std::span<const Blurred> layers, std::uint64_t most);

struct FrameWorld {
  ir::Hash hash;  // of all the layers, in order
  std::array<std::uint32_t, 2> size{};
  std::array<float, 3> background{};  // light
  std::uint32_t layers = 0;           // that can show in the frame
  bool turned = false, blurred = false, smeared = false;  // whether any is
  std::vector<std::uint32_t> table;   // world_layout.h
  std::vector<LayerName> read;        // the parts of kept pictures that are read directly, once each
  std::vector<Copy> copies;           // that are read, once each
  std::shared_ptr<const coverage2d::DrawnLayers> drawn;  // the pictures drawn for the frame; null: none is
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;  // of all kept pictures, those in `drawn` too, once each
  std::shared_ptr<const FrameLight> light;  // null: nothing in it is lit
  bool lit = false;             // some layer whose sharp picture shows is
  FramePlanes planes;           // of the layers on planes, whose records are the table's words from here on
  std::uint32_t planes_at = 0;
  double screens = 0;  // how often the layers cover the frame, as an estimate of the work
  const Copy* copy(const CopyName&) const;
};

/// Whether a frame's layers in the world, on planes or not, are all that it has in space.
bool world_alone(const scene::FrameDescription& frame);
/// A function of the description, its size and the package alone; null: no layer is in the world. It throws
/// std::invalid_argument for what can't be shown. `cells`: of the kept pictures, for their boxes. `afresh`: contents that are
/// drawn for the frame all the same. `most_copies`: bytes that the lens copies of kept pictures take together, about; those of
/// pictures drawn for the frame go with it, and take a gigabyte at most.
std::shared_ptr<const FrameWorld> frame_world(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                                              const std::shared_ptr<LayerCells>& cells, std::span<const ir::Hash> afresh = {},
                                              std::uint64_t most_copies = std::uint64_t{1} << 30,
                                              coverage2d::bin::PathStore* paths = nullptr, coverage2d::SoftStore* soft = nullptr);
}  // namespace palladion::render::world2d
