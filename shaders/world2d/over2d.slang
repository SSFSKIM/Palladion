// engine.over2d: the overlay on the world's picture by the composite's rule (overlay_over.slang; closeRun's two identities).
// An overlay that adds light lifts the sum to white at most, or leaves what was there if that is brighter.
#include "../tier1/half16.slang"
#include "../regions/overlay_record.slang"
#include "../regions/overlay_over.slang"

struct Over {
    uint4* pixels;
    uint4* tiles;
    uint width;
    uint height;
    DescriptorHandle<Texture2D<float4>> behind;
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Over> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void over(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    const uint4 raw = overlayRecord(g.pixels, g.tiles, t.xy, g.width);
    const float4 ov = float4(unpackHalf2(raw.x), unpackHalf2(raw.y));
    float3 v;
    if (ov.w == 1.0f) v = srgbDecode(ov.xyz);
    else {
        v = g.behind.Load(int3(int2(t.xy), 0)).xyz;
        if (ov.w != 0.0f || any(ov.xyz != 0.0f)) {
            const float3 under = srgbEncode(v);
            v = overlayOver(ov.xyz, ov.w, under, max(under, float3(1.0f)));
        }
    }
    g.picture[t.xy] = float4(v, 1.0f);
}
