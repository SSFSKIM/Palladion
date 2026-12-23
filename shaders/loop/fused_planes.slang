// engine.composite at one step and a surface kind's two planes, in one pass (fused_picture.slang): csFusedPlanes for
// engine.out.surface, csFusedPlanes10 for engine.out.surface10; csShadedPlanes and csShadedPlanes10 where the kernel shades
// too (FUSED_SHADED).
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

#ifndef FUSED_SHADED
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

[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanes10(uint3 t : SV_DispatchThreadID) {
    if (t.y >= high(g.chunk) || t.x * 2u >= even().x) return;
    const uint2 block = uint2(t.x, low(g.chunk) + t.y);
    const VideoRows rows = videoRows(512.0);
    float3 linear;
    if (flatAt(block * 2u, linear)) {
        planes10Flat(linear, rows, g.luma, g.chroma, block);
        return;
    }
    const Composed picture = {};
    planes10Block(picture, source(), rows, g.luma, g.chroma, block);
}
#else
// The 2x2 block of a thread of a group, once the group has its square.
bool blockOf(uint2 group, uint lane, out uint2 block) {
    const uint2 t = SQUARE / 2u * group + uint2(lane % (SQUARE / 2u), lane / (SQUARE / 2u));
    block = t + uint2(0u, low(g.chunk));
    return lane < SQUARE * SQUARE / 4u && t.y < high(g.chunk) && t.x * 2u < even().x;
}
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedPlanes(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const ShadedPicture picture = shadedSquare(gid.xy, at.xy);
    uint2 block;
    if (blockOf(gid.xy, lane, block)) planesBlock(picture, source(), videoRows(), g.luma, g.chroma, block);
}
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedPlanes10(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const ShadedPicture picture = shadedSquare(gid.xy, at.xy);
    uint2 block;
    if (blockOf(gid.xy, lane, block)) planes10Block(picture, source(), videoRows(512.0), g.luma, g.chroma, block);
}
#endif
