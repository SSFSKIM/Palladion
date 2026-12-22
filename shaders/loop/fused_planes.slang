// engine.composite at one step and engine.out.surface's two planes, in one pass (fused_picture.slang).
struct FusedPlanesPush {
    float* tables;
    uint4* samples;
    float4 yRow;
    float4 cbRow;
    float2 crRest;
    uint4* overlay;
    uint4* overlayTiles;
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
    const uint2 block = uint2(t.x, low(g.chunk) + t.y);
    float3 linear;
    if (flatAt(block * 2u, linear)) {
        planesFlat(linear, videoRows(), g.luma, g.chroma, block);
        return;
    }
    const Composed picture = {};
    planesBlock(picture, source(), videoRows(), g.luma, g.chroma, block);
}
