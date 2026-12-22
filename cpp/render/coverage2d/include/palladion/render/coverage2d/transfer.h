// X1. Signed sRGB extended past 1. The piecewise polynomial and all table
// values are pinned; no device pow, division, FMA, lerp or reassociation.
// Binary32 +, -, * assume round-to-nearest-even and no contraction. This
// isn't guaranteed by Vulkan without an explicit mode: G/O must check each
// device against the CPU (all finite half inputs and a dense composite sweep).
// Inputs and results below the binary32 normal range are flushed to signed
// zero. Half subnormals are normal floats and must NOT be flushed.
#pragma once
#include "palladion/render/coverage2d/record.h"
#include "palladion/render/coverage2d/encode.h"

namespace palladion::render::coverage2d {

// N3 roundHalf: clamp at ±65504 (including decode overflow), preserve both zero signs. No NaNs.
uint16_t half_bits(float);
float from_half(uint16_t);
float decode(float encoded);
float encode(float linear);

// Exact rounded quotient for composite run lengths: positive integers
// representable exactly up to 2^24, and zero or normal sums of half values.
float divide_count(float numerator, uint32_t count);

// One entry per chronological shutter step. 2D-only engine.composite:
// opaque sRGB background, rounded to half after decode. The fourth
// component of the picture is one. This is not the 3D view transform.
Picture composite(uint32_t width, uint32_t height, std::span<const std::span<const Y5>> steps,
                  std::array<float, 3> background);

}  // namespace palladion::render::coverage2d
