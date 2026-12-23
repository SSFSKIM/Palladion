// The vertex shader every geometry pass of Tier 1 uses, and the shading of a fragment: included by
// the opaque and build modules, so a draw's clip positions, and with them its per-sample depths, come
// from the same code in both.
#pragma once
#include "tier1_scene.slang"

float4 mulCols(float4 c[4], float3 p, float w) { return c[0] * p.x + c[1] * p.y + c[2] * p.z + c[3] * w; }

struct VSIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
};
struct VSOut {
    float4 pos : SV_Position;
    float4 clip : CLIPPOS;  // the clip position as an ordinary varying: the depth plane's source (msaa.slang)
    float3 world : WORLDPOS;
    float3 nrm : NORMAL;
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
    o.draw = draw;
    return o;
}

#if PQ_LIGHT
#include "lamps.slang"
#include "lobe_cells.slang"
#endif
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

// The light count a shading entry point is compiled for: NL lights straight-line, or kLightsDynamic
// for the loop over the step's count (band.y). Tier1Pass picks the entry point of the snapshot's
// count, 0 to kLightsSpecialised, and the dynamic one above that (K6.f: the loop cost the build about
// 9 ms of 81 at 8 steps on W-3d, one light). The two forms do the same operations in the same order,
// a skipped light included (!(nl <= 0) is the loop's `continue` test, NaN and all), and a GPU test
// holds them bit-identical for every specialised count.
static const int kLightsDynamic = -1;
static const int kLightsSpecialised = 2;

// One directional light's term added to L.
[ForceInline]
void addLight(inout float3 L, uint k, float3 n, float3 v, float nv, float a, float3 f0, float3 cDiff) {
    float3 l = gScene.step.lightDir[k].xyz;
    float nl = dot(n, l);
    if (!(nl <= 0.0)) {
        float3 h = normalize(v + l);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float3 F = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
        float3 brdf = (1.0 - F) * cDiff / kPi + F * (ggxD(nh, a) * smithV(nv, nl, a));
        L += brdf * gScene.step.lightE[k].rgb * nl;
    }
}

#if PQ_LIGHT
struct LobeHere : ILobeTable { uint4 cell(uint i) { return kLobeCellsHere[i]; } };
[ForceInline]
float3 litRadiance(DrawRec d, float3 world, float3 nIn, bool front, Footprint f) {
    float3 n = normalize(nIn);
    if (front == (d.meta.y != 0u)) n = -n;
    float3 v = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, world, n, v);
    s.width = widthInPixel(s.width, f);
    const Lobe lobe = lobeOf(s, LobeHere());
    const float z = float(gScene.step.band.w);  // zero, which the compiler does not know
    float3 L = s.emitted;
    Lamp sun; sun.at = gScene.step.lightDir[0].xyz; sun.kind = 1u; sun.x = float3(z); sun.size = 0.00465 + z; sun.y = float3(z); sun.flags = 0u;
    sun.light = gScene.step.lightE[0].rgb; sun.unused = 0.0;
    Lamp sky = sun; sky.kind = 3u; sky.x = float3(0.2, 0.22, 0.25) + z; sky.y = float3(0.1, 0.08, 0.07) + z; sky.light = float3(0.1, 0.2, 0.4) + z;
    Lamp even = sun; even.kind = 4u; even.light = gScene.step.env.rgb;
    L += lampLight<1u << kLampSun>(s, lobe, sun).total() * (1.0 - z);
    L += lampLight<1u << kLampSky>(s, lobe, sky).total() * (1.0 - z);
    L += lampLight<1u << kLampEven>(s, lobe, even).total();
    return L * manyBounces(s, lobe);
}
#endif

// A SceneReferred surface's radiance, pre-exposed, straight (not times alpha), under NL lights.
[ForceInline]
float3 sceneRadiance<let NL : int>(DrawRec d, float3 world, float3 nIn, bool front) {
    float3 n = normalize(nIn);
    if (front == (d.meta.y != 0u)) n = -n;  // seen from behind (a mirroring model winds its front faces clockwise)
    float3 v = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
    float metal = d.params.x;
    float r = d.emission.w;
    float a = max(r * r, 0.002);
    float3 cDiff = d.base.rgb * (1.0 - metal);
    float3 f0 = lerp(float3(0.04), d.base.rgb, metal);
    float nv = max(dot(n, v), 1e-4);
    float3 L = d.emission.rgb + gScene.step.env.rgb * (cDiff * (1.0 - f0) + f0);
    if (NL == kLightsDynamic) {
        for (uint k = 0; k < gScene.step.band.y; ++k) addLight(L, k, n, v, nv, a, f0, cDiff);
    } else {
        [ForceUnroll] for (int k = 0; k < NL; ++k) addLight(L, uint(k), n, v, nv, a, f0, cDiff);
    }
    return L;
}

// A fragment's premultiplied colour: display-linear for DisplayReferred, else pre-exposed radiance.
[ForceInline]
float4 shade<let NL : int>(VSOut i, bool front) {
    DrawRec d = gScene.draws[i.draw];
    float alpha = d.base.a;
    if ((d.meta.x & kFlagDisplay) != 0) return float4(d.base.rgb * alpha, alpha);
#if PQ_LIGHT
    const Footprint f = { ddx(i.world), ddy(i.world), ddx(normalize(i.nrm)), ddy(normalize(i.nrm)) };
    return float4(litRadiance(d, i.world, i.nrm, front, f) * alpha, alpha);
#else
    return float4(sceneRadiance<NL>(d, i.world, i.nrm, front) * alpha, alpha);
#endif
}

