// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): per-pixel A-buffer with K fixed node slots per pixel and an exact overflow list ("ps").
//
// Why: on the L4 the first-round resolve spends ~1.0 of its 1.4 ms on W-3d walking the linked lists (dependent loads,
// nodes scattered in allocation order, and every sample of a pixel walks the same list), and the build ~0.5 ms on two
// dependent atomics per fragment (allocation, then head exchange). Here a fragment takes the next slot of its pixel with
// one atomic (or, under "il", inside an ordered pixel interlock with no atomic at all); the first K nodes of a pixel are
// contiguous and are read with independent loads; nodes beyond K go to the shared pool as a per-pixel linked list
// (exact for any depth). Node layout is abuffer.slang's per-pixel node (8 words; word 0 links pool nodes only).
//
// Buffers (bind group layout unchanged from abuffer.slang): heads[2p] = fragments of pixel p, heads[2p+1] = its
// overflow list; nodes = W*H*K slot nodes (node index p*K + slot + 1), then the pool; counter[0] = pool nodes requested.
// K is step.limits.z. The resolve may read heads[2p] > K: the count is of fragments, the first K are in slots.
//
// On Metal the build is gated to one invocation per fragment: Apple GPUs re-run a fragment function from its first
// device atomic once per covered sample under multisampling (spikes/s3/notes/gen-transp.md); the copies see the same
// coverage and differ in sample_id, so the copy whose sample_id is the lowest covered sample proceeds.
//! patch fsABuildSlotsILU pixel_interlock_unordered
#include "abuffer.slang"
#include "slots_common.slang"

void writeNodePayload(uint node, float zc, float2 dz, uint key, float4 c, uint m) {
    uint b = node * 8;
    gABuf.nodes[b + 1] = asuint(zc);
    gABuf.nodes[b + 2] = asuint(dz.x);
    gABuf.nodes[b + 3] = asuint(dz.y);
    gABuf.nodes[b + 4] = key;
    gABuf.nodes[b + 5] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 6] = packHalf2(c.b, c.a);
    gABuf.nodes[b + 7] = m;
}

// Node index for fragment number `slot` of pixel `pix`: a slot, or a pool node linked into the pixel's overflow list
// (0 when the pool is exhausted; the counter records the overflow and the renderer re-renders in bands).
uint takeNode(uint pix, uint slot) {
    if (slot < slotK()) return slotNode(pix, slot);
    uint node = gScene.step.size.x * gScene.step.size.y * slotK() + gABuf.counter[0].add(1) + 1;
    if (node >= gScene.step.limits.x) return 0;
    gABuf.nodes[node * 8] = gABuf.heads[pix * 2 + 1].exchange(node);
    return node;
}

// Mask of covered samples in front of the opaque surface (the first round's plane test), the plane, and the colour.
uint fragMask(VSOut i, uint coverage, out float zc, out float2 dz) {
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    zc = depthAt(dp, float2(p) + 0.5);
    dz = dp.slope;
    uint m = 0;
    for (int s = 0; s < 4; ++s)
        if (((coverage >> uint(s)) & 1u) != 0 && planeSample(zc, dz, s) >= loadMS(gABuf.opaqueDepth, p, s)) m |= 1u << uint(s);
    return m;
}
float4 slotColour(VSOut i, bool front, float2 ems) {
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    return (gScene.draws[i.drawIdx].meta.y & kFlagDisplayReferred) != 0 ? sh.display : sh.scene;
}

// One atomic per fragment.
[shader("fragment")]
void fsABuildSlots(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    float2 ems = fwidth(i.uv);
    float zc; float2 dz;
    uint m = fragMask(i, coverage, zc, dz);
    if (m == 0) return;
    float4 c = slotColour(i, front, ems);
    uint pix = pixelOf(int2(i.pos.xy));
    uint node = takeNode(pix, gABuf.heads[pix * 2].add(1));
    if (node != 0) writeNodePayload(node, zc, dz, (i.drawIdx << 16) | subIdOf(i.aux), c, m);
}

// Metal: the same, one invocation per fragment (see the header).
[shader("fragment")]
void fsABuildSlotsG(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sampleIdx : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    float zc; float2 dz;
    uint m = fragMask(i, coverage, zc, dz);
    if (m == 0) return;
    float4 c = slotColour(i, front, ems);
    if (sampleIdx != firstbitlow(coverage)) return;
    uint pix = pixelOf(int2(i.pos.xy));
    uint node = takeNode(pix, gABuf.heads[pix * 2].add(1));
    if (node != 0) writeNodePayload(node, zc, dz, (i.drawIdx << 16) | subIdOf(i.aux), c, m);
}

// Vulkan: ordered pixel interlock instead of the per-pixel atomic (VK_EXT_fragment_shader_interlock). Fragments of one
// pixel take their slots in primitive order, so the slot a fragment lands in is the same run to run.
[shader("fragment")]
void fsABuildSlotsIL(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    float2 ems = fwidth(i.uv);
    float zc; float2 dz;
    uint m = fragMask(i, coverage, zc, dz);
    float4 c = float4(0);
    if (m != 0) c = slotColour(i, front, ems);
    uint pix = pixelOf(int2(i.pos.xy));
    uint node = 0;
    // Every invocation reaches the critical section: the interlock instructions may not follow a return or sit in a branch.
    beginInvocationInterlock();
    if (m != 0) {
        uint slot = gABuf.heads[pix * 2].load();
        gABuf.heads[pix * 2].store(slot + 1);
        node = takeNode(pix, slot);
    }
    endInvocationInterlock();
    if (node != 0) writeNodePayload(node, zc, dz, (i.drawIdx << 16) | subIdOf(i.aux), c, m);
}


// The same with an unordered pixel interlock ("ilu"): exclusive but not in primitive order. Slot positions then follow
// the race, which the resolve's total order makes irrelevant to the image.
[shader("fragment")]
void fsABuildSlotsILU(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    float2 ems = fwidth(i.uv);
    float zc; float2 dz;
    uint m = fragMask(i, coverage, zc, dz);
    float4 c = float4(0);
    if (m != 0) c = slotColour(i, front, ems);
    uint pix = pixelOf(int2(i.pos.xy));
    uint node = 0;
    beginInvocationInterlock();
    if (m != 0) {
        uint slot = gABuf.heads[pix * 2].load();
        gABuf.heads[pix * 2].store(slot + 1);
        node = takeNode(pix, slot);
    }
    endInvocationInterlock();
    if (node != 0) writeNodePayload(node, zc, dz, (i.drawIdx << 16) | subIdOf(i.aux), c, m);
}
