// The vertex shader every geometry pass of Tier 1 uses, and the shading of a fragment: included by
// the opaque and build modules, so a draw's clip positions, and with them its per-sample depths, come
// from the same code in both.
#pragma once
#include "tier1_scene.slang"
#include "palladion/mirrored.slang"

float4 mulCols(float4 c[4], float3 p, float w) { return c[0] * p.x + c[1] * p.y + c[2] * p.z + c[3] * w; }

struct VSIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
};
#ifdef VIEW_PLAIN
#define WHERE_COVERED centroid  // its colour is every sample's: past the edge of a round thing it would be of a place turned out of the light
#else
#define WHERE_COVERED
#endif
struct VSOut {
    float4 pos : SV_Position;
    float4 clip : CLIPPOS;  // the clip position as an ordinary varying: the depth plane's source (msaa.slang)
    WHERE_COVERED float3 world : WORLDPOS;
    WHERE_COVERED float3 nrm : NORMAL;
    WHERE_COVERED float value : VALUEAT;  // of a surface coloured by value, its place from 0 to 1 between the ends of its colours
    nointerpolation uint draw : DRAWIDX;
};

// One instance per draw, firstInstance = the draw's index (raw instance index, rhi.h).
[shader("vertex")]
VSOut vsMesh(VSIn i, uint draw : SV_VulkanInstanceID) {
    DrawRec d = gScene.draws[draw];
    VSOut o;
    o.pos = mulCols(d.mvp, i.pos, 1.0);
    o.clip = o.pos;
    o.world = mulCols(d.model, i.pos, 1.0).xyz;
    o.nrm = (d.normal[0] * i.nrm.x + d.normal[1] * i.nrm.y + d.normal[2] * i.nrm.z).xyz;
    o.value = d.look.meta.w == 0u ? 0.0 : dot(d.look.base.rgb, i.pos) + d.look.params.y;  // before the model, which may flatten it
    o.draw = draw;
    return o;
}

// ---- shading (palladion/render/tier1/tier1.h states the model) ---------------------------------

// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
float ggxD(float nh, float a) {
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (kPi * d * d);
}
// Height-correlated Smith visibility, 1 / (4 nl nv) folded in.
[ForceInline]
float smithV(float nv, float nl, float a) {
    float a2 = a * a;
    float gv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-7);
}

// The light from all round at a surface of this normal, with nothing in its way.
[ForceInline]
float3 openLight(float3 n) {
    return max(gScene.step.env.rgb + n.x * float3(gScene.step.lightDir[0].w, gScene.step.lightDir[1].w, gScene.step.lightDir[2].w)
                                   + n.y * float3(gScene.step.lightDir[3].w, gScene.step.lightDir[4].w, gScene.step.lightDir[5].w)
                                   + n.z * float3(gScene.step.lightDir[6].w, gScene.step.lightDir[7].w, gScene.step.env.w), 0.0);
}

// The light count a shading entry point is compiled for: NL lights straight-line, or kLightsDynamic
// for the loop over the step's count (band.y). Tier1Pass picks the entry point of the snapshot's
// count, 0 to kLightsSpecialised, and the dynamic one above that (K6.f: the loop cost the build about
// 9 ms of 81 at 8 steps on W-3d, one light). The two forms do the same operations in the same order,
// a skipped light included (!(nl <= 0) is the loop's `continue` test, NaN and all), and a GPU test
// holds them bit-identical for every specialised count.
static const int kLightsDynamic = -1;
static const int kLightsSpecialised = 2;

#ifdef VIEW_PLAIN
#include "sun_arrives.slang"  // how much of a lamp arrives there, by its map
#endif
// One directional light's term added to L. `matte` and `bounces`: matteShare and manyBounces, of the surface.
[ForceInline]
void addLight(inout float3 L, uint k, float3 n, float3 v, float nv, float a, float3 f0, float f90, float3 matte, float3 bounces) {
    float3 l = gScene.step.lightDir[k].xyz;
    float nl = dot(n, l);
    if (!(nl <= 0.0)) {
        float3 h = normalize(v + l);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float3 F = f0 + (f90 - f0) * pow(1.0 - vh, 5.0);
        float3 brdf = bothParts(matteOfLamp(matte), withBounces(F * (ggxD(nh, a) * smithV(nv, nl, a)), bounces));
#ifdef VIEW_PLAIN
        brdf *= lampArrives(k, n);
#endif
        L += brdf * gScene.step.lightE[k].rgb * nl;
    }
}

