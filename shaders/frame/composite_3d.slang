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

// A frame with Tier-1 content: the step's Y10, weighted by the overlay's b_s where the samples differ.
[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite3D(uint3 t : SV_DispatchThreadID) {
    bool localFold = false;
    if (gC.u.view.w != 0u) {
        uint2 origin = uint2(gC.u.view.y & 65535u, gC.u.view.y >> 16);
        uint2 extent = uint2(gC.u.view.z & 65535u, gC.u.view.z >> 16);
#if COMPOSITE_STEP == COMPOSITE_RUN
        // The full first dispatch initializes IDs and all run storage.
        if (gC.u.size.z != 0u) {
            if (any(t.xy >= extent)) return;
            t.xy += origin;
        }
#elif COMPOSITE_STEP == COMPOSITE_LAST
        localFold = any(t.xy < origin) || any(t.xy >= origin + extent);
#endif
    }
    if (t.x >= gC.u.size.x || t.y >= gC.u.size.y) return;
    int2 p = int2(t.xy);
    uint pix = t.y * gC.u.size.x + t.x;
    OverlayRec ov = overlayAt(gC.u.overlay.y, pix);
#if COMPOSITE_ENTITY
    writeEntity(pix, gB.entity.Load(int3(p, 0)));
#endif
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
#if COMPOSITE_STEP == COMPOSITE_LAST
    if (localFold) {
        // No overlay split or change of the backdrop. Repeat the same ordered adds, not
        // a multiplication or a single-step tone map: the last rounding can cross a code.
        float4 sumOW = ow, sumS = float4(s, 1.0);
        for (uint j = 1u; j < gC.u.size.w; ++j) {
            sumOW += ow;
            sumS += float4(s, 1.0);
        }
        writeFinal(p, (sumS.w / float(gC.u.size.w)) * closeRun(sumOW, sumS, ov));
        return;
    }
#endif
    accumulate(p, pix, ow, s, ov);
}
