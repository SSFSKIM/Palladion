// The A-buffer build of variant abuf_px_cs (tier1_opaque.slang states the whole path), shared by its
// two build modules: tier1_build (meshes) and tier1_card_build (cards, tier1_card.slang).
#pragma once
#include "tier1_list.slang"

// Per-pixel nodes of 8 words (next, depth at the pixel centre, its two slopes, key = draw << 16 |
// sub-element, colour as four halves, coverage mask). Node 0 is never allocated; a head of 0 is an
// empty list. counter[0] is the nodes issued; counter[1] and counter[2] the low and high words of the
// allocations refused, so a refusal is never lost and the CPU sees the overflow and renders the step
// again (tier1.h). See takeNode for why no node index is issued twice.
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
// resolve puts the opaque surface behind every fragment the build kept. Which draw the opaque one is of
// is read only where the depths do not tell: at equal ones, and at 0, which is also where there is none.
bool inFrontOfOpaque(float zs, uint draw, int2 p, int s) {
    float zo = loadMS(gBuild.opaqueDepth, p, s);
    if (zs > zo) return true;
    if (zs < zo && zo > 0.0) return false;
    uint od = loadMS(gBuild.opaqueDraw, p, s);
    return od == 0u || (zs == zo && draw + 1u > od);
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

// A node index of the pool of `capacity` nodes, or 0 when it is exhausted. An allocation that finds
// the pool exhausted takes its increment back and counts itself refused, so counter[0] is the nodes
// issued plus the refusals in flight: it holds below capacity + the invocations resident on the GPU at
// once, never near 2^32, and so never wraps to issue an index a second time, however many fragments
// the pass asks for (K6.e). The success path is the one atomic add the counter always took.
uint takeNode(uint capacity) {
    uint old = gBuild.counter[0].add(1);
    if (old < capacity - 1) return old + 1;
    gBuild.counter[0].sub(1);
    if (gBuild.counter[1].add(1) == 0xFFFFFFFFu) gBuild.counter[2].add(1);  // the carry of a 64-bit count
    return 0;
}

// Appends the node of a fragment (key, premultiplied colour c) at the samples m of pixel p.
void buildWrite(int2 p, uint key, float4 c, DepthPlane dp, uint m) {
    uint idx = takeNode(gScene.step.size.z);
    if (idx == 0) return;  // out of nodes: counter[1] shows the overflow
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
