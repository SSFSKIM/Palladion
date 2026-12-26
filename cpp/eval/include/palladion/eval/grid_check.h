// Whether a grid that somebody stated for a surface is fine enough for a camera, and by how much it isn't: its edges against
// the formula (misses.h), in pixels of the picture. For whoever tells an author, as a lint; nothing is drawn by it.
#pragma once
#include <array>
#include <cstdint>
#include <span>

#include "palladion/eval/misses.h"

namespace palladion::eval {

/// Who looks, in the space that a surface's transform leads to.
struct Eye {
  std::array<double, 3> at{};
  std::array<double, 3> ahead{0, 1, 0};  // of length 1
  double pixel = 0;                      // how high a pixel is at a distance of 1; without perspective, anywhere
  double corner = 0;                     // from the middle of the picture to its corner: the angle, or without perspective how far in the scene
  bool perspective = true;
};
/// A surface in its place: x, y and z of each column of what turns and scales it, then where its origin goes.
using Stand = std::array<double, 12>;
inline constexpr Stand kAtRest{1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
/// How much longer it makes a way, at most.
double longest(const Stand& s);

struct GridCheck {
  /// How far the surface was found to be from an edge of the grid in the picture, in pixels, the worst edges being looked for
  /// by their bounds; and how far it can be from any at most. The second is nearly the first on a smooth surface, and up to
  /// some five times as much where a cell holds a crest or a point that the bound takes for sharper than it is.
  double found = 0, at_most = 0;
  double u = 0, v = 0;  // where it was found
};
/// `m` is `surface`'s own, of three outputs. The grid has so many cells over the domain. What is found to be off by less than
/// `enough` pixels isn't looked at closer.
GridCheck check_grid(const Program& surface, const Misses& m, double time, std::span<const double> reads, const std::array<double, 4>& domain,
                     std::array<std::uint32_t, 2> cells, const Stand& stand, const Eye& eye, double enough = .25);

/// How many times the grid's cells each way it takes until none is found to be off by over `tolerance` pixels: 1 where the grid
/// is fine enough, infinity where 64 times aren't (a jump).
double times_finer(const Program& surface, const Misses& m, double time, std::span<const double> reads, const std::array<double, 4>& domain,
                   std::array<std::uint32_t, 2> cells, const Stand& stand, const Eye& eye, double tolerance = .25);

}  // namespace palladion::eval
