//! targets spirv
// The light from all round of every surface by many rays of its own, for the tests and for pictures to compare with: a
// dispatch asks 64 more of each. Which one it is, is in `edge`; the sums are in `work`, two a surface.
#include "around.slang"
float4 many(uint n, uint2 px, uint k) {  // evenly over four dimensions, set aside anew in each surface
    uint h = px.x * 0x9e3779b1u ^ px.y * 0x85ebca77u ^ k * 0xc2b2ae3du;
    float4 aside;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u, h ^= h >> 15;
        aside[i] = float(h >> 8) / 16777216.0;
    }
    const uint4 step = uint4(0xdb4f0b91u, 0xbbe05633u, 0xa0f2ec75u, 0x89e18285u);  // of the sequence R4
    return frac(aside + float4((step * (n + 1u)) >> 8) / 16777216.0);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csExact(uint3 id : SV_DispatchThreadID) {
    const uint turn = uint(uint64_t(g.edge)), first = turn & 0xffffu, last = turn >> 16;
    if (any(id.xy >= size())) return;
    const int2 p = int2(id.xy);
    const Pixel x = pixelAt(p);
    if (first == last && x.count == 0u) setLight(p, 0.0);
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        float4 a = 0.0, b = 0.0;
        if (first != 0u) a = asfloat(g.work[workAt(p, s.index)]), b = asfloat(g.work[betweenAt(p, s.index)]);
        if (s.lit) {
            Rays o = {};
            const Spot spot = spotOf(id.xy, s);
            const float3x3 axes = framed(s.normal);
            for (uint n = 0; n < 64u; ++n) {
                const float4 u = many(first * 64u + n, id.xy, k);
                SkyPoint one = {};
                const float r = sqrt(u.x), t = 6.28318531 * u.y;
                one.way = float3(r * cos(t), r * sin(t), sqrt(max(1.0 - u.x, 0.0)));
                one.x = u.z - .5, one.y = u.w - .5;
                ask(Ask::Fresh, false, spot, axes, one, o);
            }
            a += float4(o.sum.out, o.sum.free), b += float4(o.sum.asked, 0.0);
        }
        g.work[workAt(p, s.index)] = asuint(a), g.work[betweenAt(p, s.index)] = asuint(b);
        if (first != last) continue;
        const float4 light = s.lit ? float4(openSky(s.normal.z) * saturate(a.xyz / max(b.xyz, 1e-6)), saturate(a.w / max(b.x + b.y + b.z, 1e-6))) : 0.0;
        if (s.index == kFirstSurface) setLight(p, light);
        else g.rest[s.index] = packAround(light);
    }
}
