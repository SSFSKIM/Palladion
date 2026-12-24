// engine.composite at one step and a surface kind's two planes, in one pass (fused_picture.slang): csFusedPlanes for
// engine.out.surface, csFusedPlanes10 for engine.out.surface10, csFusedPlanesWide for the latter's outputs beside sRGB
// (whose chroma sits at the centre, or the chain runs: fused_outputs.cpp, fused_pass::fits).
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

// Samples of 10 bits (samples10.slang): a group is a square, and a chunk starts at one's first row.
void fusedPlanes10<P : IPicture, S : IShown>(P picture, S shown, uint2 t, uint2 place) {
    const bool mine = t.y < high(g.chunk) && t.x * 2u < even().x;
    const uint2 block = uint2(t.x, low(g.chunk) + t.y);
    const VideoRows rows = videoRows(512.0);
    Block22 b;
    if (mine) {
        float3 linear;
        if (flatAbout(block * 2u, shown.topLeft(), linear)) b = flat22(shown.encoded(linear));
        else b = block22(picture, source(), shown.topLeft(), block);
        keepColour<8>(place, colourOf(rows, b.sum * 0.25));
    }
    GroupMemoryBarrierWithGroupSync();
    const SamplePlace at = { place, int2(block - place), int2(even() / 2u) };
    if (mine) write22(shown, rows, b, at, g.luma, g.chroma, block);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanes10(uint3 t : SV_DispatchThreadID, uint3 place : SV_GroupThreadID) {
    const Composed picture = {};
    const ShownSrgb shown = {};
    fusedPlanes10(picture, shown, t.xy, place.xy);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanesWide(uint3 t : SV_DispatchThreadID, uint3 place : SV_GroupThreadID) {
    const ComposedWide picture = { outputBlock() };
    const ShownOutput shown = { picture.output };
    fusedPlanes10(picture, shown, t.xy, place.xy);
}
