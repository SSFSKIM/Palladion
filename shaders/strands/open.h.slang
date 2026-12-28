// How open it is about a body of strands: engine.strands.open's product, and what a view's surfaces take of it (around.slang).
#pragma once
#include "body.slang"

static const uint kOpens = 24u;       // places along each side
static const float kOpenRound = 0.5;  // which reach so many of its box's sides past it
// As `through`, of the strands alone.
float throughStrands(BodyOf b, float3 at, float3 d) {
    const Going way = goingOf(b.per, d);
    const float end = leaves(b, at, way.on);
    float s = 0.0, sum = 0.0;
    [loop] for (uint k = 0; k < 64u && s < end && sum < 12.0; ++k) {
        const uint level = s < 10.0 ? 0u : s < 26.0 ? 1u : 2u;
        const float now = min(float(1u << level), end - s);
        sum += covers(cellAt(b, at + way.on * (s + 0.5 * now), level), d) / way.many * now, s += now;
    }
    return exp(-sum);
}
// What of the light on a surface that faces `n` comes through, by its cosine.
float openTo(float4 open, float3 n) { return saturate(open.x + 0.6667 * dot(open.yzw, n)); }
// The mean of what comes through, and how much more of it by each way; 1 and nothing far off.
float4 opennessAt(uint2* open, float3 least, float3 most, float3 cell) {
    const float3 size = most - least, in = (cell - least) / size;
    const float3 past = max(max(-in, in - 1.0), 0.0) / kOpenRound;
    const float gone = max(past.x, max(past.y, past.z));
    if (gone >= 1.0) return float4(1.0, 0.0, 0.0, 0.0);
    const float3 x = clamp((in + kOpenRound) / (1.0 + 2.0 * kOpenRound) * float(kOpens) - 0.5, 0.0, float(kOpens) - 1.001), low = floor(x), f = x - low;
    const uint3 p = uint3(low);
    float4 sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 8u; ++k) {
        const uint3 o = uint3(k & 1u, k >> 1 & 1u, k >> 2);
        const float3 w = select(o == 1u, f, 1.0 - f);
        const uint3 q = p + o;
        const uint2 v = open[q.x + kOpens * (q.y + kOpens * q.z)];
        sum += float4(unpackHalf2x16ToFloat(v.x), unpackHalf2x16ToFloat(v.y)) * (w.x * w.y * w.z);
    }
    return lerp(sum, float4(1.0, 0.0, 0.0, 0.0), gone * gone);
}
