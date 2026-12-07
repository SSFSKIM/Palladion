// The CPU mirror of Tier 0's resolve: the GPU resolve's oracle (C1 FD9, FD15), computing the
// fields of Y5 from a strip buffer.
//
// Per pixel, over a transparent base, the commands of its wide tile composite in paint order,
// source-over in sRGB-encoded values. In a simple 4 x 4 tile each command's coverage composites
// as an alpha. In a complex one (strips.h) the pixel keeps up to kFragments fragments, each a set of samples
// with one premultiplied colour: a mask splits fragments, an opaque command replaces the samples
// it covers, and the pixel is the sample-weighted mean of its fragments, which is the exact
// per-sample composite while no more than kFragments distinct fragments exist; beyond that the
// fragment nearest in colour absorbs the new one (counted in `overflows`), the lowest index among
// equally near ones. Fragment colours are fixed point (strips.h kFixedOne) with integer arithmetic
// throughout, so the GPU kernel, which follows the same steps, takes the same decisions and
// computes the same fragment colours bit for bit; a simple tile's colour is float, within FD15's
// one code.
#pragma once
#include <cstdint>
#include <vector>

#include "palladion/render/tier0/strips.h"

namespace palladion::render::tier0 {

inline constexpr int kFragments = 6;

// Y5's fields for one frame, as the CPU computes them.
struct Overlay {
  int width = 0, height = 0;
  std::vector<float> rgba;      // premultiplied colour and alpha, sRGB-encoded, 4 per pixel
  std::vector<float> alpha_at;  // b_s: the alpha at each 3D sample position, 4 per pixel, as
                                // 1 - prod(1 - a) over the paints covering it (exact on any IEEE device)
  std::vector<uint32_t> entity;  // FD5: the frontmost draw covering 3D sample position 0 with non-zero alpha; 0 none
  uint64_t overflows = 0;        // fragment merges (pixels needing more than kFragments)
};

void resolve(const StripBuffer& strips, ThreadPool& pool, Overlay& out);

}  // namespace palladion::render::tier0
