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

// A frame with Tier-1 content: the step's Y10, by its samples where they differ.
[shader("compute")]
[numthreads(8, 8, 1)]
void csComposite3D(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gC.u.size.x || t.y >= gC.u.size.y) return;
    int2 p = int2(t.xy);
    uint pix = t.y * gC.u.size.x + t.x;
    OverlayRec ov = overlayAt(gC.u.overlay.y, pix);
#if COMPOSITE_ENTITY
    writeEntity(pix, gB.entity.Load(int3(p, 0)));
#endif
    uint e = gB.edge.Load(int3(p, 0));
    Places step;
    if (e == 0u) step = everywhere(placeWith(gB.ow.Load(int3(p, 0)), gB.s.Load(int3(p, 0)).xyz));
    else {
        step.apart = true;
        [ForceUnroll] for (uint j = 0; j < 4; ++j) {
            uint base = ((e - 1u) * 4u + j) * 4u;
            float2 o01 = unpackHalf2(gB.store[base + 0]), ob = unpackHalf2(gB.store[base + 1]);
            float2 s01 = unpackHalf2(gB.store[base + 2]), sb = unpackHalf2(gB.store[base + 3]);
            step.at[j] = placeWith(float4(o01, ob), float3(s01, sb.x), sb.y);
        }
    }
    accumulate(p, pix, step, ov);
}
