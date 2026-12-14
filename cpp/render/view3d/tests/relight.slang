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
