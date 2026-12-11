// A storage texture written through its handle, and read back through a sampled handle into memory.
struct TexPush {
    DescriptorHandle<WTexture2D<float4>> target;
    uint2 size;
    uint seed;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<TexPush> gTex;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFill(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gTex.size.x || t.y >= gTex.size.y) return;
    uint v = (t.x * 7u + t.y * 13u + gTex.seed) & 255u;
    gTex.target.Store(t.xy, float4(float(v) / 255.0, float(t.x & 255u) / 255.0, float(t.y & 255u) / 255.0, 1.0));
}

struct ReadPush {
    DescriptorHandle<Texture2D<float4>> src;
    uint* dst;  // width * height words: the texel's RGBA8 codes
    uint2 size;
};
[[vk::push_constant]] ConstantBuffer<ReadPush> gRead;

[shader("compute")]
[numthreads(8, 8, 1)]
void csRead(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gRead.size.x || t.y >= gRead.size.y) return;
    float4 c = gRead.src.Load(int3(int2(t.xy), 0));
    uint4 q = uint4(floor(c * 255.0 + 0.5));
    gRead.dst[t.y * gRead.size.x + t.x] = q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
}
