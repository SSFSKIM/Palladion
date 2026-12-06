// Exact transparency by an A-buffer of linked lists in a storage buffer (fragment-stage atomics, core WebGPU).
//
// Two variants of the build pass:
//  * per-sample lists, sample-rate shading: every covered sample inserts its own node (depth = the rasteriser's
//    depth at the sample). 5 words per node.
//  * per-pixel lists, pixel-rate shading: one node per fragment with its coverage mask and the depth plane
//    (centre depth and screen-space derivatives); a sample's depth is reconstructed as zc + dzdx*ox + dzdy*oy.
//    7 words per node. Ordering is exact for the reconstructed depths, which differ from the rasteriser's by
//    rounding only.
// Node 0 is never allocated; a head value of 0 means "empty".
#include "scene.slang"

struct ABufParams {
    Texture2DMS<float> opaqueDepth;
    RWStructuredBuffer<Atomic<uint>> heads;     // per sample or per pixel: index of the newest node, 0 = empty
    RWStructuredBuffer<Atomic<uint>> counter;   // [0] = nodes requested so far (may exceed capacity: overflow)
    RWStructuredBuffer<uint> nodes;
};
ParameterBlock<ABufParams> gABuf;

static const float2 kSampleOffset[4] = { float2(-0.125, -0.375), float2(0.375, -0.125), float2(-0.375, 0.125), float2(0.125, 0.375) };

uint packHalf2(float a, float b) { return f32tof16(a) | (f32tof16(b) << 16); }

[shader("fragment")]
void fsABuildSample(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    int2 p = int2(i.pos.xy);
    if (i.pos.z < loadMS(gABuf.opaqueDepth, p, int(s))) discard;
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    bool display = (gScene.draws[i.drawIdx].meta.y & kFlagDisplayReferred) != 0;
    float4 c = display ? sh.display : sh.scene;
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) discard;                       // out of nodes: the counter records the overflow
    uint cell = (uint(p.y) * gScene.step.size.x + uint(p.x)) * 4 + s;
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 5;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(i.pos.z);
    gABuf.nodes[b + 2] = i.drawIdx | (display ? 0x10000u : 0u);
    gABuf.nodes[b + 3] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 4] = packHalf2(c.b, c.a);
}

[shader("fragment")]
void fsABuildPixel(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    float2 ems = fwidth(i.uv);
    float zc = i.pos.z;
    float2 dz = float2(ddx(i.pos.z), ddy(i.pos.z));
    int2 p = int2(i.pos.xy);
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = zc + dz.x * kSampleOffset[s].x + dz.y * kSampleOffset[s].y;
        if (((coverage >> uint(s)) & 1u) != 0 && zs >= loadMS(gABuf.opaqueDepth, p, s)) m |= 1u << uint(s);
    }
    if (m == 0) discard;
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    bool display = (gScene.draws[i.drawIdx].meta.y & kFlagDisplayReferred) != 0;
    float4 c = display ? sh.display : sh.scene;
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) discard;
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 7;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(zc);
    gABuf.nodes[b + 2] = asuint(dz.x);
    gABuf.nodes[b + 3] = asuint(dz.y);
    gABuf.nodes[b + 4] = i.drawIdx | (display ? 0x10000u : 0u) | (m << 20);
    gABuf.nodes[b + 5] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 6] = packHalf2(c.b, c.a);
}
