// Layers in the world as a frame reads them (C4; docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The
// graph"): of each scene::SeenLayer the one picture that shows it, the lens's copies of that picture, and where they lie.
//
//  * A layer whose content is one draw, a kept picture without a blend (scene::PictureUse::kept), is read from that
//    picture's parts (coverage2d's engine.layer2d). Any other is drawn for the frame, at the frame's pixels, as the middle
//    of the shutter shows it.
//  * Blurred by a disc of 0.7 pixels or more, it is read from copies of its picture, each blurred by a disc of a fixed
//    width in the layer's own units (engine.lens2d). Up to 10 pixels those widths go in steps of 2^(1/4), and the two around
//    the wanted one are mixed, by the squares of the widths, so that the blur has just the right spread. A wider disc's
//    sharp edge would show the two as a rim, so it has a copy of its own width, which costs less as its cells are coarser.
//    Up to 1.4 pixels the picture itself passes over into the copies.
//  * What else spreads light in a copy, its cells and how they are read, is counted into its disc; what it spreads there
//    stands for the pixel's own square.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/layer_view.h"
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
  bool operator==(const CopyName&) const = default;
};
graph::Params copy_params(const CopyName&);
CopyName copy_name(std::span<const graph::Value>);

/// A part of a copy, and what it is made from.
struct Copy {
  CopyName name;
  LayerPlace place;             // its tiles, by the copy's grid (`drawn` and `skip` say nothing)
  std::vector<LayerName> from;  // the picture's parts that it reads
  std::vector<std::uint32_t> table;  // for the kernels: the parts of `from`, then the disc (world_layout.h)
  std::array<std::int32_t, 2> first{};  // of the parts of `from`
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

struct FrameWorld {
  ir::Hash hash;  // of all the layers, in order
  std::array<std::uint32_t, 2> size{};
  std::array<float, 3> background{};  // light
  std::uint32_t layers = 0;           // that can show in the frame
  bool turned = false, blurred = false, smeared = false;  // whether any is
  std::vector<std::uint32_t> table;   // world_layout.h
  std::vector<LayerName> read;        // the parts of kept pictures that are read directly, once each
  std::vector<Copy> copies;           // that are read, once each
  /// The layers drawn for the frame, each as a step of `drawn` after the frame's own.
  std::vector<ir::Hash> steps;
  /// The description with those steps behind its own, which coverage2d's frame_layers and FrameData take; the frame's own
  /// where there are none.
  std::shared_ptr<const scene::FrameDescription> drawn;
  std::vector<std::shared_ptr<const scene::PictureContent>> contents;  // of all kept pictures, once each
  double screens = 0;  // how often the layers cover the frame, as an estimate of the work
  const Copy* copy(const CopyName&) const;
};

/// A function of the description, its size and the package alone; null: no layer is in the world. It throws
/// std::invalid_argument for what can't be shown. `cells`: of the kept pictures, for their boxes.
std::shared_ptr<const FrameWorld> frame_world(const std::shared_ptr<const scene::FrameDescription>& frame, int width, int height,
                                              const CpuResources& resources, const std::shared_ptr<LayerCells>& cells);
}  // namespace palladion::render::world2d
