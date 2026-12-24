// engine.mix (cpp/render/loop/include/palladion/render/loop/mix.h): two finished pictures, or one and a colour, mixed as
// the viewer sees them, in the sRGB encoding's values and in floats. The curve goes on above white and is mirrored below
// 0, as compose_step.slang has it, and nothing is limited: a picture may hold light above white, and a colour outside
// the working primaries.
struct MixPush {
    float4 colour;  // r, g, b encoded, for the picture that is not there; then the second one's weight
    uint width;
    uint height;
    uint row0;      // the chunk: rows [row0, row0 + rows)
    uint rows;
    uint reads;     // 1: there is a first picture; 2: a second
    uint pad;
    DescriptorHandle<Texture2D<float4>> first;
    DescriptorHandle<Texture2D<float4>> second;
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<MixPush> gMix;

float encoded(float x) {
    const float a = abs(x);
    const float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return x < 0.0 ? -e : e;
}
float decoded(float x) {
    const float a = abs(x);
    const float d = a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4);
    return x < 0.0 ? -d : d;
}
float3 encoded(float3 v) { return float3(encoded(v.x), encoded(v.y), encoded(v.z)); }
float3 decoded(float3 v) { return float3(decoded(v.x), decoded(v.y), decoded(v.z)); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csMix(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gMix.width || t.y >= gMix.rows) return;  // the local row, before the base
    const uint2 at = uint2(t.x, gMix.row0 + t.y);
    float3 a = gMix.colour.rgb, b = gMix.colour.rgb;
    if ((gMix.reads & 1u) != 0u) a = encoded(gMix.first.Load(int3(int2(at), 0)).rgb);
    if ((gMix.reads & 2u) != 0u) b = encoded(gMix.second.Load(int3(int2(at), 0)).rgb);
    gMix.picture[at] = float4(decoded(a + (b - a) * gMix.colour.a), 1.0);
}