// A SceneReferred surface's radiance, pre-exposed, straight (not times alpha), under NL lights.
[ForceInline]
float3 sceneRadiance<let NL : int>(Look d, float3 world, float3 nIn, bool front) {
#ifdef VIEW_PLAIN
    litAt = world;
#endif
    float3 n = normalize(nIn);
    if (front == mirrors(d)) n = -n;  // seen from behind (a mirroring model winds its front faces clockwise)
    float3 v = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
    float metal = d.params.x;
    float r = d.emission.w;
    float a = max(r * r, 0.002);
    float3 cDiff = d.base.rgb * (1.0 - metal);
    float3 f0 = mirroredStraight(d.base.rgb, metal, specularOf(d));
    float f90 = mirroredEdge(metal, specularOf(d));
    float nv = viewCosine(n, v);
    MirrorShares shares = mirrorShares(nv, a);
    float3 once = mirroredOnce(shares, f0, f90), bounces = manyBounces(shares, f0);
    float3 matte = matteShare(cDiff, once);
    float3 L = d.emission.rgb + openLight(n) * (1.0 - d.params.z) * bothParts(matte, withBounces(once, bounces));
    if (NL == kLightsDynamic) {
        for (uint k = 0; k < gScene.step.band.y; ++k) addLight(L, k, n, v, nv, a, f0, f90, matte, bounces);
    } else {
        [ForceUnroll] for (int k = 0; k < NL; ++k) addLight(L, uint(k), n, v, nv, a, f0, f90, matte, bounces);
    }
    return L;
}

// A surface's own colour at a point: base.rgb, or the colour its value has (scene::ValueColor). The value's `place` is
// linear in the position, so what the vertices give is exact at every fragment between them; the colours are kColours
// even places of a list, four to a record from meta.w on, in linear light.
static const uint kColours = 256u;
[ForceInline]
float3 colourEntry(uint first, uint i) { return gScene.draws[first + (i >> 2)].mvp[i & 3u].rgb; }
[ForceInline]
float3 surfaceColour(Look d, float place) {
    if (d.meta.w == 0u) return d.base.rgb;
    float at = saturate(place) * float(kColours - 1u);
    uint i = min(uint(at), kColours - 2u);
    return lerp(colourEntry(d.meta.w, i), colourEntry(d.meta.w, i + 1u), at - float(i));
}

// A material's finished numbers at a point, once every image is multiplied in: what a tween or a formula carries past its
// range is held there. Every path that shades a surface asks this before it reads them. But the colour of a lit surface
// may be stated past its range: an author who works out a room's light draws it as colours of 60 under a faint sun, and one
// who wants a teal richer than the screen's own gives it less red than none. Its matte part is as stated, and only the part
// that it mirrors is held (mirroredStraight).
[ForceInline]
void holdMaterial(inout Look d) {
    if ((d.meta.x & (kFlagDisplay | kFlagGlass)) == kFlagDisplay) d.base.rgb = saturate(d.base.rgb);
    d.base.a = saturate(d.base.a);
    d.params.x = saturate(d.params.x), d.params.w = max(d.params.w, -1.0);
    d.emission = float4(max(d.emission.rgb, 0.0), saturate(d.emission.w));
}

// A fragment's premultiplied colour: display-linear for DisplayReferred, else pre-exposed radiance.
[ForceInline]
float4 shade<let NL : int>(VSOut i, bool front) {
    Look d = lookOf(i.draw);
    d.base.rgb = surfaceColour(d, i.value);
    holdMaterial(d);
    float alpha = d.base.a;
    if ((d.meta.x & kFlagDisplay) != 0) return float4(d.base.rgb * alpha, alpha);
    return float4(sceneRadiance<NL>(d, i.world, i.nrm, front) * alpha, alpha);
}

