// A surface whose points move by themselves, as stiff pieces that each go their own way: a figure's forearm, hand and thigh, a flag's
// patches, the tiles of a wave. It is told by nothing but where the points are at some moments, so a rig's skin, a formula's surface
// and a mesh with samples are all the same here, and no bone has to be known.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::daemon::jobs {

using Point = std::array<double, 3>;
using Face = std::array<std::uint32_t, 3>;

/// Where something that keeps its shape is, seen from where it was at first: turned about 0, then shifted.
struct Motion {
  std::array<Point, 3> turn{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};  // rows
  Point at{};
  Point operator()(const Point& p) const;
};
/// What brings some of the points nearest to where they are now, by the squares of how far they miss. `near`: a guess, by which it also
/// goes where the points say nothing, as of three on a line.
Motion motion_of(const std::vector<Point>& first, const std::vector<Point>& now, std::span<const std::uint32_t> of, const Motion& near);

struct Piece {
  std::vector<std::uint32_t> of;  // the points whose way it goes,
  std::vector<std::uint32_t> by;  // and those that say which that is: of a few, what lies beside them too
  std::vector<Point> points;      // its skin as it is at first, a face beyond its own points on every side, and closed where it was cut out
  std::vector<Face> faces;
  bool open = false;              // of a sheet, and a sheet itself
};
struct Pieces {
  std::vector<Piece> all;
  double off = 0;                              // metres: how far a point may be from where its piece has it at the moments that were given
  std::vector<std::vector<Motion>> motions;    // of each moment, each piece's
};
/// `at`: the points at some moments, the first before the others; no two of a face at one place. `off` is what is asked for, and as many
/// pieces as `most` may miss it by more.
Pieces pieces_of(const std::vector<std::vector<Point>>& at, const std::vector<Face>& faces, double off, std::size_t most);

}  // namespace palladion::daemon::jobs
