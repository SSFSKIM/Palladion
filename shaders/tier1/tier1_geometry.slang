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

// A SceneReferred surface's radiance, pre-exposed, straight (not times alpha).
[ForceInline]
float3 sceneRadiance(DrawRec d, float3 world, float3 nIn, bool front) {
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
    [ForceUnroll] for (uint k = 0; k < 1u; ++k) {  // K6.d L1 (measurement only): the light count fixed at W-3d's one light
        float3 l = gScene.step.lightDir[k].xyz;
        float nl = dot(n, l);
        if (nl <= 0.0) continue;
        float3 h = normalize(v + l);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float3 F = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
        float3 brdf = (1.0 - F) * cDiff / kPi + F * (ggxD(nh, a) * smithV(nv, nl, a));
        L += brdf * gScene.step.lightE[k].rgb * nl;
    }
    return L;
}

// A fragment's premultiplied colour: display-linear for DisplayReferred, else pre-exposed radiance.
[ForceInline]
float4 shade(VSOut i, bool front) {
    DrawRec d = gScene.draws[i.draw];
    float alpha = d.base.a;
    if ((d.meta.x & kFlagDisplay) != 0) return float4(d.base.rgb * alpha, alpha);
    return float4(sceneRadiance(d, i.world, i.nrm, front) * alpha, alpha);
}

