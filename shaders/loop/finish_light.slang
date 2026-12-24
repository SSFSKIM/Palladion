// engine.finish.source3d (cpp/render/view3d/include/palladion/render/view3d/glow.h): the small picture that bloom and halation
// start from (palladion/glow_source.slang), of a frame with 3D. The composite's own picture ends at white, so this reads the view
// and the overlay that the composite reads, and gives the 3D light the look of a screen 100 times as bright (look_light.slang).
#include "palladion/look_light.slang"
#include "palladion/glow_source.slang"

struct LightPush {
    uint3* records;
    uint4* samples;
    uint4* overlay;
    uint4* overlayTiles;
    uint4* glassSamples;
    uint extent;      // x in the low half, y in the high one
    uint margin;      // of the view about the picture, px
    uint stored;      // records in the view's store; a larger edge names none
    uint glassStored;
    uint chunk;       // in cells: the first row in the low half, how many in the high one
    uint flags;       // HAS_OVERLAY, GLASS; from bit 8 on the look
    float level;
    float exposure;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float2>> glassNear;  // y 0 where nothing transparent is
    DescriptorHandle<Texture2D<float4>> glassOw;
    DescriptorHandle<Texture2D<float4>> glassS;
    DescriptorHandle<Texture2D<uint>> glassEdge;
};
[[vk::push_constant]] ConstantBuffer<LightPush> gLight;
static const uint GLASS = 4u;

// What compose_step.slang asks of its kernel. Its own look and its background are not used here.
struct Unused { float* tables; uint flags; };
static const Unused g = { nullptr, 0u };
float3 ocioViewTransform(uint view, float3 x) { return x; }
#include "../regions/compose_step.slang"

// compose_step.slang's closeRun of one step, exposed, with the other look.
float3 lightAt(uint2 xy) {
    const uint width = gLight.extent & 0xffffu;
    const OverlayRec ov = unpackOverlay((gLight.flags & HAS_OVERLAY) != 0u ? overlayRecord(gLight.overlay, gLight.overlayTiles, xy, width) : uint4(0u));
    if (ov.a == 1.0) return srgbDecode(ov.o) * gLight.exposure;
    const uint2 at = xy + gLight.margin;
    View view = { gLight.samples, gLight.stored, 1u, gLight.ow, gLight.s, gLight.edge };
    if ((gLight.flags & GLASS) != 0u && gLight.glassNear.Load(int3(at, 0)).y != 0.0)
        view = { gLight.glassSamples, gLight.glassStored, 1u, gLight.glassOw, gLight.glassS, gLight.glassEdge };
    float4 ow;
    float3 s;
    contribution(view, at, ov, ow, s);
    float3 B = ow.xyz;
    if (ow.w > 0.0) {
        const float3 light = s / ow.w * gLight.exposure;
        const float most = max(max(light.x, light.y), light.z) * LOOK_MOST;
        // What can't glow is most of a frame.
        if (most * ow.w + max(max(B.x, B.y), B.z) * gLight.exposure <= gLight.level && all(ov.o == 0.0)) return float3(0.0);
        B += ow.w * lookLight(gLight.flags >> 8, light) / gLight.exposure;
    }
    if (ov.a != 0.0 || any(ov.o != 0.0)) {
        const float3 below = srgbEncode(B), sum = ov.o + (1.0 - ov.a) * below;
        B = srgbDecode(any(ov.o > ov.a) ? min(sum, select(B > 1.0, max(below, 1.0), float3(1.0))) : sum);
    }
    return B * gLight.exposure;
}

[shader("compute")]
[numthreads(16, 4, 1)]
void csGlowLight(uint3 t : SV_DispatchThreadID) {
    const uint2 extent = uint2(gLight.extent & 0xffffu, gLight.extent >> 16);
    const uint across = (extent.x + 3u) / 4u;
    if (t.x >= across || t.y >= gLight.chunk >> 16) return;
    const uint2 cell = uint2(t.x, (gLight.chunk & 0xffffu) + t.y);
    GlowCell sum = GlowCell();
    for (uint k = 0; k < 16u; ++k) {
        const uint2 at = uint2(k & 3u, k >> 2u), xy = cell * 4u + at;
        if (all(xy < extent)) sum.add(at, glowOf(lightAt(xy), gLight.level));
    }
    gLight.records[cell.y * across + cell.x] = sum.record();
}
