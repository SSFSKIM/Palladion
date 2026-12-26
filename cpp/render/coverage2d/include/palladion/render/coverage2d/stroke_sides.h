// A side of a stroke's cubic, cut into chords: one text for the processor and for the kernels (coverage2d_bin.slang).
//
// The words of an outline have both ends of a side as finished points, and the control points of the centre line's cubic in
// the order in which the side goes along it, with the side on its left (curve/stroke.h, Contours). A side of n chords goes
// from its first end to its last over inner ends at n equal steps of the parameter, half the width off the curve. They are
// made from the control points as the draw's last map has them, in px: a zoom would show what is rounded before it
// (last_map.h). An inner end lies off the side by what gives chords and curve the same area, as cpu_flat.cpp's chord_end.
//
// Only + - *, comparisons and bits, which every GPU rounds as the processor does: no root, no quotient. Neither side may
// fuse a product with a sum.
#pragma once
#ifdef __cplusplus
#include <bit>
#include <cstdint>
#include "palladion/curve/path.h"
#define PLD_SIDES __attribute__((always_inline)) inline  // into loops that take many at once
#define PLD_SIDES_AT curve::Point
namespace palladion::render::coverage2d::sides {
using uint = std::uint32_t;
inline uint asuint(float x) { return std::bit_cast<uint>(x); }
inline float asfloat(uint x) { return std::bit_cast<float>(x); }
#else
#define PLD_SIDES
#define PLD_SIDES_AT float2
#endif

struct SidesCurve {
  PLD_SIDES_AT p[4];
};

PLD_SIDES PLD_SIDES_AT sides_at(float x, float y) {
  PLD_SIDES_AT p;
  p.x = x;
  p.y = y;
  return p;
}
// 1 / sqrt(x) within a few units of the last place, for x from 2^-60 to 2^60.
PLD_SIDES float sides_over_root(float x) {
  const float h = .5f * x;
  float y = asfloat(0x5f375a86u - (asuint(x) >> 1));
  y = y * (1.5f - (h * y) * y);
  y = y * (1.5f - (h * y) * y);
  return y * (1.5f - (h * y) * y);
}
// How much a map that turns and scales, and does nothing else, lengthens: its first column's length.
PLD_SIDES float sides_scale(float a, float b) {
  const float s = a * a + b * b;
  return s * sides_over_root(s);
}
// Whether a side at distance r from the curve lies beyond one edge of the view: it is one chord then, from end to end.
PLD_SIDES bool sides_away(SidesCurve q, float r, float x0, float y0, float x1, float y1) {
  bool left = true, right = true, above = true, below = true;
  for (int i = 0; i < 4; ++i) {
    left = left && q.p[i].x + r < x0;
    right = right && q.p[i].x - r > x1;
    above = above && q.p[i].y + r < y0;
    below = below && q.p[i].y - r > y1;
  }
  return left || right || above || below;
}
// The end of chord j of n, with 0 < j < n, of the side at distance r to the left of the curve.
PLD_SIDES PLD_SIDES_AT sides_end(SidesCurve q, float r, uint n, uint j) {
  // From the start on, the curve is ((a t + 1.5 b) t + 3 c) t, and its derivative three times d = (a t + b) t + c.
  const float cx = q.p[1].x - q.p[0].x, cy = q.p[1].y - q.p[0].y;
  const float hx = q.p[2].x - q.p[1].x, hy = q.p[2].y - q.p[1].y;
  const float gx = q.p[3].x - q.p[2].x, gy = q.p[3].y - q.p[2].y;
  const float ex = hx - cx, ey = hy - cy;
  const float ax = (gx - hx) - ex, ay = (gy - hy) - ey, bx = ex + ex, by = ey + ey;
  const float k = float(n), t = float(j) * sides_over_root(k * k);
  const float x = q.p[0].x + ((ax * t + 1.5f * bx) * t + 3.f * cx) * t, y = q.p[0].y + ((ay * t + 1.5f * by) * t + 3.f * cy) * t;
  const float dx = (ax * t + bx) * t + cx, dy = (ay * t + by) * t + cy;
  const float sx = (ax + ax) * t + bx, sy = (ay + ay) * t + by;
  const float o = sides_over_root(dx * dx + dy * dy), ux = dx * o, uy = dy * o;
  // By the parameter: how fast the curve turns and goes, and what the side's second derivative is across it.
  const float turns = (ux * sy - uy * sx) * o, goes = 3.f * (ux * dx + uy * dy), bends = turns * (goes - r * turns);
  const float m = n < 4u ? (8.f * k) * k : (12.f * k) * (k - 1.f);
  const float off = r - bends * sides_over_root(m * m);
  return sides_at(x - uy * off, y + ux * off);
}

#ifdef __cplusplus
// The inner ends of all chords of a side: sides_end for j from 1 to n - 1 (outline.cpp).
void sides_ends(const SidesCurve& q, float r, uint n, curve::Point* to);
}  // namespace palladion::render::coverage2d::sides
#undef PLD_SIDES
#undef PLD_SIDES_AT
#endif
