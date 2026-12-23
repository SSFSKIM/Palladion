// What a word of numbers.slang shows at its pixel: a card's fragment as its raster kept it, or a triangle's, whose depth,
// slopes and colour are made here, at the pixel's middle.
#pragma once
#include "numbers.slang"
struct Seen {
    float z;
    float2 slope;
    uint id, rg, ba;  // as Frag's
    uint mask;
};
uint* seenPool() { return gRes.nodes + numberWords(gScene.step[0].size.xy); }
uint seenNear(int2 p, uint k) { return gRes.nodes[numberPlace(uint2(p), gScene.step[0].size.x, k)]; }
Seen seenAt(uint word, int2 p) {
    Seen o;
    o.mask = word >> kNumberBits;
    const uint number = word & ((1u << kNumberBits) - 1u);
    if (o.mask == 0u) {
        uint* w = seenPool() + 2u * number;
        o.z = asfloat(w[1]), o.slope = float2(asfloat(w[2]), asfloat(w[3])), o.id = w[4], o.rg = w[5], o.ba = w[6], o.mask = w[7];
        return o;
    }
    const Chunk chunk = chunkOf(SHADED, number);
    DrawRec d = SHADED->draws[chunk.draw];
#ifdef PQ_NOFETCH
    o.z = float(number & 1023u) * 1e-6 + 0.1, o.slope = float2(1e-7, 1e-7), o.id = chunk.draw << 16;
    o.rg = packHalf2(d.base.r * d.base.a, d.base.g * d.base.a), o.ba = packHalf2(d.base.b * d.base.a, d.base.a);
    return o;
#endif
    const Corners t = cornersOf(number, chunk, d);
    const float3 w = t.shares(float2(p) + 0.5), at = t.point(w);
    const float4 row = float4(d.mvp[0].z, d.mvp[1].z, d.mvp[2].z, d.mvp[3].z);
    const float3 deep = float3(dot(row, float4(t.pa, 1.0)), dot(row, float4(t.pb, 1.0)), dot(row, float4(t.pc, 1.0)));
    const float ahead = dot(float4(d.mvp[0].w, d.mvp[1].w, d.mvp[2].w, d.mvp[3].w), float4(at, 1.0));
    o.z = dot(w, deep) / ahead;
    // The depth is linear over the picture: its slopes from the corners' crossed positions, whose sum at any place is one number.
    const float3 g = t.bc * deep.x + t.ca * deep.y + t.ab * deep.z;
    const float3 one = t.bc * clipOf(d, t.pa).z + t.ca * clipOf(d, t.pb).z + t.ab * clipOf(d, t.pc).z;
    o.slope = g.xy * float2(2.0, -2.0) / (float2(SHADED->step[0].size.xy) * one.z);
    o.id = chunk.draw << 16;
    const float alpha = d.base.a;
    d.base.rgb = surfaceColour(d, d.meta.w == 0u ? 0.0 : dot(d.base.rgb, at) + d.params.y);
    float3 c = d.base.rgb;
#ifndef PQ_FLAT
    if ((d.meta.x & kFlagDisplay) == 0u) c = sceneRadiance<kLightsDynamic>(d, worldPoint(d, at), worldNormal(d, t.normal(w)), t.front);
#endif
    o.rg = packHalf2(c.r * alpha, c.g * alpha), o.ba = packHalf2(c.b * alpha, alpha);
    return o;
}
