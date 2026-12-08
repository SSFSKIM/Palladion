// The A-buffer build of variant abuf_px_cs (tier1_opaque.slang states the whole path), shared by its
// two build modules: tier1_build (meshes) and tier1_card_build (cards, tier1_card.slang).
#pragma once
#include "tier1_list.slang"

// Per-pixel nodes of 8 words (next, depth at the pixel centre, its two slopes, key = draw << 16 |
// sub-element, colour as four halves, coverage mask). Node 0 is never allocated; a head of 0 is an
// empty list. counter[0] counts every allocation asked for, also past the capacity, so the CPU sees
// an overflow and renders the step again (tier1.h).
struct BuildParams {
    Texture2DMS<float> opaqueDepth;
    Texture2DMS<uint> opaqueDraw;      // draw index + 1, 0 where nothing opaque is drawn
    RWStructuredBuffer<Atomic<uint>> heads;
    RWStructuredBuffer<Atomic<uint>> counter;
    RWStructuredBuffer<uint> nodes;
};
ParameterBlock<BuildParams> gBuild;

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

// The samples of `coverage` at pixel p where a fragment of `draw` with depth plane dp is in front of
// the opaque surface.
uint buildMask(int2 p, uint draw, uint coverage, DepthPlane dp) {
    float zc = depthAt(dp, float2(p) + 0.5);
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = sampleDepthAt(zc, dp.slope, uint(s));
        if (((coverage >> uint(s)) & 1u) != 0 && inFrontOfOpaque(zs, draw, p, s)) m |= 1u << uint(s);
    }
    return m;
}

// Appends the node of a fragment (key, premultiplied colour c) at the samples m of pixel p.
void buildWrite(int2 p, uint key, float4 c, DepthPlane dp, uint m) {
    uint idx = gBuild.counter[0].add(1) + 1;
    if (idx >= gScene.step.size.z) return;  // out of nodes: the counter shows the overflow
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gBuild.heads[cell].exchange(idx);
    uint b = idx * 8;
    gBuild.nodes[b + 0] = prev;
    gBuild.nodes[b + 1] = asuint(depthAt(dp, float2(p) + 0.5));
    gBuild.nodes[b + 2] = asuint(dp.slope.x);
    gBuild.nodes[b + 3] = asuint(dp.slope.y);
    gBuild.nodes[b + 4] = key;
    gBuild.nodes[b + 5] = packHalf2(c.r, c.g);
    gBuild.nodes[b + 6] = packHalf2(c.b, c.a);
    gBuild.nodes[b + 7] = m;
}
