#include "tier1_geometry.slang"

// Same root layout as the raster pass. No indirect host fetch of the
// hit count. Every chunk is guarded against its own end and the GPU count.
[shader("compute")]
[numthreads(64, 1, 1)]
void csRelight(uint3 tid : SV_DispatchThreadID) {
    uint hit = gScene.draw + tid.x;
    if (hit >= gScene.doubleSided || hit >= gScene.indices[0] / 11u) return;
    uint b = hit * 11u;
    // Only a complete product reaches a reader. Capture index is also
    // the node index: replay needs neither allocation nor list insertion.
    // Publish the accepted count to the ordinary view's diagnostic header.
    if (hit == 0u) gScene.counter->used.store(8u * (gScene.indices[0] / 11u), MemoryOrder.Relaxed);
    uint tag = gScene.words[b + 4];
    VSOut i = {};
    i.draw = tag >> 16;
    for (uint k = 0; k < 3; ++k) {
        i.world[k] = asfloat(gScene.words[b + 5 + k]);
        i.nrm[k] = asfloat(gScene.words[b + 8 + k]);
    }
    float4 c = shade<kLightsDynamic>(i, (tag & 16u) != 0);
    uint dst = hit * 8u;
    for (uint j = 0; j <= 3; ++j) gBuild.nodes[dst + j] = gScene.words[b + j];
    gBuild.nodes[dst + 4] = i.draw << 16;
    gBuild.nodes[dst + 5] = packHalf2(c.r, c.g);
    gBuild.nodes[dst + 6] = packHalf2(c.b, c.a);
    gBuild.nodes[dst + 7] = tag & 15u;
}
