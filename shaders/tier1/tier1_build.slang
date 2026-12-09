// Tier 1's A-buffer build of meshes (variant abuf_px_cs; tier1_opaque.slang states the whole path).
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

// Leaves by `return`, never `discard` (rhi.h: no storage write after discard).
void buildNode(VSOut i, bool front, uint coverage, DepthPlane dp) {
    int2 p = int2(i.pos.xy);
    uint m = buildMask(p, i.draw, coverage, dp);
    if (m == 0) return;
    buildWrite(p, i.draw << 16, shade(i, front), dp, m);  // a mesh has no sub-elements
}

// Vulkan: pixel-rate, once per fragment.
[shader("fragment")]
void fsBuild(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    buildNode(i, front, coverage, dp);
}

// Metal: Apple GPUs run a multisampled fragment function once per covered sample from its first
// device atomic on (S3 F3), so the node is written by the first covered sample only (rhi.h).
[shader("fragment")]
void fsBuildGated(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    // K6.d E1 (measurement only): S3's order, mask and shading in the body, the gate before the atomic.
    int2 p = int2(i.pos.xy);
    uint m = buildMask(p, i.draw, coverage, dp);
    if (m == 0) return;
    float4 c = shade(i, front);
    if (sid != firstCoveredSample(coverage)) return;
    buildWrite(p, i.draw << 16, c, dp, m);
}
