// A shape as the solver has it: turned to its main axes with its middle at 0, its skin as places that touch others, and how far any
// place is from it.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "../gas/distances.h"
#include "palladion/sim/stiff.h"

namespace palladion::sim::stiff {

using V3 = std::array<float, 3>;

/// A ball that lies inside of the skin and touches it, or one that is drawn along a line or an arc: for s from 0 to 1 its middle is
/// at c + u s, or where it bends, at c + u cos(bend s) + v sin(bend s).
struct Part {
  V3 c{}, u{}, v{};
  float r = 0, bend = 0;
  float much = 1;  // its share of how stiffly the whole body pushes
};
static_assert(sizeof(Part) == 48);

struct Solid {
  StiffShape::Kind kind = StiffShape::Kind::Ball;
  std::array<float, 3> size{};
  std::vector<Part> parts;
  gas::Distances far;                           // a mesh's
  float soft = 0;                               // metres: by how much it gives where it is pushed in is measured
  float reach = 0;                              // how far its skin is from its middle
  V3 low{}, high{};
  double volume = 0;                            // 0: it has no inside
  std::array<double, 3> middle{}, inertia{};    // the shape's middle in its own space; of one kilogram a cubic metre, about its main axes
  std::array<std::array<double, 3>, 3> axes{};  // rows: its main axes in its own space
};
/// An open sheet is given a back, away from the side that its faces look to, or towards it with `turned_over`.
/// `weight`: of a mesh only what its weight hangs on.
Solid solid_of(const StiffShape& shape, bool turned_over = false, bool weight = false);
/// Of an open sheet, on which side of it a place lies: 1 where its faces look, -1 behind.
class Side {
 public:
  explicit Side(const StiffShape& sheet) : far_(sheet.points, sheet.faces, false) {}
  int operator()(const std::array<double, 3>& at) const { return far_(at) < 0 ? -1 : 1; }

 private:
  gas::SkinFar far_;
};

}  // namespace palladion::sim::stiff
