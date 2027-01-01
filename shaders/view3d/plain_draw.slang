
// ---- A Mac's plain light (cpp/render/view3d/plain.h) ----------------------------------------------------------------
// What each sample keeps is what it shows: the look is taken once for a surface's fragment, and not at every sample when the
// pass ends. Where something see-through may lie over it, its light is there too (fsPlainUnder), for light goes through the look mixed.

// After the step: sun_step.cpp's PlainFrame.
struct PlainFrame { uint look; float exposure, kept; uint pad; };
PlainFrame* plainFrame() { return (PlainFrame*)(gScene.step + 1); }
float ocioTableAt(uint i) { return ((float*)(plainFrame() + 1))[i]; }
float3 srgbDecode(float3 c) { return select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4)); }
#include "views.slang"

// The third number of a layer's colour and its alpha, below 0 where the draw is shown as it is, without a look.
PER_PIXEL uint blueAnd(float4 c, uint draw) { return packHalf2(c.b, c.a) | (displayReferred(draw) ? 0x80000000u : 0u); }

// A fragment's colour as it is shown, display-linear, times what PlainFrame has as `kept`; its light; and whether it has any.
struct PlainColour { float3 shown, light; uint draw; bool lit; };
[ForceInline]
PlainColour plainAt(VSOut i, bool front) {
    const OpaqueOut c = opaque<kLightsDynamic>(i, front);
    PlainColour o;
    o.draw = c.draw, o.lit = c.color.a > 0.5;
    o.light = c.color.rgb, o.shown = c.color.rgb * plainFrame()->kept;
    if (o.lit) o.shown = viewLight(plainFrame()->look, c.color.rgb * plainFrame()->exposure) / max(plainFrame()->exposure, 1.0);
    return o;
}
[shader("fragment")] float4 fsPlain(VSOut i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (culled(i.faces, front)) discard;
    return float4(plainAt(i, front).shown, 1.0);
}
// Of draws whose faces the pass leaves out: without a discard the GPU shades no surface that another one hides.
[shader("fragment")] float4 fsPlainFacing(VSOut i, bool front : SV_IsFrontFace) : SV_Target0 { return float4(plainAt(i, front).shown, 1.0); }
struct PlainCut {
    float4 color : SV_Target0;
    uint cover : SV_Coverage;
};
[shader("fragment")] PlainCut fsPlainCut(VSOut i, bool front : SV_IsFrontFace) {
    PlainCut o;
    o.cover = culled(i.faces, front) ? 0u : coverAt(i.triangle, i.pos);
    if (o.cover == 0u) discard;
    o.color = float4(plainAt(i, front).shown, 1.0);
    return o;
}

// Three numbers of nine bits with one exponent, as RGB9E5 has them.
uint sharedLight(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    const float most = max(c.r, max(c.g, c.b));
    int e = max(-16, int(floor(log2(max(most, 1e-10))))) + 16;
    if (round(most * exp2(float(24 - e))) == 512.0) ++e;
    const uint3 m = uint3(round(c * exp2(float(24 - e))));
    return m.r | m.g << 9 | m.b << 18 | uint(e) << 27;
}
uint shownBytes(float3 c) {
    c = saturate(c);
    const uint3 b = uint3(select(c <= 0.0031308, 12.92 * c, 1.055 * pow(max(c, 1e-6), 1.0 / 2.4) - 0.055) * 255.0 + 0.5);
    return b.r | b.g << 8 | b.b << 16;
}
// A sample's header there: its light, the draw and one over how many layers arrived, what it shows and whether it has light, and the head of the layers
// past the first.
uint4 plainHeader(PlainColour c) { return uint4(sharedLight(c.light), c.draw << 16, shownBytes(c.shown) | (c.lit ? 1u << 24 : 0u), 0u); }
[shader("fragment")] uint4 fsPlainUnder(VSOut i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (culled(i.faces, front)) discard;
    return plainHeader(plainAt(i, front));
}
[shader("fragment")] uint4 fsPlainUnderFacing(VSOut i, bool front : SV_IsFrontFace) : SV_Target0 { return plainHeader(plainAt(i, front)); }
[shader("fragment")] SolidCut fsPlainUnderCut(VSOut i, bool front : SV_IsFrontFace) {
    SolidCut o;
    o.cover = culled(i.faces, front) ? 0u : coverAt(i.triangle, i.pos);
    if (o.cover == 0u) discard;
    o.header = plainHeader(plainAt(i, front));
    return o;
}

// ---- The lamp's map ----

// Whether a thing is in the lamp's way: by itself, and by what the lamp says of it (sun_step.cpp: a bit for each draw; null: it says it of none).
bool inItsWay(VSOut o) {
    return (lookAt(o).meta.y & kCasts) != 0u && (gScene.words == nullptr || (gScene.words[o.draw >> 5] >> (o.draw & 31u) & 1u) != 0u);
}
// The scene as the lamp sees it, which `step` then is; what isn't in its way is nowhere there.
[shader("vertex")]
VSOut vsSun(uint vid : SV_VertexID) {
    VSOut o = vsMesh(vid);
    if (!inItsWay(o)) o.pos = kNowhere;
    return o;
}
// What has holes, and what lets light through: of every three by three texels as many as the share of the light that it stops there.
[shader("fragment")]
void fsSunSheer(VSOut i, bool front : SV_IsFrontFace) {
    if (isCut(chunkAt(i.triangle).looks) && countbits(coverAt(i.triangle, i.pos)) < 2u) discard;
    Look d = lookAt(i);
    wearAt(d, i);
    holdMaterial(d);
    static const uint kOrder[9] = { 0u, 7u, 3u, 6u, 5u, 2u, 4u, 1u, 8u };
    const uint2 at = uint2(i.pos.xy) % 3u;
    if ((d.meta.x & kFlagTranslucent) != 0u && d.base.a * 9.0 <= float(kOrder[at.y * 3u + at.x]) + 0.5) discard;
}

// How far the surfaces reach whose places the processor doesn't know: in `heads` the box round what lamps light and then the one
// round what casts, each its lowest corner and its highest. All words begin at 0, below every number.
uint reachWord(float x) {
    const uint w = asuint(x);
    return (w >> 31) != 0u ? ~w : w | 0x80000000u;
}
void reachTo(uint at, float3 p) {
    [ForceUnroll] for (uint k = 0; k < 6; ++k) {
        const uint w = reachWord(k < 3u ? -p[k] : p[k - 3u]);
        if (gScene.heads[at + k].load() < w) gScene.heads[at + k].max(w);  // nearly all lie within what others found
    }
}
[shader("vertex")]
float4 vsSunReach(uint vid : SV_VertexID) : SV_Position {
    const VSOut o = vsMesh(vid);
    if (all(o.pos == kNowhere)) return kNowhere;
    const Look d = lookAt(o);
    if ((d.meta.x & kFlagDisplay) == 0u && all(isfinite(o.world))) {
        reachTo(0u, o.world);
        if (inItsWay(o)) reachTo(6u, o.world);
    }
    return kNowhere;
}
