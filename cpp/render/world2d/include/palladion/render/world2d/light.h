// The lamps' light on a frame's layers (scene::WorldLight; docs/doperpowers/specs/2026-12-28-c4-light-in-drawn-worlds-design.md)
// as engine.world_light works it out: a run for each layer, or sheet of a plane, that is lit (world_layout.h, RUN_WORDS).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/coverage2d/drawn_layers.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/world2d/world_layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::world2d {

/// What a caster stops, by cells of its own space (engine.cover2d; world_layout.h, COVER_ENDS).
struct Cover {
  ir::Hash name;                                // of all that it is made of
  std::vector<coverage2d::LayerName> from;      // the parts of the kept picture that it is made of; or it is one drawn for the frame:
  const coverage2d::DrawnLayers::Picture* drawn = nullptr;
  std::vector<std::uint32_t> table;             // those parts
  std::array<std::uint32_t, 2> parts{};
  std::array<std::int64_t, 2> first{}, corner{};  // the picture's cell that the table's first part begins with, and the cover's own first
  std::array<std::uint32_t, 2> cells{}, logs{};   // how many are the drawing's; and the logarithm of how many there are
  std::uint64_t words() const;
};

struct FrameLight {
  ir::Hash name;                     // of all that it is made of
  std::vector<std::uint32_t> table;  // for the kernels
  std::uint32_t runs = 0, tiles = 0, corners = 0, casters = 0;
  std::vector<Cover> covers;     // once each
  std::uint32_t first_cell = 0;  // the word where the finer cells begin,
  std::uint32_t cells = 0;       // and for how many there is room
  std::uint64_t words() const { return first_cell + std::uint64_t(LIGHT_CELL_WORDS) * cells; }
};

/// A frame's runs while its layers are laid out.
class LightMaker {
 public:
  explicit LightMaker(const scene::FrameDescription& frame);
  explicit operator bool() const { return light_ != nullptr; }
  /// Before any run: a drawing that stands in the lamps' way. `place`: what (x, y, 0, 1) of the space that the cover's cells, `scale` to a unit, are counted in comes
  /// to in the world, by columns. `sinks`: in that space, how far its lowest place, the first of `ends`, goes down while its highest stays.
  void cast(const scene::WorldCaster& caster, const std::array<double, 16>& place, double scale, const std::array<double, 2>& ends, double sinks, Cover cover);
  using Record = std::array<std::uint32_t, LIGHT_WORDS>;
  /// `place`: RUN_PLACE's, in the world. `box`: of the frame's pixels, whose edges are whole numbers: where it is looked at.
  Record add(const scene::Lit& lit, const std::array<double, 12>& place, const std::array<double, 3>& normal, const std::array<double, 4>& box);
  /// The same of a layer that faces the camera, whose space `from` takes the frame's pixels to, by their edges.
  Record add(const scene::Lit& lit, const std::array<double, 6>& from, const std::array<double, 4>& box);
  /// The hash of all that a run's light is made of.
  ir::Hash name(const Record& run) const;
  std::shared_ptr<const FrameLight> finish() const;  // null: nothing is lit
  std::vector<Cover> covers;  // those of the drawings added

 private:
  const scene::WorldLight* light_;
  std::array<double, 3> about_{};  // the numbers that the kernels have are from there
  bool begun_ = false;
  std::vector<std::uint32_t> runs_, casters_;
  std::uint32_t tiles_ = 0, corners_ = 0, words_ = LIGHT_HEAD;
};

}  // namespace palladion::render::world2d
