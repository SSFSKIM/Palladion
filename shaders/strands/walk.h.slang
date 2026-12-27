// Ways through a body's cells (strands.h.slang), in units of a cell, from the cube's corner.
#pragma once
#include "strands.h.slang"

struct Cells { DescriptorHandle<Texture2D<float4>> t; DescriptorHandle<SamplerState> s; };
static const float2 kCellTexel = 1.0 / float2(kVolume.x, kCellVolumes * kVolumeWithLevels);
struct Cell {
    float4 xx;  // the strands by way, and what is solid
    float3 xy;
    float all;
};
Cell cellAt(Cells c, float3 at, uint level) {
    const float3 in = at / float(1u << level);
    Cell o;
    o.xx = volumeAt(c.t, c.s, kCellTexel, in, CELLS_ALONG, level, true), o.xy = volumeAt(c.t, c.s, kCellTexel, in, CELLS_ACROSS, level, true).xyz;
    o.all = o.xx.x + o.xx.y + o.xx.z;
    return o;
}
// The sum over the strands there of (a . t)(b . t).
float form(Cell c, float3 a, float3 b) {
    return c.xx.x * a.x * b.x + c.xx.y * a.y * b.y + c.xx.z * a.z * b.z + c.xy.x * (a.x * b.y + a.y * b.x) + c.xy.y * (a.x * b.z + a.z * b.x) + c.xy.z * (a.y * b.z + a.z * b.y);
}
// How much of a cell's face they cover along a way, before they hide one another.
float covers(Cell c, float3 way) { return sqrt(max(c.all * (c.all - form(c, way, way)), 0.0)); }
// How far till it leaves the cube.
float leaves(float3 at, float3 d) {
    const float3 i = 1.0 / select(abs(d) < 1e-9, 1e-9, d), a = -at * i, b = (float(kGrid) - at) * i, m = max(a, b);
    return min(m.x, min(m.y, m.z));
}
// What of light along `d` gets to `at` from beyond `from`: by steps of a cell, then by longer ones over coarser cells.
float through(Cells c, float3 at, float3 d, float from, float far) {
    const float end = min(far, leaves(at, d));
    float x = from, step = 1.0, sum = 0.0;
    [loop] for (uint k = 0; k < 40u && x < end && sum < 9.0; ++k) {
        const float now = min(step, end - x);
        const Cell y = cellAt(c, at + d * (x + 0.5 * now), step < 1.5 ? 0u : step < 3.0 ? 1u : 2u);
        sum += (covers(y, d) + y.xx.w) * now;
        x += now, step = min(max(1.0, 0.12 * x), 6.0);
    }
    return exp(-sum);
}
// The strands' main way in a cell, by turns from a guess; and which part of them lies along it.
float3 mainWay(Cell c, float3 t, uint n, out float along) {
    along = 1.0;
    if (c.all <= 1e-6) return t;
    [loop] for (uint k = 0; k < n; ++k) {
        t = float3(c.xx.x * t.x + c.xy.x * t.y + c.xy.y * t.z, c.xy.x * t.x + c.xx.y * t.y + c.xy.z * t.z, c.xy.y * t.x + c.xy.z * t.y + c.xx.z * t.z);
        const float s = dot(t, t);
        if (s < 1e-30) return float3(0, 0, 1);
        t *= rsqrt(s);
    }
    along = clamp(form(c, t, t) / c.all, 0.3333, 1.0);
    return t;
}
