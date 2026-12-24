// Regions as polygons in the frame's pixels: chords for curves, and a stroke as the pieces its definition
// names, each wound the same way, so that the stroke is where their winding isn't zero.
#pragma once
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference::outline {

struct Edge {  // ya < yb; dir: how often the outline runs along it towards +y, less how often towards -y
  double xa, ya, xb, yb;
  int dir;
};

/// The edges of `region` with chords within `tolerance` pixels of its curves (a stroke's: of its centre
/// line and of what its normals' ends draw). Edges that two pieces share are gone.
std::vector<Edge> edges(const Region& region, double tolerance);

/// A curve's point and its direction of travel (unit; the limit where the speed is 0 at an end).
P2 point(P2 start, const Segment& s, double t);
P2 velocity(P2 start, const Segment& s, double t);
P2 end_direction(P2 start, const Segment& s, bool at_end);
/// Whether every control point is the one it starts from.
bool no_length(P2 start, const Segment& s);

}  // namespace palladion::reference::outline
