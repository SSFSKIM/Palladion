// Regions as polygons in the frame's pixels: chords for curves, and a stroke as the pieces its definition
// names, each wound the same way, so that the stroke is where their winding isn't zero.
#pragma once
#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference::outline {

struct Edge {  // ya < yb; dir: how often the outline runs along it towards +y, less how often towards -y
  double xa, ya, xb, yb;
  int dir;
};

/// The edges of `region` with chords within `tolerance` pixels of its curves (a stroke's: of its centre
/// line and of what its normals' ends draw). Edges that two pieces share are gone.
/// `within`: only what lies in it (x and y of its lowest corner, then of its highest) has to be right: a part of a curve
/// all on one side of it is one chord. Refuses a curve that takes more chords than can be made.
/// `to`: what is done to each polygon at last: the edges are of the region as this lays it down, or of what it leaves of
/// it; `tolerance` and `within` are of the region as it is.
std::vector<Edge> edges(const Region& region, double tolerance, std::optional<std::array<double, 4>> within,
                        const std::function<void(std::vector<P2>&)>& to = {});

/// A curve's point and its direction of travel (unit; the limit where the speed is 0 at an end).
P2 point(P2 start, const Segment& s, double t);
P2 velocity(P2 start, const Segment& s, double t);
P2 end_direction(P2 start, const Segment& s, bool at_end);
/// Whether every control point is the one it starts from.
bool no_length(P2 start, const Segment& s);

}  // namespace palladion::reference::outline
