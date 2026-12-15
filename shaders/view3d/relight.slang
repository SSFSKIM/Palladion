#include "tier1_geometry.slang"

// Same root layout as the raster pass. No indirect host fetch of the
// hit count. Every chunk is guarded against its own end and the GPU count.
[shader("compute")]
[numthreads(64, 1, 1)]
void csRelight(uint3 tid : SV_DispatchThreadID) {
#ifdef VIEW_FACTORS
    const uint stride = 9u;
#else
    const uint stride = 11u;
#endif
    uint hit = gScene.draw + tid.x;
    if (hit >= gScene.doubleSided || hit >= gScene.indices[0] / stride) return;
    if (hit >= gScene.counter->capacity / 2u) return;
    uint b = hit * stride;
    // Only a complete product reaches a reader. Capture index is also
    // the node index: replay needs neither allocation nor list insertion.
    // Publish the accepted count to the ordinary view's diagnostic header.
    if (hit == 0u) gScene.counter->used.store(2u * (gScene.indices[0] / stride), MemoryOrder.Relaxed);
    uint tag = gScene.words[b + 4];
#ifdef VIEW_FACTORS
    DrawRec d = gScene.draws[tag >> 16];
    float3 rgb = d.base.rgb;
    if ((d.meta.x & kFlagDisplay) == 0u) {
        float4 f;
        for (uint k = 0; k < 4; ++k) f[k] = asfloat(gScene.words[b + 5 + k]);
        // sceneRadiance<0> uses only environment, emission and material.
        rgb = sceneRadiance<0>(d, float3(0), float3(0, 0, 1), true);
        // Reassociation can change which packed colour wins a tie.
        if (!(f.w <= 0.0)) rgb += f.xyz * gScene.step.lightE[0].rgb * f.w;
    }
    float4 c = float4(rgb * d.base.a, d.base.a);
#else
    VSOut i = {};
    i.draw = tag >> 16;
    for (uint k = 0; k < 3; ++k) {
        i.world[k] = asfloat(gScene.words[b + 5 + k]);
        i.nrm[k] = asfloat(gScene.words[b + 8 + k]);
    }
    float4 c = shade<kLightsDynamic>(i, (tag & 16u) != 0);
#endif
    gBuild.nodes[2u * hit] = packHalf2(c.r, c.g);
    gBuild.nodes[2u * hit + 1u] = packHalf2(c.b, c.a);
}
