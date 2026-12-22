// The two denormal rules of G2's function (notes/g2.md "Denormals on Metal"; ruled into the function): every executor
// applies them, so a GPU that flushes float32 denormals (Apple) and one that keeps them agree byte for byte.
//   1. The host flushes denormal input floats (path points, transform entries) to a zero of the same sign before
//      anything reads them.
//   2. A curve's canonical direction (the walk's start: its control points in the lexicographically smaller order)
//      compares coordinates with every one below 2^-100 px in magnitude replaced by 0.
#pragma once
#include <cmath>

namespace palladion::render::coverage2d {

inline float flush_denormal(float v) { return std::fpclassify(v) == FP_SUBNORMAL ? std::copysign(0.f, v) : v; }
inline constexpr float kTinyCoordinate = 0x1p-100f;  // rule 2's bound (the kernels: asfloat(0x0D800000))
inline float tiny_to_zero(float v) { return std::fabs(v) < kTinyCoordinate ? 0.f : v; }

}  // namespace palladion::render::coverage2d
