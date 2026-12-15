#define VIEW_COUNT_LINKS
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

// Same root layout as the raster pass. No indirect host fetch of the
// hit count. Every chunk is guarded against its own end and the GPU count.
[shader("compute")]
[numthreads(64, 1, 1)]
void csRelight(uint3 tid : SV_DispatchThreadID) {
    uint hit = gScene.draw + tid.x;
    if (hit >= gScene.doubleSided || hit >= gScene.indices[0] / 11u) return;
    uint b = hit * 11u;
    uint pixel = gScene.words[b];
    uint tag = gScene.words[b + 4];
    VSOut i = {};
    i.draw = tag >> 16;
    for (uint k = 0; k < 3; ++k) {
        i.world[k] = asfloat(gScene.words[b + 5 + k]);
        i.nrm[k] = asfloat(gScene.words[b + 8 + k]);
    }
    float4 c = shade<kLightsDynamic>(i, (tag & 16u) != 0);
    uint idx = takeNode();
    if (idx == 0) return;
    uint dst = (idx - 1u) * 8u;
    uint prev = gBuild.heads[pixel].exchange(idx);
    gBuild.heads[gScene.step.size.x * gScene.step.size.y + pixel].add(1u);
    gBuild.nodes[dst] = prev;
    for (uint j = 1; j <= 3; ++j) gBuild.nodes[dst + j] = gScene.words[b + j];
    gBuild.nodes[dst + 4] = i.draw << 16;
    gBuild.nodes[dst + 5] = packHalf2(c.r, c.g);
    gBuild.nodes[dst + 6] = packHalf2(c.b, c.a);
    gBuild.nodes[dst + 7] = tag & 15u;
}
