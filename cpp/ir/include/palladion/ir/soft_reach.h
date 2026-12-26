// How wide a blur is over its picture, and how far a blurred picture reaches past the bounds of what is blurred, for
// whoever has to give it a box (scene/description.h SoftPicture; docs/doperpowers/specs/2026-12-23-c2-paints-groups-
// effects-design.md, section 2, and 2026-12-27-c2-growing-blur-design.md).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace palladion::ir {

/// The cells a blur is kept on are a third of its width; the blur takes eleven on each side of one, and a read of the
/// result one and a half more, of which one may lie between the bounds and the grid.
inline constexpr int kSoftCells = 3, kSoftTaps = 11;
/// In widths of the blur, along the axis it is the width of. Nothing of the picture lies further out, save within a
/// pixel or two of the output where the blur is itself no wider than that.
inline constexpr double kSoftReach = (kSoftTaps + 2.5) / kSoftCells;

/// How a blur grows: at (x, y) of the source's space it is its sigma times (a + gx x + gy y) / (1 + hx x + hy y), 0 where
/// that is below 0 (package.fbs BlurGrowth, BlurHorizon).
struct Growth {
  std::array<double, 3> by{1, 0, 0};
  std::array<double, 2> horizon{0, 0};
  bool operator==(const Growth&) const = default;
  bool even() const { return by[1] == 0 && by[2] == 0 && horizon[0] == 0 && horizon[1] == 0; }
  double over(double x, double y) const { return by[0] + by[1] * x + by[2] * y; }
  double under(double x, double y) const { return 1 + horizon[0] * x + horizon[1] * y; }
  /// Infinite at the horizon and past it.
  double at(double x, double y) const { return under(x, y) > 0 ? std::max(over(x, y) / under(x, y), 0.) : HUGE_VAL; }
};

/// Where the picture of what lies in `box` (x0, y0, x1, y1) can show: no place that lies further from it than its own blur
/// reaches, however narrow the blur is where the box is. One that grows faster than its reach shows, ever fainter, without an
/// end; so far out that nothing is left to be seen of it, kSoftFar times the box's longer side and reach, it ends.
inline constexpr double kSoftFar = 16;
inline std::array<double, 4> soft_box(const std::array<double, 4>& box, const std::array<double, 2>& sigma, const Growth& growth = {}) {
  const auto by = [&](double most) {
    return std::array{box[0] - kSoftReach * sigma[0] * most, box[1] - kSoftReach * sigma[1] * most, box[2] + kSoftReach * sigma[0] * most, box[3] + kSoftReach * sigma[1] * most};
  };
  if (growth.even()) return by(std::max(growth.by[0], 0.));
  // The widest that it is over a box is at one of its corners.
  const auto widest = [&](const std::array<double, 4>& of) {
    double most = 0;
    for (const double x : {of[0], of[2]})
      for (const double y : {of[1], of[3]}) most = std::max(most, growth.at(x, y));
    return most;
  };
  const double wide = kSoftReach * std::max(sigma[0], sigma[1]);
  if (!(wide > 0)) return box;
  // From far out inwards: every box on the way holds all of it.
  const double side = std::max({box[2] - box[0], box[3] - box[1], 0.}), here = widest(box);
  double most = kSoftFar * (side / wide + (here < HUGE_VAL ? here : 0));
  for (int k = 0; k < 64; ++k) {
    const double next = widest(by(most));
    if (!(next < most * (1 - 1e-3))) break;
    most = next;
  }
  return by(most);
}

}  // namespace palladion::ir
