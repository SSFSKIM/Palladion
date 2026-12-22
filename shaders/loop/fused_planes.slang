// engine.composite at one step and engine.out.surface's two planes, in one pass (fused_picture.slang).
struct FusedPlanesPush {
    float* tables;
    uint4* samples;
    VideoRows rows;
    uint4* overlay;
    uint extent;
    uint chunk;
    uint flags;
    uint records;
#ifdef FUSED_LISTS
    uint* heads;  // an address comes before the handles, so this one has `ow`'s place and `ow` that of `s`
    DescriptorHandle<Backdrop> ow;
#else
    DescriptorHandle<Backdrop> ow;
    DescriptorHandle<Texture2D<float4>> s;
#endif
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<RWTexture2D<float>> luma;
    DescriptorHandle<RWTexture2D<float2>> chroma;
};
[[vk::push_constant]] ConstantBuffer<FusedPlanesPush> g;
#include "fused_picture.slang"

[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanes(uint3 t : SV_DispatchThreadID) {
    if (t.y >= high(g.chunk) || t.x * 2u >= even().x) return;
    const Composed picture = {};
    planesBlock(picture, source(), g.rows, g.luma, g.chroma, uint2(t.x, low(g.chunk) + t.y));
}
