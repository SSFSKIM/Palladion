// Where on what is lit the picture of a thing that stands in its light can be read at all. A pixel elsewhere needn't look for it, and
// what it would find is nothing, to the bit: so this changes no picture and only what one costs.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/paint.h"
#include "palladion/scene/description.h"

namespace palladion::render::coverage2d {

// One of the pictures of a thing, from sharp to soft: up to which blur it is read, as LEVEL_WIDTH has it, and where in the caster's own
// space a place reads any of its cells that has something.
struct PictureShows {
  double width;
  std::array<double, 4> box;
};
// Cells of `side` pixels, `columns` by `rows`, from the pixel (x, y) on.
struct ReachCells {
  double x, y, side;
  int columns, rows;
};

// For tests: read everything everywhere, or draw every blurred picture from its content.
struct PlainShadows {
  bool everywhere = false, drawn = false;
};
inline PlainShadows plain_shadows;

class CastReach {
 public:
  // `plane`: what the form is; null: the drawing's own plane. `t`: a pixel's place to the form's. `strays`: how many pixels beside a pixel
  // its light may be read (a stroke's middle). `net`: where the drawing lies on a plane in the world, that (PlacedNet::leans).
  CastReach(const scene::FormPiece* plane, const scene::Affine2d& t, double lift, double strays, const PlacedNet* net);
  // Calls `at_cell` for each cell that has a pixel which may read something of the picture. `read`: the form's coordinates to the
  // caster's space. False: that can't be told, and every cell may.
  bool sheet(const scene::FormCaster& c, const scene::FormLight& lamp, const scene::Affine2d& read, const std::vector<PictureShows>& levels,
             const ReachCells& cells, const std::function<void(size_t)>& at_cell) const;
  // The least and the largest blur that any pixel of them reads it with, `lo` above `hi` where none does. Nullopt: any may be read.
  struct Blurs {
    double lo, hi;
  };
  std::optional<Blurs> blurs(const scene::FormCaster& c, const scene::FormLight& lamp, const scene::Affine2d& read, const std::vector<PictureShows>& levels,
                             const ReachCells& cells) const;

 private:
  bool over(const scene::FormCaster& c, const scene::FormLight& lamp, const scene::Affine2d& read, const std::vector<PictureShows>& levels,
            const ReachCells& cells, int step, const std::function<void(const std::array<int, 4>&, const Blurs&)>& at_block) const;
  using Row = std::array<double, 3>;  // what a pixel's (x, y, 1) is multiplied by
  std::array<Row, 4> place_;          // of the form, times the fourth
  double strays_;
  std::optional<std::array<Row, 4>> leans_;  // the plane's U, V and Q (PLANE_*), and one over Q at the pixel that sees a place
};

}  // namespace palladion::render::coverage2d
