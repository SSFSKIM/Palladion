#pragma once
#include "palladion/mirrored.slang"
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
    return max(SHADED->step[0].env.rgb + n.x * float3(SHADED->step[0].lightDir[0].w, SHADED->step[0].lightDir[1].w, SHADED->step[0].lightDir[2].w)
                                   + n.y * float3(SHADED->step[0].lightDir[3].w, SHADED->step[0].lightDir[4].w, SHADED->step[0].lightDir[5].w)
                                   + n.z * float3(SHADED->step[0].lightDir[6].w, SHADED->step[0].lightDir[7].w, SHADED->step[0].env.w), 0.0);
}

// The light count a shading entry point is compiled for: NL lights straight-line, or kLightsDynamic
// for the loop over the step's count (band.y). Tier1Pass picks the entry point of the snapshot's
// count, 0 to kLightsSpecialised, and the dynamic one above that (K6.f: the loop cost the build about
// 9 ms of 81 at 8 steps on W-3d, one light). The two forms do the same operations in the same order,
// a skipped light included (!(nl <= 0) is the loop's `continue` test, NaN and all), and a GPU test
// holds them bit-identical for every specialised count.
static const int kLightsDynamic = -1;
static const int kLightsSpecialised = 2;

// One directional light's term added to L. `matte` and `bounces`: matteShare and manyBounces, of the surface.
[ForceInline]
void addLight(inout float3 L, uint k, float3 n, float3 v, float nv, float a, float3 f0, float f90, float3 matte, float3 bounces) {
    float3 l = SHADED->step[0].lightDir[k].xyz;
    float nl = dot(n, l);
    if (!(nl <= 0.0)) {
        float3 h = normalize(v + l);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float3 F = f0 + (f90 - f0) * pow(1.0 - vh, 5.0);
        float3 brdf = bothParts(matteOfLamp(matte), withBounces(F * (ggxD(nh, a) * smithV(nv, nl, a)), bounces));
        L += brdf * SHADED->step[0].lightE[k].rgb * nl;
    }
}

// A SceneReferred surface's radiance, pre-exposed, straight (not times alpha), under NL lights.
[ForceInline]
float3 sceneRadiance<let NL : int>(Look d, float3 world, float3 nIn, bool front) {
    float3 n = normalize(nIn);
    if (front == mirrors(d)) n = -n;  // seen from behind (a mirroring model winds its front faces clockwise)
    float3 v = SHADED->step[0].camPos.w > 0.5 ? normalize(SHADED->step[0].camPos.xyz - world) : SHADED->step[0].camBack.xyz;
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
        for (uint k = 0; k < SHADED->step[0].band.y; ++k) addLight(L, k, n, v, nv, a, f0, f90, matte, bounces);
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
float3 colourEntry(uint first, uint i) { return SHADED->draws[first + (i >> 2)].mvp[i & 3u].rgb; }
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

