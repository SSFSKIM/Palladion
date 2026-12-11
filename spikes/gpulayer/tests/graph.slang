// Kernels of the randomised graph test (graph_test.cpp): a mixing pass slow enough that a missing barrier shows, and
// a pass that turns a buffer into a texture and back, so graphs mix buffers and textures.
struct MixPush {
    uint* a;      // n words
    uint* b;      // n words
    uint* dst;    // n words
    uint n;
    uint salt;
    uint rounds;
};
[[vk::push_constant]] ConstantBuffer<MixPush> gMix;

uint hash(uint x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csMix(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gMix.n) return;
    uint v = gMix.a[t.x] * 3u + gMix.b[(t.x * 7u) % gMix.n] + gMix.salt;
    for (uint r = 0; r < gMix.rounds; ++r) v = hash(v + r);
    gMix.dst[t.x] = v;
}

struct ToTexPush {
    uint* src;
    DescriptorHandle<WTexture2D<float4>> dst;
    uint2 size;
};
[[vk::push_constant]] ConstantBuffer<ToTexPush> gToTex;

[shader("compute")]
[numthreads(8, 8, 1)]
void csToTexture(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gToTex.size)) return;
    uint v = gToTex.src[t.y * gToTex.size.x + t.x];
    gToTex.dst.Store(t.xy, float4(float(v & 255u), float((v >> 8) & 255u), float((v >> 16) & 255u), float(v >> 24)) / 255.0);
}

struct FromTexPush {
    DescriptorHandle<Texture2D<float4>> src;
    uint* dst;
    uint2 size;
};
[[vk::push_constant]] ConstantBuffer<FromTexPush> gFromTex;

[shader("compute")]
[numthreads(8, 8, 1)]
void csFromTexture(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gFromTex.size)) return;
    uint4 q = uint4(floor(gFromTex.src.Load(int3(int2(t.xy), 0)) * 255.0 + 0.5));
    gFromTex.dst[t.y * gFromTex.size.x + t.x] = q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
}
