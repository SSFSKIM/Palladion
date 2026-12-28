// The shade that a body of strands throws on what stands round it (shade.slang makes it, shares.slang reads it): for a lamp, what of its light has come through the
// strands at each depth among them and behind, as seen from the lamp's middle, and as soft as the lamp is wide.
//
// Slices across the light's way, kShadeSide squared each and as wide each way as the body is there: kShadeIn of them evenly through the body, the first before all of it and the last behind; then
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
    const float3 middle = 0.5 * (c.least + c.most) / c.per, side = 0.5 * (c.most - c.least + 1.0) / c.per;
    const float r = length(side);
    if (any(c.most <= c.least)) return o;
    const float per = 1.0 / (c.cell * b->scale);  // cells to a unit of the scene
    const float3 at = mapped(b->scene, c.from + middle * c.cell);
    const LampSeen s = lampSeen(l, at);
    o.cells = float4(c.from, 1.0 / c.cell);
    o.on = 1u, o.deep = l.kind == STRAND_RECTANGLE || l.kind == STRAND_BALL ? 1.0 : 0.0;
    const float3 to = normalize(turned3(b->own, s.way));  // to the lamp
    const float3x3 ax = axesOf(-to);
    const float far = s.far * per, deep = dot(abs(ax[2]), side), out = o.deep != 0.0 ? far : 1.0;
    // `s.x` is half a side of the lamp over the distance.
    const float3 u = turned3(b->own, s.x) * b->scale * out, v = turned3(b->own, s.y) * b->scale * out;
    const float2 lampU = float2(dot(ax[0], u), dot(ax[1], u)), lampV = float2(dot(ax[0], v), dot(ax[1], v));
    // Across, the slices hold the body, and its shade as far as a width of the body behind it; where that is a lot wider, light is so soft that few px will do.
    float2 t;
    float3 from = middle;
    if (o.deep != 0.0) {
        o.to = far + deep, o.from = max(far - deep, 0.02 * o.to), from += to * far;
        t = 0.0;
        [ForceUnroll] for (uint k = 0; k < 8u; ++k) {
            const float3 p = mul(ax, side * float3((k & 1u) != 0u ? 1.0 : -1.0, (k & 2u) != 0u ? 1.0 : -1.0, (k & 4u) != 0u ? 1.0 : -1.0));
            t = max(t, abs(p.xy) / max(far + p.z, o.from));
        }
        t = min(1.05 * t + (abs(lampU) + abs(lampV)) * (r / (o.to * (o.to + r))), 4.0);
    } else {
        o.to = deep, o.from = -deep;
        t = 1.05 * float2(dot(abs(ax[0]), side), dot(abs(ax[1]), side)) + (abs(lampU) + abs(lampV)) * r;
    }
    o.x = float4(ax[0], -dot(ax[0], from)) / t.x, o.y = float4(ax[1], -dot(ax[1], from)) / t.y, o.z = float4(ax[2], -dot(ax[2], from));
    o.wide[0] = lampU / t, o.wide[1] = lampV / t;
    return o;
}
// How far aside the light of the lamp's rim crossed the depth `before`, for each of `wide`, of what comes to a place at the depth `at`.
float asideBetween(StrandShade s, float before, float at) { return s.deep != 0.0 ? 1.0 / max(before, 1e-6) - 1.0 / max(at, 1e-6) : at - before; }
// Whether a place lies past what the lamp's picture shows: beside it or behind a lamp that stands among the strands or close over them, which looks one way.
bool pastShade(StrandShade s, float3 row) {
    const float4 p = float4((row - s.cells.xyz) * s.cells.w, 1.0);
    const float depth = dot(s.z, p);
    return s.on != 0u && s.deep != 0.0 && (depth <= s.from || any(abs(float2(dot(s.x, p), dot(s.y, p))) >= depth));
}
// To be read, between slices, at a place in the rows' space: after the strands before it, and after what is solid under them too.
float2 shadesAt(StrandShade s, DescriptorHandle<Texture2D<float2>> t, DescriptorHandle<SamplerState> smooth, float2 perTexel, uint which, float3 row) {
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
float shadeAt(StrandShade s, DescriptorHandle<Texture2D<float2>> t, DescriptorHandle<SamplerState> smooth, float2 perTexel, uint which, float3 row) { return shadesAt(s, t, smooth, perTexel, which, row).x; }
