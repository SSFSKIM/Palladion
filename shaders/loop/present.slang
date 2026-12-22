// engine.out.rgba8's arithmetic as the present path has it, for the reported comparison only (cpp/render/loop/tests/
// output_gpu_test.cpp): writeFinal (shaders/frame/composite_common.slang) with its pow, built as the present frame
// renderer's module is, without contraction pinned off. In no production graph; its bytes are reported against the
// threshold rule's, never gated.
struct Rgba8Push {
    uint* bytes;
    uint width;
    uint height;
    uint row0;
    uint rows;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Rgba8Push> gRgba8;

float srgbEncode1(float x) {
    float a = abs(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return x < 0.0 ? -e : e;
}
float3 srgbEncode(float3 v) { return float3(srgbEncode1(v.x), srgbEncode1(v.y), srgbEncode1(v.z)); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csWriteFinal(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gRgba8.width || t.y >= gRgba8.rows) return;
    const uint y = gRgba8.row0 + t.y;
    const float3 e = srgbEncode(saturate(gRgba8.picture.Load(int3(int(t.x), int(y), 0)).rgb));
    const uint3 c = uint3(floor(e * 255.0 + 0.5));
    gRgba8.bytes[y * gRgba8.width + t.x] = c.x | (c.y << 8) | (c.z << 16) | (255u << 24);
}
