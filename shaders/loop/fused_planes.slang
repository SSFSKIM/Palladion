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
[numthreads(SQUARE, SQUARE, 1)]
void csShadedPlanes(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 at = inSquare(lane);
    const VideoRows rows = videoRows();
    uint luma;
    const Coded picture = codeSquare(gid.xy, at, rows, luma);
    const uint2 own = SQUARE * gid.xy + at;  // from the chunk's first row
    if (own.y < 2u * high(g.chunk) && own.x < even().x) g.luma[own + uint2(0u, 2u * low(g.chunk))] = unorm8Value(luma);
    const uint2 t = SQUARE / 2u * gid.xy + uint2(lane % (SQUARE / 2u), lane / (SQUARE / 2u));
    if (lane >= SQUARE * SQUARE / 4u || t.y >= high(g.chunk) || t.x * 2u >= even().x) return;
    planesChroma(picture, source(), rows, g.chroma, uint2(t.x, low(g.chunk) + t.y));
}
#endif
