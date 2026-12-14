// CPU-only entry for the relighting experiment. Exercise the actual Tier 1 BRDF.
#include "tier1_geometry.slang"
#include "tier1_list.slang"

struct Hit {
    float3 world;
    float3 normal;
    uint face;  // draw << 1 | front
};
StructuredBuffer<Hit> hits;
RWStructuredBuffer<float4> colours;

[shader("compute")]
[numthreads(1, 1, 1)]
void relight(uint3 tid : SV_DispatchThreadID) {
    Hit hit = hits[tid.x];
    VSOut i = {};
    i.world = hit.world;
    i.nrm = hit.normal;
    i.draw = hit.face >> 1;
    colours[tid.x] = shade<kLightsDynamic>(i, (hit.face & 1) != 0);
}

// Front to back, stopped at the opaque surface. A high bit marks another
// contender at the previous depth and draw: only fresh half colours can
// decide the winner (tier1_list.inFront). A tie between draws is geometric.
StructuredBuffer<uint> offsets;
StructuredBuffer<uint> refs;
RWStructuredBuffer<uint4> samples;

[shader("compute")]
[numthreads(1, 1, 1)]
void composite(uint3 tid : SV_DispatchThreadID) {
    Acc a = emptyAcc();
    uint od = 0;
    float3 opaque = float3(0);
    uint j = offsets[tid.x];
    uint end = offsets[tid.x + 1];
    while (j < end) {
        Frag best = {};
        uint draw = hits[refs[j]].face >> 1;
        if ((gScene.draws[draw].meta.x & kFlagTranslucent) == 0) {
            od = draw + 1;
            opaque = roundHalf3(colours[refs[j]].rgb);
            break;
        }
        bool first = true;
        do {
            float4 c = colours[refs[j++] & 0x7fffffffu];
            Frag f = { 0, draw << 16, packHalf2(c.r, c.g), packHalf2(c.b, c.a) };
            if (first || inFront(f, best)) best = f;
            first = false;
        } while (j < end && (refs[j] & 0x80000000u) != 0);
        under(a, best);
    }
    samples[tid.x] = endStack(a, od, opaque, true, gScene.step.background.rgb);
}


// Store the input to the last two multiplies of addLight, not their
// product. Depends on view, geometry, material and direction but not E.
[shader("compute")]
[numthreads(1, 1, 1)]
void directional(uint3 tid : SV_DispatchThreadID) {
    Hit hit = hits[tid.x];
    DrawRec d = gScene.draws[hit.face >> 1];
    float3 n = normalize(hit.normal);
    if (((hit.face & 1) != 0) == (d.meta.y != 0u)) n = -n;
    float3 l = gScene.step.lightDir[0].xyz;
    float nl = dot(n, l);
    float4 factor = float4(0);
    if (!(nl <= 0.0)) {
        float3 v = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - hit.world) : gScene.step.camBack.xyz;
        float nv = max(dot(n, v), 1e-4);
        float3 h = normalize(v + l);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float a = max(d.emission.w * d.emission.w, 0.002);
        float3 cDiff = d.base.rgb * (1.0 - d.params.x);
        float3 f0 = lerp(float3(0.04), d.base.rgb, d.params.x);
        float3 F = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
        float3 brdf = (1.0 - F) * cDiff / kPi + F * (ggxD(nh, a) * smithV(nv, nl, a));
        factor = float4(brdf, nl);
    }
    colours[tid.x] = factor;
}

// Uniform material in this fixture, no varied textures. One value per draw.
[shader("compute")]
[numthreads(1, 1, 1)]
void ambientDraw(uint3 tid : SV_DispatchThreadID) {
    DrawRec d = gScene.draws[tid.x];
    float3 cDiff = d.base.rgb * (1.0 - d.params.x);
    float3 f0 = lerp(float3(0.04), d.base.rgb, d.params.x);
    float3 L = d.emission.rgb + gScene.step.env.rgb * (cDiff * (1.0 - f0) + f0);
    colours[tid.x] = float4(L, d.base.a);
}
