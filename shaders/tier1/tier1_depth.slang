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

// The depth of a card's plane at the centre of pixel p, and the slopes a sample's
// offset is taken with: (z, A1 + A2, B1 + B2). a, b, c: the plane as internal.h's card_depth_plane
// lays it out (a: A1..A4; b: B1..B4; c: the anchor's depth hi and lo, the anchor's bits).
//
// Every layer of a card lies in the card's plane, so each takes its depth from the plane, never from
// its own primitive (whose interpolated depth and screen derivatives round differently from another
// layer's, so that an ulp, not the card's order, would decide which is in front). Every product here
// is exact (a k-bit piece by an integer below 2^(24 - k)), so a fused multiply-add gives the bits of
// a multiply and an add; every value is `precise`, which SPIR-V carries as NoContraction (no fusing,
// no reassociation), and Metal compiles every module in safe math (MTLMathModeSafe: in
// rhi/src/metal/device_mtl.mm for the RHI's modules, in render/tier1/src/tile_mtl.mm for the tile
// library, which tile_pixel_rate.py checks), so the sums happen in the order written on both
// backends. CardDepthGpu (tests/card_depth_gpu_test.cpp) holds these bits equal to the CPU's
// card_centre_depth at every pixel it tries. The largest pieces go first, x and y together, so a
// steep card's cancelling terms cancel exactly and the depth keeps about 44 bits of the slope far from
// the anchor. A sample's depth from these slopes (sampleDepthAt) is exact likewise: A1 + A2 and B1 + B2
// hold at most 2k <= 22 significant bits, the offsets are odd eighths.
[ForceInline]
float3 cardPlaneDepth(float4 a, float4 b, float4 c, int2 p) {
    uint xy = asuint(c.z);
    float dx = float(p.x - int(xy & 0xFFFFu)), dy = float(p.y - int(xy >> 16));
    precise float s = a.x * dx + b.x * dy;
    precise float s2 = a.y * dx + b.y * dy;
    s = s + s2;
    precise float s3 = a.z * dx + b.z * dy;
    s = s + s3;
    precise float s4 = a.w * dx + b.w * dy;
    s = s + s4;
    precise float z = s + c.x;
    z = z + c.y;
    precise float sa = a.x + a.y, sb = b.x + b.y;
    return float3(z, sa, sb);
}
