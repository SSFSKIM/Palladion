// Flattening: a path under a transform becomes line segments within a tolerance (C1 K5, FD9).
//
// A curve is cut into uniform parameter steps, as many as the bound on its chord error from
// the second derivative needs, so every chord is within `tolerance` of the curve. Each curve
// is flattened in a canonical orientation (its control points in the lexicographically smaller
// order), so a curve and its reverse yield the same segments in opposite directions: two paths
// that share an edge, in either direction, flatten it identically. Arithmetic is IEEE float32
// without contraction (root I3), so every host produces the same segments.
#pragma once
#include <cstdint>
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

// Uniform chords a curve needs within `tolerance`: at least 1; NaN for non-finite control
// points, infinite when finite ones lie too far apart for float. npts is 3 (quadratic) or 4
// (cubic), cp its control points. flatten() splits a curve needing more than kMaxCurveSteps in
// half (de Casteljau, in its canonical orientation) until each piece needs at most that many,
// so the bound holds at any size.
inline constexpr int kMaxCurveSteps = 4096;
double curve_steps(const Point* cp, int npts, float tolerance);

struct FlattenOptions {
  Bounds* bounds = nullptr;  // grows by every transformed point
  // Pieces of a curve whose control points all lie outside `view` (on one side of it) become
  // their chord: the region between curve and chord lies outside the view, so a fill inside the
  // view is unchanged, and a huge curve costs only the pieces that cross the view.
  const Bounds* view = nullptr;
  std::vector<uint32_t>* contours = nullptr;  // index in `out` of each closed contour's first segment
};

// Appends the segments of `path` under `m`, every subpath closed (a fill's implicit close) and
// zero-length lines dropped. Throws std::range_error for a curve with non-finite transformed
// coordinates, std::length_error for one that needs more than 2^22 segments inside the view.
void flatten(const Path& path, const Affine& m, float tolerance, std::vector<Segment>& out,
             const FlattenOptions& options = {});

}  // namespace palladion::curve
