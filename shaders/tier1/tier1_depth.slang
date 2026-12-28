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

// How far apart in depth two surfaces may be and still touch, at a sample of one that has this depth and these slopes: what
// its depth and the other's may be off by. The raster rounds a triangle's corners to 1/256 of a pixel, which moves the depth
// of what it draws by as much of its slope; and places are kept in 32 bits, counted from some way off the camera. So it is
// 1/256 of a pixel, measured across the surface: at any distance and size, and seen from its edge too.
//
// Of two that touch the later draw is in front, whatever they are, as of two at one depth (snapshot.fbs): a box on a table, a
// sheet on a wall, lie on what was there before them. Whoever asks which of two surfaces is in front asks by this.
[ForceInline]
float touching(float centre, float2 slope) { return mad(abs(slope.x) + abs(slope.y), 0x1p-8, abs(centre) * 0x1p-18); }

// The depth of a card's plane at the centre of pixel p, and the slopes a sample's offset is taken
// with: (z, A, B). a, b, c, d: the plane's record as internal.h's card_depth_plane lays it out (a:
// A1..A4; b: B1..B4; c: the anchor's depth hi and lo, the anchor's bits; d: the sample slopes).
//
// Every layer of a card lies in the card's plane, so each takes its depth from the plane, never from
// its own primitive (whose interpolated depth and screen derivatives round differently from another
// layer's, so that an ulp, not the card's order, would decide which is in front). The depth is the
// compensated sum (TwoSum) of the anchor's hi and lo and the eight products, in a fixed order. Every
// product is exact (a k-bit piece by an integer below 2^(24 - k)), so a fused multiply-add gives the
// bits of a multiply and an add; every value is `precise`, which SPIR-V carries as NoContraction (no
// fusing, no reassociation, which TwoSum needs), and Metal compiles every module in safe math
// (MTLMathModeSafe: in rhi/src/metal/device_mtl.mm for the RHI's modules, in
// render/tier1/src/tile_mtl.mm for the tile library, which tile_pixel_rate.py checks), so the sums
// happen in the order written on both backends. CardDepthGpu (tests/card_depth_gpu_test.cpp) holds
// these bits equal to the CPU's card_centre_depth at every pixel it tries. A sample's depth from the
// sample slopes (sampleDepthAt) adds exact products too: 22-bit slopes by odd eighths.
[ForceInline]
void cardTwoSum(inout float s, inout float e, float t) {
    precise float n = s + t;
    precise float bv = n - s;
    precise float err = (s - (n - bv)) + (t - bv);
    s = n;
    precise float e2 = e + err;
    e = e2;
}

[ForceInline]
float3 cardPlaneDepth(float4 a, float4 b, float4 c, float4 d, int2 p) {
    uint xy = asuint(c.z);
    float dx = float(p.x - int(xy & 0xFFFFu)), dy = float(p.y - int(xy >> 16));
    float s = c.x, e = c.y;
    precise float t0 = a.x * dx; cardTwoSum(s, e, t0);
    precise float u0 = b.x * dy; cardTwoSum(s, e, u0);
    precise float t1 = a.y * dx; cardTwoSum(s, e, t1);
    precise float u1 = b.y * dy; cardTwoSum(s, e, u1);
    precise float t2 = a.z * dx; cardTwoSum(s, e, t2);
    precise float u2 = b.z * dy; cardTwoSum(s, e, u2);
    precise float t3 = a.w * dx; cardTwoSum(s, e, t3);
    precise float u3 = b.w * dy; cardTwoSum(s, e, u3);
    precise float z = s + e;
    return float3(z, d.x, d.y);
}
