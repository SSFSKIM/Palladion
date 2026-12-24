// The raster of see-through surfaces: a fragment is shaded where it lies in front of what is opaque on its pixel, and kept
// in four words.
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

[shader("vertex")]
VSOut vsSee(uint vid : SV_VertexID) {
    VSOut o = vsMesh(vid);
#ifdef PQ_NOFILMS
    if (gScene.draws[gScene.draw].base.a < 1.0 / 64.0) o.pos = float4(3.0, 3.0, 0.5, 1.0);
#endif
    return o;
}
[shader("fragment")]
void fsSee(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) return;
    const int2 p = int2(i.pos.xy);
    const uint m = buildMask(p, gScene.draw, coverage, dp);
    if (m == 0u) return;
    DrawRec d = gScene.draws[gScene.draw];
    const float z = depthAt(dp, float2(p) + 0.5);
    d.base.rgb = surfaceColour(d, i.value);
    float3 c = d.base.rgb;
    if ((d.meta.x & kFlagDisplay) == 0u) c = sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front);
    putNumber(p, uint4(gScene.draw << 16 | m, asuint(z), packSlopes(z, dp.slope), packLight(c)));
}
