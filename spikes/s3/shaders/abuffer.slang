// Exact transparency by an A-buffer of linked lists in a storage buffer (fragment-stage atomics, core WebGPU).
//
// Two variants of the build pass:
//  * per-sample lists, sample-rate shading: every covered sample inserts its own node with its depth.
//    5 words per node: next, depth, key (draw id << 16 | sub-id), colour (4 halves in 2 words).
//  * per-pixel lists, pixel-rate shading: one node per fragment with its coverage mask and its depth plane
//    (depth at the pixel centre and the slopes); the resolve evaluates the plane at each sample. 8 words per node:
//    next, depth at centre, 2 slopes, key, colour (2 words), coverage mask.
// Depth is the shader's own per-sample depth (scene.slang, DepthPlane), as in every other technique.
// Node 0 is never allocated; a head value of 0 means "empty".
// The build shaders leave by `return`, never `discard`: the pass has no colour or depth output to suppress, and on
// Slang's Metal target `discard` becomes discard_fragment(), which does not end the function, so the storage
// writes that follow it would still run (observed: fragments behind the opaque surface were inserted).
#include "scene.slang"

struct ABufParams {
    Texture2DMS<float> opaqueDepth;
    RWStructuredBuffer<Atomic<uint>> heads;     // per sample or per pixel: index of the newest node, 0 = empty
    RWStructuredBuffer<Atomic<uint>> counter;   // [0] = nodes requested so far (may exceed capacity: overflow)
    RWStructuredBuffer<uint> nodes;
};
ParameterBlock<ABufParams> gABuf;

uint packHalf2(float a, float b) { return f32tof16(a) | (f32tof16(b) << 16); }

[shader("fragment")]
void fsABuildSample(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float z = sampleDepth(dp, p, int(s));
    if (z < loadMS(gABuf.opaqueDepth, p, int(s))) return;                      // behind the opaque surface
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    bool display = (gScene.draws[i.drawIdx].meta.y & kFlagDisplayReferred) != 0;
    float4 c = display ? sh.display : sh.scene;
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) return;                        // out of nodes: the counter records the overflow
    uint cell = (uint(p.y) * gScene.step.size.x + uint(p.x)) * 4 + s;
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 5;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(z);
    gABuf.nodes[b + 2] = (i.drawIdx << 16) | subIdOf(i.aux);
    gABuf.nodes[b + 3] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 4] = packHalf2(c.b, c.a);
}

[shader("fragment")]
void fsABuildPixel(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    // The plane re-based to the pixel centre: this is what the node stores and what the resolve evaluates.
    float zc = depthAt(dp, float2(p) + 0.5);
    float2 dz = dp.slope;
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = saturate(zc + dz.x * (kSamplePos[s].x - 0.5) + dz.y * (kSamplePos[s].y - 0.5));
        if (((coverage >> uint(s)) & 1u) != 0 && zs >= loadMS(gABuf.opaqueDepth, p, s)) m |= 1u << uint(s);
    }
    if (m == 0) return;
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    bool display = (gScene.draws[i.drawIdx].meta.y & kFlagDisplayReferred) != 0;
    float4 c = display ? sh.display : sh.scene;
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) return;
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 8;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(zc);
    gABuf.nodes[b + 2] = asuint(dz.x);
    gABuf.nodes[b + 3] = asuint(dz.y);
    gABuf.nodes[b + 4] = (i.drawIdx << 16) | subIdOf(i.aux);
    gABuf.nodes[b + 5] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 6] = packHalf2(c.b, c.a);
    gABuf.nodes[b + 7] = m;
}
