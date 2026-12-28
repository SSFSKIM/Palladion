// The host's arithmetic of the front passes' bounds: counts that saturate, and the tiles that a box can lie in.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

#include "paths.h"
#include "palladion/curve/flatten.h"
#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/stroke_sides.h"

namespace palladion::render::coverage2d::bin {
using U = uint32_t;
using Wide = uint64_t;
using curve::Point;
inline U bits(float v) { return std::bit_cast<U>(v); }
inline float real(U v) { return std::bit_cast<float>(v); }

// Saturate each intermediate at a reserved value. Even the product of
// two saturated operands fits Wide. A saturated bound never admits.
inline U sat(Wide v) { return U(std::min<Wide>(v,UINT32_MAX)); }
inline U plus(U x, U y) { return sat(Wide(x)+y); }
inline U times(U x, U y) { return sat(Wide(x)*y); }
inline void add(U& x, U v, const char* why) {
  x = plus(x,v);
  if (x == UINT32_MAX) throw Refused{why};
}

struct Box {
  float x0=1e30f, y0=1e30f, x1=-1e30f, y1=-1e30f;
  void point(Point p) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) throw Refused{"P0 nonfinite map"};
    x0 = std::min(x0,p.x); y0 = std::min(y0,p.y);
    x1 = std::max(x1,p.x); y1 = std::max(y1,p.y);
  }
  float mag() const { return std::max({std::abs(x0),std::abs(y0),std::abs(x1),std::abs(y1)}); }
};

struct Rect {
  int x,y,r,b;  // half open
  U width() const { return U(std::max(0,r-x)); }
  U height() const { return U(std::max(0,b-y)); }
  U size() const { return width()*height(); }
};
// floor and ceil of v/16, within a tile of the largest frame: conversions,
// for a library call each would be most of the walk below.
constexpr double kTiles = kGridLimit/16+1;
inline int below(float v) { return int(std::clamp(v*(1/16.),-1.,kTiles)+1)-1; }
inline int above(float v) { return int(kTiles)-int(kTiles-std::clamp(v*(1/16.),-1.,kTiles)); }
inline Rect tiles(Box a, float margin, Rect clip) {
  auto tile = [](float v) { return std::min(below(v),kGridLimit/16); };
  return {std::max(clip.x,tile(a.x0-margin)), std::max(clip.y,tile(a.y0-margin)),
          std::min(clip.r,tile(a.x1+margin)+1), std::min(clip.b,tile(a.y1+margin)+1)};
}

// What the kernels cut curves by: the bands of the frame, W by H px with its padding, and the tolerance.
struct View {
  Box outer, view;
  float band = 0, tol = 0;
};
inline View view_of(int w, int h, float tol) {
  const float band = guard_band(w,h);
  return {{-band,-band,float(w)+band,float(h)+band},{-1.f,-1.f,float(w+1),float(h+1)},band,tol};
}

// A verb of n points on the grid of pixels, and the chords that the kernels make of it.
struct Measured {
  float x0, y0, x1, y1, dx0, dx1, dy0, dy1;  // its extent, and the least and the most difference of two points in a row
  float margin;                              // how far from it a chord can lie, by rounding
  float longest;                             // a chord along an axis, at most
  U chords, least;                           // the kernel takes from `least` to `chords`
  U depth;                                   // how often the guard band halves one
  bool away;                                 // out of view: one chord from end to end, and nothing else here holds
};
Measured measure(const Point* q, int n, const View&);  // throws Refused
// A side of a stroke's cubic (stroke_sides.h), all of it in px.
struct Side {
  sides::SidesCurve curve;
  Point from, to;
  float half;
  U chords;
  float ends;  // how far `from` and `to` lie from where they should: they were rounded before the last map
  std::array<Point,4> points() const {
    std::array<Point,4> q{curve.from};
    for (int k=0; k<3; ++k) q[k+1] = {q[k].x+curve.leg[k].x,q[k].y+curve.leg[k].y};
    return q;
  }
};
Side side_of(const PathWords&, const LastMap&, const U* verb);
// `longest` and the differences of points are then the side's: no chord goes farther than three of those over the chords.
Measured measure(const Side&, const View&);
}  // namespace palladion::render::coverage2d::bin
