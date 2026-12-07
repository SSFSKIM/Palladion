// Flattening: a path under a transform becomes line segments within a tolerance (C1 K5, FD9).
//
// A curve is cut into uniform parameter steps, as many as the bound on its chord error from
// the second derivative needs, so every chord is within `tolerance` of the curve. Each curve
// is flattened in a canonical orientation (its control points in the lexicographically smaller
// order), so a curve and its reverse yield the same segments in opposite directions: two paths
// that share an edge, in either direction, flatten it identically. Arithmetic is IEEE float32
// without contraction (root I3), so every host produces the same segments.
#pragma once
#include <vector>

#include "palladion/curve/path.h"

namespace palladion::curve {

// The loosest flattening tolerance a renderer may use, in device pixels (FD9: A3's
// single-pixel floor depends on it; S1 section 3 found flattening, not sampling, sets the
// coverage error, so it is never loosened for speed).
inline constexpr float kMaxDeviceTolerance = 0.1f;

struct Segment {
  float x0, y0, x1, y1;
  friend bool operator==(const Segment&, const Segment&) = default;
};

struct Bounds {
  float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
  bool empty() const { return !(x0 <= x1 && y0 <= y1); }
  void add(float x, float y);
};

// Chords a curve needs (1 to 4096): npts is 3 (quadratic) or 4 (cubic), cp its control points.
int curve_steps(const Point* cp, int npts, float tolerance);

// Appends the segments of `path` under `m`, every subpath closed (a fill's implicit close) and
// zero-length lines dropped. `bounds`, when given, grows by every transformed point.
void flatten(const Path& path, const Affine& m, float tolerance, std::vector<Segment>& out, Bounds* bounds = nullptr);

}  // namespace palladion::curve
