// Test helpers: measures of filled paths computed independently of the code under test's
// rasterization (exact horizontal measure per scanline, midpoint rule in y).
#pragma once
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "palladion/curve/flatten.h"

namespace curve_test {

using palladion::curve::Affine;
using palladion::curve::Path;
using palladion::curve::Segment;

struct Fill {
  double area = 0;
  int min_winding = 0, max_winding = 0;  // over the whole plane (0 outside), on intervals wider than 1e-5
};

// Area of the non-zero fill of a path of lines, over n scanlines between y0 and y1.
inline Fill nonzero_fill(const Path& p, double y0, double y1, int n) {
  std::vector<Segment> segs;
  palladion::curve::flatten(p, Affine{}, 1e-4f, segs);
  Fill f;
  double h = (y1 - y0) / n;
  std::vector<std::pair<double, int>> xs;
  for (int i = 0; i < n; ++i) {
    double y = y0 + (i + 0.5) * h + 1.234567e-7 * h;  // off any vertex row
    xs.clear();
    for (const Segment& s : segs) {
      double a = s.y0, b = s.y1;
      if (a == b) continue;
      int dir = b > a ? 1 : -1;
      double lo = std::min(a, b), hi = std::max(a, b);
      if (y < lo || y >= hi) continue;
      double t = (y - a) / (b - a);
      xs.push_back({s.x0 + t * (double(s.x1) - s.x0), dir});
    }
    std::sort(xs.begin(), xs.end());
    int w = 0;
    for (size_t k = 0; k < xs.size(); ++k) {
      w += xs[k].second;
      if (w != 0 && k + 1 < xs.size()) f.area += (xs[k + 1].first - xs[k].first) * h;
      // Intervals narrower than 1e-5 are left out of the winding range (not of the area): edges
      // that retrace each other, or nearly do once outline vertices are rounded to float (a
      // sliver of that width can wind either way, and covers nothing a renderer resolves).
      if (k + 1 < xs.size() && xs[k + 1].first - xs[k].first < 1e-5) continue;
      f.min_winding = std::min(f.min_winding, w);
      f.max_winding = std::max(f.max_winding, w);
    }
  }
  return f;
}

// Winding number of a path of lines at (x, y).
inline int winding_at(const Path& p, double x, double y) {
  std::vector<Segment> segs;
  palladion::curve::flatten(p, Affine{}, 1e-4f, segs);
  int w = 0;
  for (const Segment& s : segs) {
    double a = s.y0, b = s.y1;
    if (a == b || y < std::min(a, b) || y >= std::max(a, b)) continue;
    double xc = s.x0 + (y - a) / (b - a) * (double(s.x1) - s.x0);
    if (xc < x) w += b > a ? 1 : -1;
  }
  return w;
}

}  // namespace curve_test
