// A drawing on a plane, seen from any side, laid out for the pixels of the picture that shows it: its paths go through the
// plane's projective map, and what comes out is a flat drawing like any other, whose cover is exact at every angle. So it
// needs one cell a pixel, and one that changes is drawn as one that stands still
// (docs/doperpowers/specs/2026-12-23-c12-card-pictures-design.md, rule 12).
//
//  * What lies behind the eye, or past the picture's edge, is cut off before the map: the line along which a path is cut is
//    a line of the drawing too. So no number grows without a bound.
//  * A straight line stays one. A curve stays a curve of its degree where that is off by less than kOffCurve; else it is
//    halved. (With its ends' weights made one, a quadratic's is off by its middle's.)
//  * A draw's paint, and a soft edge, stay in the drawing: they are laid out in a frame at rest of it (scene::OnPlane), as
//    large as its nearest part is seen, and every pixel is asked for at its place there, over all that it spans.
//  * A stroke is the fill of its outline in the drawing, so it narrows with distance as the drawing does.
#pragma once
#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/render/coverage2d/cpu.h"

namespace palladion::render::coverage2d {

constexpr double kOffCurve = .03;  // px

struct PlaneMap {
  using Row = std::array<double, 3>;  // of the drawing's (x, y, 1), y up
  Row x{}, y{}, w{};                  // the place in the picture, y down, times the third
  std::vector<Row> keep;              // what of the drawing is to be drawn: where none of these is below 0. There w is above 0
};
struct PlaneDrawing {
  std::shared_ptr<const scene::PictureContent> content;  // y down, in pixels
  std::array<double, 4> box{};                           // of it; none of it where the first is not below the third
};
// `window`: x0, y0, x1, y1 of the picture; what lies outside may be missing. Nullopt: a draw is not placed directly.
std::optional<PlaneDrawing> plane_drawing(const scene::PictureContent&, const PlaneMap&, const std::array<double, 4>& window, const CpuResources&);

// Toward a plane's horizon more and more of the drawing's shapes share a pixel. The front passes lay what covers a cell in
// part as if it met what lies there by chance, so stones side by side that cover 95 % of one would cover 61 %, and the far
// floor would take the colour of its joints. So the rows of the picture that this is true of are drawn at `cells` to a
// pixel, across the horizon, and a pixel is their mean in light (coverage2d_pack.slang).
struct PlaneStrips {
  bool turned = false;          // the horizon is nearer to upright: x and y change places in what follows
  double slope = 0, at = 0;     // it goes through y = at + slope x
  double side = 1;              // 1: the plane lies at greater y
  struct Strip {
    uint32_t cells = 1;         // a power of two
    double from = 0, to = 0;    // px along y from the horizon
  };
  std::vector<Strip> all;       // from the farthest from it to the horizon itself, one next to the other
  // What is left for the picture's own pixels, and what of the drawing a strip has: x as the picture's, y in cells from
  // `first` px on. Both reach over their ends by kOver px, for the pixels there.
  static constexpr double kOver = 2;
  PlaneMap rest(const PlaneMap&) const;
  PlaneMap of(const PlaneMap&, size_t strip) const;
  double first(size_t strip) const;            // whole
  double cells_down(size_t strip) const;       // of a strip, from there on
};
// By what the drawing has where: the cells are at most about half as deep as the shapes that cover a tenth of a row or
// more. A function of the drawing, the map and the window alone.
constexpr uint32_t kMostCells = 64;  // a pixel
PlaneStrips plane_strips(const scene::PictureContent&, const PlaneMap&, const std::array<double, 4>& window, const CpuResources&);

}  // namespace palladion::render::coverage2d
