// The raster of see-through surfaces whose fragments the fold shades (seen.slang): each puts its triangle's number and the
// samples where it lies in front of what is opaque on its pixel, and nothing else.
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

struct SeeOut {
    float4 pos : SV_Position;
    float4 clip : CLIPPOS;
    nointerpolation uint id : ID;
};
[shader("vertex")]
SeeOut vsSee(uint vid : SV_VertexID) {
    const DrawRec d = gScene.draws[gScene.draw];
    const uint base = gScene.indices[vid] * 6u;
    SeeOut o;
    o.pos = mulCols(d.mvp, float3(gScene.vertices[base], gScene.vertices[base + 1], gScene.vertices[base + 2]), 1.0);
    o.clip = o.pos;
    o.id = gScene.firstId + vid / 3u;
    return o;
}
[shader("fragment")]
void fsSee(SeeOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) return;
    const int2 p = int2(i.pos.xy);
    const uint m = buildMask(p, gScene.draw, coverage, dp);
    if (m != 0u) putNumber(p, i.id | m << kNumberBits);
}
