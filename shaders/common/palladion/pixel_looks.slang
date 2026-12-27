// A pixel's looks (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "A pixel's looks"): each a place in the pixel, from its
// corner, a place on the lens, of a disc of radius 1, and a moment of the shutter, from 0 to 1. The same for every pixel.
// Their numbers are in the frame's table (cpp/render/world2d/src/pixel_looks.h): a compiler keeps a table of a shader's own
// in each lane's memory, five kilobytes of it here.
#pragma once
struct PixelLook {
    float2 pixel, lens;
    float moment;
    __init(float* numbers, uint l) {
        float* at = numbers + 5u * l;
        pixel = float2(at[0], at[1]), lens = float2(at[2], at[3]), moment = at[4];
    }
};
static const uint kLooks = 64u;
