// engine.composite at one step and a surface kind's two planes, in one pass (fused_picture.slang): csFusedPlanes for
// engine.out.surface, csFusedPlanes10 for engine.out.surface10, csFusedPlanesWide for the latter's outputs beside sRGB
// whose chroma sits at the centre (fused_outputs.cpp, fused_pass::fits).
import palladion.gpu.push;
struct FusedPlanesPush {
    float* tables;
#ifndef FUSED_SHADED  // which finds its scene through it
    [MayBeNull]
#endif
    uint4* samples;  // HAS_VIEW
    float4 yRow;
    float4 cbRow;
    float2 crRest;
    [MayBeNull] uint4* overlay;  // HAS_OVERLAY
    [MayBeNull] uint4* overlayTiles;  // of a tiled one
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

[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanes10(uint3 t : SV_DispatchThreadID) {
    if (t.y >= high(g.chunk) || t.x * 2u >= even().x) return;
    const uint2 block = uint2(t.x, low(g.chunk) + t.y);
    const VideoRows rows = videoRows(512.0);
    float3 linear;
    if (flatAt(block * 2u, linear)) {
        planes10Flat(encodedValue(linear), rows, g.luma, g.chroma, block);
        return;
    }
    const Composed picture = {};
    planes10Block(picture, source(), rows, g.luma, g.chroma, block);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanesWide(uint3 t : SV_DispatchThreadID) {
    if (t.y >= high(g.chunk) || t.x * 2u >= even().x) return;
    const uint2 block = uint2(t.x, low(g.chunk) + t.y);
    const VideoRows rows = videoRows(512.0);
    const OutputBlock output = outputBlock();
    float3 linear;
    if (flatAt(block * 2u, linear)) {
        planes10Flat(outputValue(output, linear), rows, g.luma, g.chroma, block);
        return;
    }
    const ComposedWide picture = { output };
    planes10Block(picture, source(), rows, g.luma, g.chroma, block);
}
