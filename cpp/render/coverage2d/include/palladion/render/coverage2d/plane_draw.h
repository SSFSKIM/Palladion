// A drawing on a plane, seen from any side, laid out for the pixels of the picture that shows it: its paths go through the
// plane's projective map, and what comes out is a flat drawing like any other, whose cover is exact at every angle. So it
// needs one cell a pixel, and one that changes is drawn as one that stands still
// (docs/doperpowers/specs/2026-12-23-c12-card-pictures-design.md, rule 12).
//
//  * What lies behind the eye, or past the picture's edge, is cut off before the map: the line along which a path is cut is
//    a line of the drawing too. So no number grows without a bound.
//  * A straight line stays one. A curve stays a curve of its degree where that is off by less than kOffCurve; else it is
//    halved. (With its ends' weights made one, a quadratic's is off by its middle's.)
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
// `window`: x0, y0, x1, y1 of the picture; what lies outside may be missing. Nullopt: a draw has a paint that isn't solid, or
// a geometry that has no path.
std::optional<PlaneDrawing> plane_drawing(const scene::PictureContent&, const PlaneMap&, const std::array<double, 4>& window, const CpuResources&);

}  // namespace palladion::render::coverage2d
