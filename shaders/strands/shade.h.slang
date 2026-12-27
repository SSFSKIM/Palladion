// The shade that a body of strands throws on what stands round it (shade.slang makes it, shares.slang reads it): for a lamp, what of its light has come through the
// strands at each depth behind them, as seen from the lamp's middle, and as soft as the lamp is wide.
//
// Slices across the light's way, kShadeSide squared each: kShadeIn of them evenly through the body, the first before all of it and the last behind; then
// kShadeOut farther and farther behind, where nothing more stops the light and it only spreads.
#pragma once
#include "lamp.h.slang"

static const uint kShadeSide = 128u, kShadeIn = 48u, kShadeOut = 8u, kShadeDeep = kShadeIn + kShadeOut, kShadeAcross = 8u;
static const uint2 kShade = uint2(kShadeSide * kShadeAcross, kShadeSide * (kShadeDeep / kShadeAcross));  // px, of a body and a lamp
static const uint kShadesDown = 18u;  // below each other in the picture
struct StrandShade {
    float4 x, y, z;       // from the body, by lengths of BodyHead::cell from its corner, to a place in it: across times the depth, from -1 to 1 (`deep`), and the depth
    float4 cells;         // and from its rows' space to there: the corner, and how many such to a unit
    float2 wide[2];       // the lamp's two sides, as those are counted: to the depth 1 where `deep`
    float from, to;       // the depth of the first slice, and of the last that is in the body
    float deep;           // 1: seen from the lamp, whose light spreads; 0: its light is parallel
    uint on;              // whether there is any
};
uint2 shadeTexel(uint2 p, uint slice, uint which) {
    return p + kShadeSide * uint2(slice % kShadeAcross, slice / kShadeAcross) + kShade * uint2(which / kShadesDown, which % kShadesDown);
}
// Of a slice; and which slice, and how far on to the next.
float shadeDepth(StrandShade s, float k) {
    const float last = float(kShadeIn - 1u);
    return k <= last ? lerp(s.from, s.to, k / last) : s.to + 0.5 * (s.to - s.from) * (exp2(0.5 * (k - last)) - 1.0);
}
float shadeSlice(StrandShade s, float depth) {
    const float last = float(kShadeIn - 1u);
    return depth <= s.to ? max((depth - s.from) / (s.to - s.from), 0.0) * last : min(last + 2.0 * log2(1.0 + 2.0 * (depth - s.to) / (s.to - s.from)), float(kShadeDeep - 1u));
}
// How a body of cells is seen from a lamp.
StrandShade shadeOf(StrandsBody* b, BodyOf c, StrandLamp l) {
    StrandShade o = {};
    const float3 middle = 0.5 * (c.least + c.most) / c.per;
    const float r = 0.5 * length((c.most - c.least) / c.per);
    if (!(r > 0.0)) return o;
    const float per = 1.0 / (c.cell * b->scale);  // cells to a unit of the scene
    const float3 at = mapped(b->scene, c.from + middle * c.cell);
    const LampSeen s = lampSeen(l, at);
    o.cells = float4(c.from, 1.0 / c.cell);
    o.on = 1u, o.deep = l.kind == STRAND_RECTANGLE || l.kind == STRAND_BALL ? 1.0 : 0.0;
    const float3 to = normalize(turned3(b->own, s.way));  // to the lamp
    const float3x3 ax = axesOf(-to);
    const float far = s.far * per;
    if (o.deep != 0.0) {
        const float reach = max(far, 1.05 * r), t = r / sqrt(max(reach * reach - r * r, 1e-6)) * 1.15;
        const float3 from = middle + to * far;
        o.x = float4(ax[0], -dot(ax[0], from)) / t, o.y = float4(ax[1], -dot(ax[1], from)) / t, o.z = float4(ax[2], -dot(ax[2], from));
        o.to = far + r, o.from = max(far - r, 0.02 * o.to);
        // `s.x` is half a side over the distance.
        const float3 u = turned3(b->own, s.x) * b->scale * far, v = turned3(b->own, s.y) * b->scale * far;
        o.wide[0] = float2(dot(ax[0], u), dot(ax[1], u)) / t, o.wide[1] = float2(dot(ax[0], v), dot(ax[1], v)) / t;
    } else {
        const float t = 1.15 * r;
        o.x = float4(ax[0], -dot(ax[0], middle)) / t, o.y = float4(ax[1], -dot(ax[1], middle)) / t, o.z = float4(ax[2], -dot(ax[2], middle));
        o.from = -r, o.to = r;
        const float3 u = turned3(b->own, s.x) * b->scale, v = turned3(b->own, s.y) * b->scale;
        o.wide[0] = float2(dot(ax[0], u), dot(ax[1], u)) / t, o.wide[1] = float2(dot(ax[0], v), dot(ax[1], v)) / t;
    }
    return o;
}
// How far aside the light of the lamp's rim crossed the depth `before`, for each of `wide`, of what comes to a place at the depth `at`.
float asideBetween(StrandShade s, float before, float at) { return s.deep != 0.0 ? 1.0 / max(before, 1e-6) - 1.0 / max(at, 1e-6) : at - before; }
// To be read, between slices; `p`: a place in the rows' space.
float shadeAt(StrandShade s, DescriptorHandle<Texture2D<float>> t, DescriptorHandle<SamplerState> smooth, float2 perTexel, uint which, float3 row) {
    const float4 p = float4((row - s.cells.xyz) * s.cells.w, 1.0);
    const float depth = dot(s.z, p);
    if (s.on == 0u || depth <= s.from) return 1.0;
    const float2 at = float2(dot(s.x, p), dot(s.y, p)) / (s.deep != 0.0 ? depth : 1.0);
    if (any(abs(at) >= 1.0)) return 1.0;
    const float side = float(kShadeSide), k = min(shadeSlice(s, depth), float(kShadeDeep) - 1.001);
    const uint low = uint(k);
    const float2 in = clamp((at * 0.5 + 0.5) * side, 0.5, side - 0.5);
    return lerp(t.SampleLevel(smooth, (float2(shadeTexel(0u, low, which)) + in) * perTexel, 0.0), t.SampleLevel(smooth, (float2(shadeTexel(0u, low + 1u, which)) + in) * perTexel, 0.0), k - float(low));
}
