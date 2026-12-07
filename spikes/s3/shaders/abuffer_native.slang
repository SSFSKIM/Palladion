// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): A-buffer build passes with early fragment tests, and the raster-occlusion reference.
// Node layouts are abuffer.slang's; the resolves are shared. Renderer side: renderer/transp_native.cpp.
//
//  *EF  ("ef"): early depth test against the opaque depth, biased towards the camera by the pipeline so it never rejects a
//       sample the shader's plane-depth test accepts. The shader test stays, so the occlusion rule is unchanged
//       (plane depth against the opaque depth buffer, as in plain peeling): the early test only culls.
//  *RZ  ("rz"): the early depth test is the occlusion test (rasteriser depth against rasteriser depth). Ordering among
//       translucent fragments stays on the plane depth and the (depth, draw id, sub-id) key.
// Post-depth coverage cannot be expressed in Slang 2026.17: build_shaders.py patches the entry points named in the
// "//! patch" lines below (SPIR-V: SampleMaskPostDepthCoverage + PostDepthCoverage; MSL: [[sample_mask, post_depth_coverage]]).
//! patch fsABuildPixelEFP post_depth_coverage
//! patch fsABuildPixelRZ post_depth_coverage
//! patch fsABuildPixelEFPG post_depth_coverage
//! patch fsABuildPixelRZG post_depth_coverage
#include "abuffer.slang"

void insertSample(int2 p, uint s, float z, uint key, float4 c) {
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) return;                        // out of nodes: the counter records the overflow
    uint cell = (uint(p.y) * gScene.step.size.x + uint(p.x)) * 4 + s;
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 5;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(z);
    gABuf.nodes[b + 2] = key;
    gABuf.nodes[b + 3] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 4] = packHalf2(c.b, c.a);
}

void insertPixel(int2 p, float zc, float2 dz, uint key, float4 c, uint m) {
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) return;
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 8;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(zc);
    gABuf.nodes[b + 2] = asuint(dz.x);
    gABuf.nodes[b + 3] = asuint(dz.y);
    gABuf.nodes[b + 4] = key;
    gABuf.nodes[b + 5] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 6] = packHalf2(c.b, c.a);
    gABuf.nodes[b + 7] = m;
}

float4 layerColour(VSOut i, bool front, float2 ems) {
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    return (gScene.draws[i.drawIdx].meta.y & kFlagDisplayReferred) != 0 ? sh.display : sh.scene;
}

[shader("fragment")]
[earlydepthstencil]
void fsABuildSampleEF(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float z = sampleDepth(dp, p, int(s));
    if (z < loadMS(gABuf.opaqueDepth, p, int(s))) return;
    insertSample(p, s, z, (i.drawIdx << 16) | subIdOf(i.aux), layerColour(i, front, ems));
}

[shader("fragment")]
[earlydepthstencil]
void fsABuildSampleRZ(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    insertSample(p, s, sampleDepth(dp, p, int(s)), (i.drawIdx << 16) | subIdOf(i.aux), layerColour(i, front, ems));
}

// coverage: raster coverage (EF) or, with the post-depth-coverage patch, the samples that passed the early test (EFP, RZ).
// gateSample: Metal's one-invocation-per-fragment gate (fsABuildPixelG below); 0xFFFFFFFF = no gate.
void buildPixel(VSOut i, bool front, uint coverage, bool planeTest, uint gateSample = 0xFFFFFFFFu) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float zc = depthAt(dp, float2(p) + 0.5);
    float2 dz = dp.slope;
    uint m = coverage & 0xFu;
    if (planeTest) {
        m = 0;
        for (int s = 0; s < 4; ++s)
            if (((coverage >> uint(s)) & 1u) != 0 && planeSample(zc, dz, s) >= loadMS(gABuf.opaqueDepth, p, s)) m |= 1u << uint(s);
    }
    if (m == 0) return;
    float4 c = layerColour(i, front, ems);
    if (gateSample != 0xFFFFFFFFu && gateSample != firstbitlow(coverage)) return;
    insertPixel(p, zc, dz, (i.drawIdx << 16) | subIdOf(i.aux), c, m);
}

[shader("fragment")]
[earlydepthstencil]
void fsABuildPixelEF(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { buildPixel(i, front, coverage, true); }

[shader("fragment")]
[earlydepthstencil]
void fsABuildPixelEFP(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { buildPixel(i, front, coverage, true); }

[shader("fragment")]
[earlydepthstencil]
void fsABuildPixelRZ(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { buildPixel(i, front, coverage, false); }

// Metal, gated (see fsABuildPixelG).
[shader("fragment")]
[earlydepthstencil]
void fsABuildPixelEFPG(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sampleIdx : SV_SampleIndex) { buildPixel(i, front, coverage, true, sampleIdx); }

[shader("fragment")]
[earlydepthstencil]
void fsABuildPixelRZG(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sampleIdx : SV_SampleIndex) { buildPixel(i, front, coverage, false, sampleIdx); }

// Layer count under the raster rule: the pass attaches the opaque depth read-only and the rasteriser tests it.
[shader("fragment")]
float4 fsCountRZ(VSOut i, uint s : SV_SampleIndex) : SV_Target0 { return float4(1.0 / 255.0); }

// Metal ("g"): the first-round per-pixel build, gated to one invocation per fragment. Apple GPUs re-run a fragment
// function from its first device atomic once per covered sample under multisampling; the copies see the same coverage
// and differ only in sample_id, so the copy whose sample_id is the lowest covered sample proceeds. Vulkan must not use
// it: SampleId there makes the whole shader run per sample with a one-bit mask.
[shader("fragment")]
void fsABuildPixelG(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sampleIdx : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float zc = depthAt(dp, float2(p) + 0.5);
    float2 dz = dp.slope;
    uint m = 0;
    for (int s = 0; s < 4; ++s)
        if (((coverage >> uint(s)) & 1u) != 0 && planeSample(zc, dz, s) >= loadMS(gABuf.opaqueDepth, p, s)) m |= 1u << uint(s);
    if (m == 0) return;
    float4 c = layerColour(i, front, ems);
    if (sampleIdx != firstbitlow(coverage)) return;
    insertPixel(p, zc, dz, (i.drawIdx << 16) | subIdOf(i.aux), c, m);
}
