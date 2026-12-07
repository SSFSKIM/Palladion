// Tier 1's A-buffer build (variant abuf_px_cs; tier1_opaque.slang states the whole path).
#include "tier1_geometry.slang"


// The A-buffer build: per-pixel nodes of 8 words (next, depth at the pixel centre, its two slopes,
// key = draw << 16 | sub-element, colour as four halves, coverage mask). Node 0 is never allocated;
// a head of 0 is an empty list. counter[0] counts every allocation asked for, also past the
// capacity, so the CPU sees an overflow and renders the step again (tier1.h).
struct BuildParams {
    Texture2DMS<float> opaqueDepth;
    Texture2DMS<uint> opaqueDraw;      // draw index + 1, 0 where nothing opaque is drawn
    RWStructuredBuffer<Atomic<uint>> heads;
    RWStructuredBuffer<Atomic<uint>> counter;
    RWStructuredBuffer<uint> nodes;
};
ParameterBlock<BuildParams> gBuild;

// ---- A-buffer build ---------------------------------------------------------------------------

// Whether a translucent sample at depth zs of draw `draw` lies in front of the opaque surface at
// that sample: nearer (reversed Z: greater), or at equal depth the later draw (snapshot.fbs: at equal
// depth the later draw is in front). The one comparison between the two kinds of surface: the
// resolve puts the opaque surface behind every fragment the build kept.
bool inFrontOfOpaque(float zs, uint draw, int2 p, int s) {
    uint od = loadMS(gBuild.opaqueDraw, p, s);
    if (od == 0u) return true;
    float zo = loadMS(gBuild.opaqueDepth, p, s);
    return zs > zo || (zs == zo && draw + 1u > od);
}

// Leaves by `return`, never `discard` (rhi.h: no storage write after discard).
void buildNode(VSOut i, bool front, uint coverage, DepthPlane dp) {
    int2 p = int2(i.pos.xy);
    float zc = depthAt(dp, float2(p) + 0.5);
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = saturate(zc + dp.slope.x * (kSamplePos4[s].x - 0.5) + dp.slope.y * (kSamplePos4[s].y - 0.5));
        if (((coverage >> uint(s)) & 1u) != 0 && inFrontOfOpaque(zs, i.draw, p, s)) m |= 1u << uint(s);
    }
    if (m == 0) return;
    float4 c = shade(i, front);
    uint idx = gBuild.counter[0].add(1) + 1;
    if (idx >= gScene.step.size.z) return;  // out of nodes: the counter shows the overflow
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gBuild.heads[cell].exchange(idx);
    uint b = idx * 8;
    gBuild.nodes[b + 0] = prev;
    gBuild.nodes[b + 1] = asuint(zc);
    gBuild.nodes[b + 2] = asuint(dp.slope.x);
    gBuild.nodes[b + 3] = asuint(dp.slope.y);
    gBuild.nodes[b + 4] = i.draw << 16;  // sub-element 0: no draw of K6.a has sub-elements
    gBuild.nodes[b + 5] = packHalf2(c.r, c.g);
    gBuild.nodes[b + 6] = packHalf2(c.b, c.a);
    gBuild.nodes[b + 7] = m;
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
    if (sid != firstCoveredSample(coverage)) return;
    buildNode(i, front, coverage, dp);
}

