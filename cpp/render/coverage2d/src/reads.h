// How a paint is read on the CPU: the arithmetic that every device rounds alike, a list's colours, and the colour at a
// depth in an edge (coverage2d_paint.slang, coverage2d_edge.slang).
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

#include "palladion/render/coverage2d/paint_layout.h"

namespace palladion::render::coverage2d::reads {

// In binary32 from here on, as pictures are read: each operation rounded by itself, in the order that is written here,
// and none that a device may round otherwise (a division, a root).
using F4 = std::array<float, 4>;

inline float cell(uint32_t v) { return std::bit_cast<float>(v << 7 | 0x3f800000u) - 1.f; }  // of 2^16
constexpr float kWhole = 0x1.0001p0f;  // a cell's 65535 to one
inline uint32_t fixed(float v) { return (std::bit_cast<uint32_t>(v + 1.f) - 0x3f800000u) << 1; }  // [0, 1] to 2^-24

inline float inverse(float v) {  // 1 / v
  float y = std::bit_cast<float>(0x7ef311c7u - std::bit_cast<uint32_t>(v));
  for (int i = 0; i < 3; ++i) y = y * (2.f - v * y);
  return y;
}
inline float inverse_root(float v) {  // 1 / sqrt(v)
  const float half = .5f * v;
  float y = std::bit_cast<float>(0x5f3759dfu - (std::bit_cast<uint32_t>(v) >> 1));
  for (int i = 0; i < 3; ++i) y = y * (1.5f - (half * y) * y);
  return y;
}
// Linear light of an encoded sRGB value and back, both in [0, 1]; there and back is .06 of 255 codes off at most.
inline float light_of(float v) {
  if (v <= 0x1.4b5dccp-5f) return v * 0x1.3d0722p-4f;
  return ((((0x1.e9be8p-5f * v - 0x1.edef92p-3f) * v + 0x1.3908e6p-1f) * v + 0x1.13e4fap-1f) * v + 0x1.ee0d24p-6f) * v + 0x1.08e8dcp-10f;
}
inline float code_of(float v) {
  if (v <= 0x1.9a5c38p-9f) return v * 0x1.9d70a4p+3f;
  const float r = inverse_root(inverse_root(v));  // the fourth root
  return std::min((((0x1.4d20a2p-4f * r - 0x1.578db4p-2f) * r + 0x1.1f681p+0f) * r + 0x1.91afb2p-3f) * r - 0x1.08a61cp-4f, 1.f);
}
// The colour under a form's lights (paint_layout.h FORM_SHADE, LIGHT_FACTOR), of which each makes its own.
struct Surface {
  std::array<float, 3> b;
  float s, alpha;
  explicit Surface(const std::array<uint32_t, 4>& c) : alpha(float(c[3]) * 0x1p-24f) {  // premultiplied, encoded, in 2^-24
    const float per = c[3] ? inverse(alpha) * 0x1p-24f : 0.f;
    for (size_t k = 0; k < 3; ++k) b[k] = light_of(std::min(float(c[k]) * per, 1.f));
    const float y = std::min((0x1.1020c4p+2f * b[0] + 0x1.c9ba5ep+3f * b[1]) + 0x1.71a9fcp+0f * b[2], 1.f);
    s = y * y;
  }
  float times(float factor, float sheen, size_t k) const { return code_of(std::clamp(factor * (b[k] + sheen * s), 0.f, 1.f)); }
};

struct List {
  const uint32_t* w;
  uint32_t n, bits;
  struct Piece {
    float from, per, to;
    F4 c0, c1;
    F4 at(float q) const {
      const float f = (q - from) * per;
      F4 r;
      for (size_t k = 0; k < 4; ++k) r[k] = c0[k] + f * (c1[k] - c0[k]);
      return r;
    }
  };
  static F4 cells(uint32_t a, uint32_t b) { return {cell(a & 0xffffu), cell(a >> 16), cell(b & 0xffffu), cell(b >> 16)}; }
  const uint32_t* entry(uint32_t i) const { return w + LIST_HEADER + (size_t(4) << bits) + size_t(i) * ENTRY_WORDS; }
  F4 color(uint32_t i) const { return cells(entry(i)[ENTRY_COLOR], entry(i)[ENTRY_COLOR + 1]); }
  float place(uint32_t i) const { return std::bit_cast<float>(entry(i)[ENTRY_PLACE]); }
  uint32_t cell_at(float q) const { return std::min(uint32_t(q * float(1u << bits)), (1u << bits) - 1); }
  // The last entry at or before q, in [0, 1], and the piece from it on.
  uint32_t find(float q, Piece& p) const {
    uint32_t i = entry(n)[cell_at(q)];
    while (i + 1 < n && place(i + 1) <= q) ++i;
    const uint32_t next = std::min(i + 1, n - 1);
    p = {place(i), std::bit_cast<float>(entry(i)[ENTRY_PER]), place(next), color(i), color(next)};
    return i;
  }
  // The integral of the colour from q0 to q1. Its parts are colours times lengths inside the range, but for whole pieces.
  F4 sum(float q0, float q1) const {
    Piece p, o;
    const uint32_t i = find(q0, p), j = find(q1, o);
    const F4 a = p.at(q0), b = o.at(q1);
    F4 r;
    if (i == j) {
      for (size_t k = 0; k < 4; ++k) r[k] = (.5f * (a[k] + b[k])) * (q1 - q0);
      return r;
    }
    for (size_t k = 0; k < 4; ++k) {
      r[k] = (.5f * (a[k] + p.c1[k])) * (p.to - q0) + (.5f * (o.c0[k] + b[k])) * (q1 - o.from);
      if (j != i + 1) r[k] = r[k] + (std::bit_cast<float>(entry(j)[ENTRY_SUM + k]) - std::bit_cast<float>(entry(i + 1)[ENTRY_SUM + k]));
    }
    return r;
  }
  // The mean over `extent` about t.
  F4 mean(uint32_t spread, float t, float extent) const {
    const auto whole = [&](size_t k) { return std::bit_cast<float>(w[LIST_MEAN + k]); };
    if (spread == SPREAD_PAD) {
      const float middle = std::clamp(t, -extent, 1.f + extent), a = middle - .5f * extent, b = a + extent;
      const float lo = std::clamp(a, 0.f, 1.f), hi = std::clamp(b, 0.f, 1.f);
      const float before = std::max(std::min(b, 0.f) - a, 0.f), after = std::max(b - std::max(a, 1.f), 0.f);
      F4 s = sum(lo, hi);
      const F4 first = color(0), last = color(n - 1);
      const float per = inverse((before + (hi - lo)) + after);
      for (size_t k = 0; k < 4; ++k) s[k] = ((before * first[k] + s[k]) + after * last[k]) * per;
      return s;
    }
    if (extent >= 16.f) return {whole(0), whole(1), whole(2), whole(3)};
    const float from = t - .5f * extent, base = std::floor(from), a = from - base, b = a + extent;
    const bool odd = spread == SPREAD_REFLECT && base - 2.f * std::floor(.5f * base) != 0.f;
    const auto part = [&](float q0, float q1, bool back) { return back ? sum(1.f - q1, 1.f - q0) : sum(q0, q1); };
    if (b <= 1.f) {
      F4 s = part(a, b, odd);
      const float per = inverse(b - a);
      for (float& c : s) c = c * per;
      return s;
    }
    const float periods = std::floor(b), rest = b - periods, between = periods - 1.f;
    const bool other = spread == SPREAD_REFLECT && periods - 2.f * std::floor(.5f * periods) != 0.f;
    F4 s = part(a, 1.f, odd);
    const F4 e = part(0.f, rest, odd != other);
    const float per = inverse(((1.f - a) + rest) + between);
    for (size_t k = 0; k < 4; ++k) s[k] = ((s[k] + e[k]) + between * whole(k)) * per;
    return s;
  }
};

// The list's colour at the depth t in an edge, a pixel covering `stretch` of t (coverage2d_edge.slang). The list's place is
// t `per` + `start`; up to a stretch of `plain` of it a pixel shows the colour at its middle. `grain`: what moves t on the
// border, less and less up to the edge's ends.
struct EdgeEnds {
  float per, start, plain;
};
inline F4 edge_colour(const List& list, const EdgeEnds& ends, float t, float stretch, float grain) {
  if (t > -.5f && t < .5f) t = t + grain * (1.f - (4.f * t) * t);
  const float at = t * ends.per + ends.start, extent = stretch * ends.per;
  if (extent <= ends.plain || at >= 1.f + .5f * extent || at <= -(.5f * extent)) {
    const float q = std::clamp(at, 0.f, 1.f);
    const uint32_t i = list.cell_at(q);
    const uint32_t* cell = list.w + LIST_HEADER + 4 * size_t(i);
    if (cell[0] != CELL_NOT_PLAIN || cell[1] != 0) {
      const F4 c0 = List::cells(cell[0], cell[1]), c1 = List::cells(cell[2], cell[3]);
      const float f = q * float(1u << list.bits) - float(i);
      F4 c;
      for (size_t k = 0; k < 4; ++k) c[k] = c0[k] + f * (c1[k] - c0[k]);
      return c;
    }
  }
  return list.mean(SPREAD_PAD, at, std::max(extent, 0x1p-20f));
}

inline float length(float x, float y) {
  const float square = (x * x + y * y) + 0x1p-60f;
  return square * inverse_root(square);
}

// What a pixel gains through two maps, one after the other: each what its two coordinates gain by one along x, then along y.
inline std::array<float, 4> through(const std::array<float, 4>& first, const std::array<float, 4>& then) {
  return {then[0] * first[0] + then[2] * first[1], then[1] * first[0] + then[3] * first[1], then[0] * first[2] + then[2] * first[3], then[1] * first[2] + then[3] * first[3]};
}
// A pixel's parallelogram as an ellipse of the same spread: its longer side and the way along it, and its shorter.
struct Ellipse {
  float most, least, x, y;
};
inline Ellipse ellipse_of(const std::array<float, 4>& m) {
  const float a = m[0] * m[0] + m[2] * m[2], b = m[0] * m[1] + m[2] * m[3], c = m[1] * m[1] + m[3] * m[3], d = .5f * (a - c);
  const float h = length(d, b), square = (.5f * (a + c) + h) + 0x1p-60f, most = square * inverse_root(square);
  const float x = d >= 0.f ? h + d : b, y = d >= 0.f ? b : h - d, per = inverse_root((x * x + y * y) + 0x1p-60f);
  return {most, std::fabs(m[0] * m[3] - m[1] * m[2]) * inverse(most), x * per, y * per};
}

}  // namespace palladion::render::coverage2d::reads
