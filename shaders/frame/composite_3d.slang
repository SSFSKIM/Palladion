// The composite of a frame with Tier-1 content (composite_common.slang).
#define COMPOSITE_BACKDROP 1
#include "composite_common.slang"

// The 3D pass's output (Y10), for frames with Tier-1 content; its entity texture only in a variant
// that writes the entity buffer (composite_common.slang), so no other declares a binding it never reads.
struct BackdropParams {
    Texture2D<float4> ow;  // O3, W3
    Texture2D<float4> s;   // S3
    Texture2D<uint> edge;  // 0, or 1 + the pixel's index in the store
    StructuredBuffer<uint> store;
#if COMPOSITE_ENTITY
    Texture2D<uint> entity;
#endif
};
ParameterBlock<BackdropParams> gB;

#if COMPOSITE_STEP == 3
void backdrop(int2 p, OverlayRec ov, out float4 ow, out float3 s) {
    uint e = gB.edge.Load(int3(p, 0));
    if (e == 0u) {
        ow = gB.ow.Load(int3(p, 0));
        s = gB.s.Load(int3(p, 0)).xyz;
    } else {
        float4 q = float4(1.0) - ov.b;
        float qsum = q.x + q.y + q.z + q.w;
        q = qsum > 0.0 ? q / qsum : float4(0.25);
        ow = float4(0);
        s = float3(0);
        for (uint j = 0; j < 4; ++j) {
            uint base = ((e - 1u) * 4u + j) * 4u;
            float2 o01 = unpackHalf2(gB.store[base + 0]), ob = unpackHalf2(gB.store[base + 1]);
            float2 s01 = unpackHalf2(gB.store[base + 2]), sb = unpackHalf2(gB.store[base + 3]);
            ow += q[j] * float4(o01, ob);
            s += q[j] * float3(s01, sb.x);
        }
    }
}

#endif
// A frame with Tier-1 content: the step's Y10, weighted by the overlay's b_s where the samples differ.
[shader("compute")]
#ifdef COMPACT
[numthreads(64,4,1)]
void csComposite3D(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID) {
    uint tile = gC.overlay[group.x].z;
    uint nx = (gC.u.size.x+63u)/64u;
    uint3 t = uint3((tile%nx)*64u,(tile/nx)*4u,0u)+local;
#else
[numthreads(8, 8, 1)]
void csComposite3D(uint3 t : SV_DispatchThreadID) {
#endif
    if (t.x >= gC.u.size.x || t.y >= gC.u.size.y) return;
    int2 p = int2(t.xy);
    uint pix = t.y * gC.u.size.x + t.x;
#if defined(TILES) && COMPOSITE_STEP == 3
    // The slot holds the last complete colour and ID planes for this view. Restore vacated tiles too.
    if (gC.u.view.z != 0u) {
        uint2 nowAndThen = gC.overlay[(t.y / 4u) * ((gC.u.size.x + 63u) / 64u) + t.x / 64u].xy;
        if (all(nowAndThen == uint2(0))) return;
    }
#endif
    OverlayRec ov = overlayAt(gC.u.overlay.y, pix);
#if COMPOSITE_ENTITY
    writeEntity(pix, gB.entity.Load(int3(p, 0)));
#endif
#if COMPOSITE_STEP == 3
    float4 runOW = 0.0, runS = 0.0;
    float3 acc = 0.0;
    uint n = gC.u.size.w;
    for (uint k = 0; k < n; ++k) {
        OverlayRec next = overlayAt(k, pix);
        if (any(next.raw != ov.raw)) {
            acc += (runS.w / float(n)) * closeRun(runOW, runS, ov);
            runOW = 0.0;
            runS = 0.0;
        }
        ov = next;
        float4 ow;
        float3 s;
        backdrop(p, ov, ow, s);
        runOW += ow;
        runS += float4(s, 1.0);
    }
    acc += (runS.w / float(n)) * closeRun(runOW, runS, ov);
    writeFinal(p, acc);
#else
    uint e = gB.edge.Load(int3(p, 0));
    float4 ow;
    float3 s;
    if (e == 0u) {
        ow = gB.ow.Load(int3(p, 0));
        s = gB.s.Load(int3(p, 0)).xyz;
    } else {
        float4 q = float4(1.0) - ov.b;
        float qsum = q.x + q.y + q.z + q.w;
        q = qsum > 0.0 ? q / qsum : float4(0.25);
        ow = float4(0);
        s = float3(0);
        for (uint j = 0; j < 4; ++j) {
            uint base = ((e - 1u) * 4u + j) * 4u;
            float2 o01 = unpackHalf2(gB.store[base + 0]), ob = unpackHalf2(gB.store[base + 1]);
            float2 s01 = unpackHalf2(gB.store[base + 2]), sb = unpackHalf2(gB.store[base + 3]);
            ow += q[j] * float4(o01, ob);
            s += q[j] * float3(s01, sb.x);
        }
    }
    accumulate(p, pix, ow, s, ov);
#endif
}
