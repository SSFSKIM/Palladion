// The depth arithmetic Tier 1's fragments share and a sample's depth, with no parameter block, so
// that a check module (tier1_card_depth_check.slang) can run the production expressions alone.
#pragma once
#include "palladion/msaa.slang"

// The depth of a fragment at standard 4x sample s, from its depth at the pixel centre and its slopes
// (msaa.slang's sampleDepth4 re-based): the one formula the build, the list resolve and the tile
// pass evaluate.
// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
float sampleDepthAt(float centre, float2 slope, uint s) {
    return saturate(centre + slope.x * (kSamplePos4[s].x - 0.5) + slope.y * (kSamplePos4[s].y - 0.5));
}

// The depth of a card's plane q (internal.h's card_depth_plane: z0, A, B, the anchor's bits) at the
// centre of pixel p of a frame of `size`, and its slopes per pixel: (z, A, B).
//
// Every layer of a card lies in the card's plane, so each takes its depth from the plane, never from
// its own primitive (whose interpolated depth and screen derivatives round differently from another
// layer's, so that an ulp, not the card's order, would decide which is in front). Every product here
// is exact (A1 the top k significant bits of A, A2 = A - A1, by an integer below 2^(24 - k)) and
// every sum one correctly rounded addition, so a fused multiply-add gives the same bits as a multiply
// and an add. What must not happen is a reordering of the sums, which only fast math allows: every
// module is compiled without it (Metal: MTLMathModeSafe, in rhi/src/metal/device_mtl.mm for the RHI's
// modules and in render/tier1/src/tile_mtl.mm for the tile library, which tile_pixel_rate.py checks;
// SPIR-V carries no fast-math flag). CardDepthGpu (tests/card_depth_gpu_test.cpp) holds this
// function's bits equal to the CPU's card_centre_depth at every pixel it tries, on each backend, so a
// reordering that changed a bit there fails it. A sample's depth from these slopes by sampleDepthAt
// is exact likewise: A and B hold at most 2k <= 22 significant bits, the offsets are odd eighths.
[ForceInline]
float3 cardPlaneDepth(float4 q, uint2 size, int2 p) {
    uint xy = asuint(q.w);
    uint m = max(size.x, size.y);
    uint k = min(11u, 24u - ((asuint(float(m)) >> 23) - 126u));  // internal.h's card_piece_bits: m's bit length from its exponent (m < 2^24)
    uint mask = 0xFFFFFFFFu << (24u - k);
    float dx = float(p.x - int(xy & 0xFFFFu)), dy = float(p.y - int(xy >> 16));
    float a1 = asfloat(asuint(q.y) & mask), b1 = asfloat(asuint(q.z) & mask);
    float a2 = q.y - a1, b2 = q.z - b1;
    float z = q.x + a1 * dx;
    z = z + a2 * dx;
    z = z + b1 * dy;
    z = z + b2 * dy;
    return float3(z, q.y, q.z);
}
