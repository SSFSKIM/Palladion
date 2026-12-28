// Where a pixel of a sweep finds what `nearDraws` left it (bin_layout.h, "Sweeps"). For who has the buffers `gWork` and `gCover` and
// the layout's `cU` and `at`.
#pragma once
#include "coverage2d_sweep_common.slang"

// How a path stands to a pixel all through a part of the shutter: out, in, or near its edge, with where the words of that are.
struct Near {
  bool in_, touched;
  uint raw, at_;
};
Near near_at(uint cover, uint q) {
  Near n;
  n.raw = cU(C_COVER+V_RAW)+SW_RAW_WORDS*cover;
  const uint r = q>>4, x = q&15u, row = gCover[n.raw+r];
  n.in_ = ((row>>x)&1u) != 0u;
  n.touched = ((row>>(16u+x))&1u) != 0u;
  n.at_ = 0u;
  if (n.touched) {
    uint before = countbits((row>>16)&((1u<<x)-1u));
    if ((r&1u) != 0u) before += countbits(gCover[n.raw+r-1u]>>16);
    n.at_ = gCover[n.raw+16u+(r>>1)]+before*(gCover[n.raw+24u]&0x7fffffffu);
  }
  return n;
}
// The pieces near such a pixel, one after another.
struct Pieces {
  uint at_, batches, batch, base;
  uint2 left;
  __init(Near n) {
    at_ = n.at_;
    batches = ((gCover[n.raw+24u]&0x7fffffffu)-1u)>>1;
    base = cU(C_REG+2u*R_SEGT)+gCover[n.raw+25u];
    batch = 0u;
    left = uint2(gCover[at_+1u],gCover[at_+2u]);
  }
  [mutating] bool next(out uint* piece) {
    piece = nullptr;
    [loop] while (all(left == 0u)) {
      if (++batch >= batches) return false;
      left = uint2(gCover[at_+1u+2u*batch],gCover[at_+2u+2u*batch]);
    }
    uint j;
    if (left.x != 0u) {
      j = firstbitlow(left.x);
      left.x &= left.x-1u;
    } else {
      j = 32u+firstbitlow(left.y);
      left.y &= left.y-1u;
    }
    piece = gWork+cU(C_REG+2u*R_PIECES)+G2_PIECE_WORDS*gWork[base+64u*batch+j];
    return true;
  }
};
