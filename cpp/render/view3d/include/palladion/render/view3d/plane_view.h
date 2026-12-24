// What a view reads of a drawing on a plane at any angle (rule 12 of
// docs/doperpowers/specs/2026-12-23-c12-card-pictures-design.md). The drawing is kept in parts of engine.layer2d, whose cells
// a unit go by whole powers of 2 along its x and along its y, each by itself: far away or seen from the side it is read from
// fewer. Which pixel reads which is a function of the plane's place alone, and here all that some pixel of the view may
// ask for within the shutter are found ahead. shaders/view3d/plane_read.slang does the reading, from words().
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/view3d/plane_place.h"

namespace palladion::render::view3d {

// How a pixel reads: at how many places along the longer of its sides, and there from cells of which size.
struct PlaneRead {
  std::uint32_t places = 1;  // up to kMostPlaces
  bool along_x = true;       // the pixel's x is that side
  // The least k, not rounded up, at which 2^k cells a unit are two to a place, along the drawing's x and y.
  std::array<double, 2> cells{};
};
inline constexpr std::uint32_t kMostPlaces = 16;
inline constexpr std::size_t kPlaneDepth = 5;  // of words(): where the words are of the card whose depth this one has, from its own
inline constexpr double kPlaceLost = 1.4;  // of the cells that a place takes, what they are more than it covers
/// `lost`: times what the places are found by; 1 as a pixel does.
PlaneRead plane_read(const std::array<double, 4>& slopes, double lost = 1);

class PlaneView {
 public:
  struct Level {
    std::array<int, 2> cells{};      // powers of 2, of a unit
    std::array<std::int32_t, 2> first{};  // the first part
    std::uint32_t across = 0, down = 0;   // parts
    struct Part {
      coverage2d::LayerPlace at;    // of no tiles: it shows nothing
      std::uint32_t product = 0;    // among the names
    };
    std::vector<Part> parts;
  };
  std::vector<PlanePlace> moments;
  std::array<double, 2> from{};     // the place of the drawing that `words` count from
  std::array<int, 2> least{};       // the first of the steps along x and along y
  std::array<std::uint32_t, 2> steps{};
  std::vector<std::uint32_t> of;    // [y][x]: a step's level, or where no pixel asks for one the nearest that is coarser
  std::vector<Level> levels;        // none: nothing of it shows
  std::array<std::uint32_t, 4> reach{};  // the 8 x 8 pixels that may show it: from x, y up to x, y

  /// The level that a pixel reads its cells of; `cells` as plane_read has them.
  const Level& level(const std::array<double, 2>& cells) const;
  /// As plane_read.slang's PlaneCard has it, numbers of products and all, from a multiple of four words on.
  std::vector<std::uint32_t> words() const;
};

/// `names`: the frame's; the drawing's parts are found or added there. `box`: of what it shows (coverage2d::LayerCells). At
/// the shutter's moments, or at one. Null: it takes too many parts, or is too large for a layer's grid.
std::shared_ptr<const PlaneView> plane_view(const ir::Hash& content, const std::array<double, 4>& box, std::vector<PlanePlace> moments,
                                            std::uint32_t width, std::uint32_t height, std::vector<coverage2d::LayerName>& names);

}  // namespace palladion::render::view3d
