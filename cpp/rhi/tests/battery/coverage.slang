// Fragment coverage after the early depth test (patch post_depth_coverage, Caps::postDepthCoverage): an occluder
// fills part of a 4x depth buffer, then a quad behind it writes its coverage mask into an integer target per sample,
// from the patched entry point and from the unpatched control.
#include "palladion/msaa.slang"
//! patch fsCoverage post_depth_coverage

struct GatherParams {
    Texture2DMS<uint> masks;
    RWStructuredBuffer<uint> samples;  // per pixel: the 4 samples' values
};
ParameterBlock<GatherParams> gGather;

// The occluder: the battery's in-viewport triangle, at depth 0.75.
[shader("vertex")]
float4 vsOccluder(uint vid : SV_VulkanVertexID) : SV_Position {
    float2 p = vid == 0 ? float2(-0.83, -0.71) : vid == 1 ? float2(0.77, -0.29) : float2(-0.13, 0.91);
    return float4(p, 0.75, 1.0);
}

// A quad exactly covering the viewport at depth 0.5, as two triangles whose shared edge is the framebuffer's y = x.
[shader("vertex")]
float4 vsQuad(uint vid : SV_VulkanVertexID) : SV_Position {
    const float2 corners[6] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(1, -1), float2(1, 1), float2(-1, 1) };
    return float4(corners[vid], 0.5, 1.0);
}

[shader("fragment")]
[earlydepthstencil]
uint fsCoverage(float4 pos : SV_Position, uint coverage : SV_Coverage) : SV_Target0 { return coverage; }

[shader("fragment")]
[earlydepthstencil]
uint fsCoverageRaw(float4 pos : SV_Position, uint coverage : SV_Coverage) : SV_Target0 { return coverage; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 t : SV_DispatchThreadID) {
    if (t.x >= 32 || t.y >= 32) return;
    for (int s = 0; s < 4; ++s) gGather.samples[(t.y * 32 + t.x) * 4 + s] = loadMS(gGather.masks, int2(t.xy), s);
}
