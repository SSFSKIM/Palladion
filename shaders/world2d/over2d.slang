// engine.over2d: the overlay on the world's picture, as engine.composite lays it on what lies behind it (compose_step.slang's
// closeRun, and its two identities): in sRGB-encoded values, whose sum an overlay that adds light lifts to white at most, or
// to what was there if that is brighter.
#include "../tier1/half16.slang"
#include "../regions/overlay_record.slang"

struct Over {
    uint4* pixels;
    uint4* tiles;
    uint width;
    uint height;
    DescriptorHandle<Texture2D<float4>> behind;
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Over> g;

float encode1(float x) { return x <= 0.0031308f ? 12.92f * x : 1.055f * pow(x, 1.0f / 2.4f) - 0.055f; }
float decode1(float x) { return x <= 0.04045f ? x / 12.92f : pow((x + 0.055f) / 1.055f, 2.4f); }
float3 encode3(float3 v) { return float3(encode1(v.x), encode1(v.y), encode1(v.z)); }
float3 decode3(float3 v) { return float3(decode1(v.x), decode1(v.y), decode1(v.z)); }

[shader("compute")]
[numthreads(8, 8, 1)]
void over(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    const uint4 raw = overlayRecord(g.pixels, g.tiles, t.xy, g.width);
    const float4 ov = float4(unpackHalf2(raw.x), unpackHalf2(raw.y));
    float3 v = decode3(ov.xyz);
    if (ov.w != 1.0f) {
        const float3 B = g.behind.Load(int3(int2(t.xy), 0)).xyz;
        const float3 under = encode3(B), sum = ov.xyz + (1.0f - ov.w) * under;
        v = ov.w == 0.0f && all(ov.xyz == 0.0f) ? B : decode3(any(ov.xyz > ov.w) ? min(sum, max(under, float3(1.0f))) : sum);
    }
    g.picture[t.xy] = float4(v, 1.0f);
}
