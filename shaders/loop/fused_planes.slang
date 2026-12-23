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
    DescriptorHandle<Backdrop> ow;
    DescriptorHandle<Texture2D<float4>> s;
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

#ifdef FUSED_SHADED
[shader("compute")]
[numthreads(8, 8, 1)]
void csShadedPlanes(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
#if PQ_BLOCKS
    const uint2 b = 8u * gid.xy + at.xy;
    if (b.y >= high(g.chunk) || b.x * 2u >= even().x) return;
    const Composed direct = {};
    planesBlock(direct, source(), videoRows(), g.luma, g.chroma, uint2(b.x, low(g.chunk) + b.y));
    return;
#endif
    const Coded picture = codeSquare(gid.xy, at.xy);
    const uint2 t = uint2(4u * gid.x + (lane & 3u), 4u * gid.y + (lane >> 2));
    if (lane >= 16u || t.y >= high(g.chunk) || t.x * 2u >= even().x) return;
    planesBlock(picture, source(), videoRows(), g.luma, g.chroma, uint2(t.x, low(g.chunk) + t.y));
}
#endif
