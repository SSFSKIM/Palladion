// How a kernel reads the light on what is lit (world_layout.h, LIGHT_WORDS): `R` is the run's record, `light` the product of
// engine.world_light, `q` a place among the frame's pixels, (0, 0) the first one's middle, also between them.
#pragma once
#include "../../cpp/render/world2d/include/palladion/render/world2d/world_layout.h"

// Whether it may change by more than evenly across a tile of the frame's pixels from `low` to `high`.
bool lightIsFine(uint* light, uint4* R, float2 low, float2 high) {
    const uint4 run = R[0];
    const int2 a = clamp(int2(floor((low + 0.5f) * 0.125f)) - int2(run.xy), int2(0), int2(run.zw) - 1);
    const int2 b = clamp(int2(floor((high + 0.5f) * 0.125f)) - int2(run.xy), int2(0), int2(run.zw) - 1);
    if ((b.x - a.x + 1) * (b.y - a.y + 1) > 144) return true;  // a long way across: read it
    for (int y = a.y; y <= b.y; ++y)
        for (int x = a.x; x <= b.x; ++x)
            if (light[R[1].x + uint(y) * run.z + uint(x)] != 0u) return true;
    return false;
}
float3 lightCell(uint2 v) { return float3(unpackHalf2(v.x), unpackHalf2(v.y).x); }
float3 lightAt(uint* light, uint4* R, float2 q) {
    const uint4 run = R[0], in = R[1];
    // Past its tiles, where nobody looks, it goes on as at their edge.
    const float2 p = clamp((q + 0.5f) * 0.125f - float2(int2(run.xy)), float2(0.0f), float2(run.zw) - 1.0f / 1024.0f);
    const uint2 tile = uint2(p);
    float2 f = p - float2(tile);
    const uint word = light[in.x + tile.y * run.z + tile.x];
    uint2* cells;
    uint row;
    if (word == 0u) {
        row = run.z + 1u;
        cells = (uint2*)(light + in.y) + tile.y * row + tile.x;
    } else {
        row = 8u >> light[LIGHT_FINE];
        const float2 at = clamp(f * float(row) - 0.5f, float2(0.0f), float2(float(row - 1u)));
        const uint2 low = min(uint2(at + 1.0f / 256.0f), uint2(row - 1u));
        f = max(at - float2(low), float2(0.0f));
        cells = (uint2*)(light + light[LIGHT_CELLS]) + (word - 1u) * row * row + low.y * row + low.x;
        if (all(f < 1.0f / 256.0f)) return lightCell(cells[0]);  // a pixel's own
        // At the last cell there is no next one, and f is 0.
        const float3 a = lightCell(cells[0]), b = f.x > 0.0f ? lightCell(cells[1]) : a;
        if (f.y <= 0.0f) return lerp(a, b, f.x);
        const float3 c = lightCell(cells[row]), d = f.x > 0.0f ? lightCell(cells[row + 1u]) : c;
        return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
    }
    return lerp(lerp(lightCell(cells[0]), lightCell(cells[1]), f.x), lerp(lightCell(cells[row]), lightCell(cells[row + 1u]), f.x), f.y);
}
