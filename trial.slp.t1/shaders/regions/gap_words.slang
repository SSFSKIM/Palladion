#pragma once
// What a pixel shows beside the picture of its mean light: the mean of its places' pictures, less that. A view that has looked at its
// pixels' places already (view3d/edges_pick.slang) keeps it, and whoever shows such a pixel as it stands takes it, looks once, and
// asks no place. It lies in the last halves of the samples' records, where a C is never below 0: how much in the first three, and which of
// them are below 0 in the fourth, behind a mark. It is of the frame's own look, and of all of the pixel: it is nothing to another look
// (loop/finish_light.slang), or under a drawing that ends in the pixel.
static const uint kGapMark = 0xc800u;
uint4 gapWords(float3 gap) {
    const uint3 much = uint3(packHalf2(abs(gap.x), 0.0), packHalf2(abs(gap.y), 0.0), packHalf2(abs(gap.z), 0.0)), below = uint3(gap < 0.0);
    return uint4(0x8000u | much, kGapMark | below.x | below.y << 1u | below.z << 2u) << 16u;
}
bool gapOf(uint4* samples, out float3 gap) {
    const uint4 w = uint4(samples[0].w, samples[1].w, samples[2].w, samples[3].w) >> 16u;
    gap = float3(unpackHalf2(w.x & 0x7fffu).x, unpackHalf2(w.y & 0x7fffu).x, unpackHalf2(w.z & 0x7fffu).x);
    gap = select((w.w >> uint3(0u, 1u, 2u) & 1u) != 0u, -gap, gap);
    return (w.w & ~7u) == kGapMark;
}
