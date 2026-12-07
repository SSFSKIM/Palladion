// Test helpers: small display lists and a one-call render.
#pragma once
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

#include "palladion/render/tier0/resolve.h"

namespace tier0_test {

using namespace palladion::render::tier0;
using palladion::curve::Affine;
using palladion::curve::Path;
using palladion::curve::Point;

struct Rng {  // splitmix64: the same scenes on every host
  uint64_t s;
  double next() {
    uint64_t z = (s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return double((z ^ (z >> 31)) >> 11) * 0x1.0p-53;
  }
  float range(double a, double b) { return float(a + (b - a) * next()); }
};

// A display list that owns its paths.
struct Scene {
  std::deque<Path> paths;
  DisplayList list;
  Scene(int w, int h) {
    list.width = w;
    list.height = h;
  }
  Draw& add(Path p, std::array<float, 4> rgba_straight, FillRule rule = FillRule::NonZero, Affine m = {}) {
    paths.push_back(std::move(p));
    Draw d;
    d.path = &paths.back();
    d.transform = m;
    float a = rgba_straight[3];
    d.color = {rgba_straight[0] * a, rgba_straight[1] * a, rgba_straight[2] * a, a};
    d.rule = rule;
    d.entity = uint32_t(list.draws.size() + 1);
    list.draws.push_back(d);
    return list.draws.back();
  }
};

inline Path polygon(std::initializer_list<Point> pts) {
  Path p;
  bool first = true;
  for (Point q : pts) {
    if (first) p.move_to(q);
    else p.line_to(q);
    first = false;
  }
  return p.close();
}

inline Overlay render(const DisplayList& list, Mode mode, int wide_w = 64, int threads = 4, StripBuffer* keep = nullptr) {
  ThreadPool pool(threads);
  StripBuilder b(pool);
  StripBuffer sb;
  b.build(list, {mode, wide_w, nullptr}, sb);
  Overlay o;
  resolve(sb, pool, o);
  if (keep) *keep = std::move(sb);
  return o;
}

// Overlapping translucent polygons, curves, even-odd stars and thin slivers, enough of them to
// overflow the fragment slots somewhere.
inline Scene busy_scene(float dx = 0) {
  Scene s(301, 157);  // not a multiple of any tile width
  Rng rng{2026};
  for (int k = 0; k < 160; ++k) {
    Point c{rng.range(-10, 311), rng.range(-10, 167)};
    Path p;
    p.move_to(c);
    int nv = 2 + int(rng.next() * 6);
    for (int v = 0; v < nv; ++v) {
      Point q{c.x + rng.range(-40, 40), c.y + rng.range(-40, 40)};
      if (v % 3 == 1) p.cubic_to({c.x + rng.range(-40, 40), c.y + rng.range(-40, 40)}, {q.x + rng.range(-9, 9), q.y}, q);
      else if (v % 3 == 2) p.quad_to({c.x + rng.range(-40, 40), c.y + rng.range(-40, 40)}, q);
      else p.line_to(q);
    }
    p.close();
    float a = k % 4 == 0 ? 1.f : rng.range(0.1, 0.9);
    s.add(p, {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), a}, k % 3 ? FillRule::NonZero : FillRule::EvenOdd,
          Affine{1, 0, 0, 1, rng.range(-0.5, 0.5) + dx, rng.range(-0.5, 0.5)});
  }
  return s;
}

// Winding number of a closed polygon at (x, y), in double precision.
inline int winding(const std::vector<Point>& poly, double x, double y) {
  int w = 0;
  for (size_t i = 0; i < poly.size(); ++i) {
    Point a = poly[i], b = poly[(i + 1) % poly.size()];
    if (a.y == b.y) continue;
    bool down = b.y > a.y;
    double ya = down ? a.y : b.y, yb = down ? b.y : a.y;
    if (y < ya || y >= yb) continue;
    double xa = down ? a.x : b.x, xb = down ? b.x : a.x;
    double xc = xa + (y - ya) * (xb - xa) / (yb - ya);
    if (xc < x) w += down ? 1 : -1;
  }
  return w;
}

// Distance from (x, y) to the polygon's boundary.
inline double boundary_distance(const std::vector<Point>& poly, double x, double y) {
  double best = 1e30;
  for (size_t i = 0; i < poly.size(); ++i) {
    Point a = poly[i], b = poly[(i + 1) % poly.size()];
    double dx = double(b.x) - a.x, dy = double(b.y) - a.y, l2 = dx * dx + dy * dy;
    double t = l2 > 0 ? std::fmax(0, std::fmin(1, ((x - a.x) * dx + (y - a.y) * dy) / l2)) : 0;
    best = std::fmin(best, std::hypot(a.x + t * dx - x, a.y + t * dy - y));
  }
  return best;
}

}  // namespace tier0_test
