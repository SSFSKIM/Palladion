// engine.composite at one step and a surface kind's two planes, in one pass (fused_picture.slang): csFusedPlanes for
// engine.out.surface, csFusedPlanes10 for engine.out.surface10, csFusedPlanesWide for the latter's outputs beside sRGB
// (whose chroma sits at the left, or the chain runs: fused_outputs.cpp, fused_pass::fits).
import palladion.gpu.push;
struct FusedPlanesPush {
    float* tables;
#ifndef FUSED_SHADED  // which finds its scene through it
    [MayBeNull]
#endif
    uint4* samples;  // HAS_VIEW
#ifdef FUSED_FINISHED
    uint64_t finish;  // of a Finish, in the place of the three rows; an integer, since Metal allows no pointer to textures here
    uint2 pad;
    float4 pads;  // so that the block is as large as with the rows
#else
    float4 yRow;
    float4 chromaRows;
#endif
    uint2* cells;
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
#define ROW_CELLS_PLANES
#include "row_cells.slang"

[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanes(uint3 t : SV_DispatchThreadID) {
    const uint2 block = uint2(t.x, low(g.chunk) + t.y);
    uint3 codes = uint3(0u);
    if (t.y < high(g.chunk) && t.x * 2u < even().x) {
        float3 linear;
        if (flatAt(block * 2u, linear)) codes = planesFlat(linear, videoRows(), g.luma, g.chroma, block);
        else {
            const Composed picture = {};
            codes = planesBlock(picture, source(), videoRows(), g.luma, g.chroma, block);
        }
    }
    closePlane(g.cells, codes, block, even().x);
}

// Samples of 10 bits (samples10.slang): a group is a square, and a chunk starts at one's first row.
void fusedPlanes10<P : IPicture, S : IVideo>(P picture, S video, uint2 t, uint2 place) {
    const bool mine = t.y < high(g.chunk) && t.x * 2u < even().x;
    const uint2 block = uint2(t.x, low(g.chunk) + t.y);
    const VideoRows rows = videoRows(512.0);
    ChromaRises rises;
    uint y;
    if (mine) {
        Block22 b;
        float3 linear;
        if (flatAbout(block * 2u, video.topLeft(), linear)) b = flat22(video.encoded(linear));
        else b = block22(picture, source(), video.topLeft(), block);
        rises = keep22(rows, b, video.topLeft(), place, g.luma, block, y);
    }
    GroupMemoryBarrierWithGroupSync();
    const ChromaPlace at = { video.topLeft(), place, int2(block - place), int2(even() / 2u) };
    uint3 codes = uint3(0u);
    if (mine) codes = write22(rises, at, g.chroma, block, y);
    closePlane(g.cells, codes, block, even().x);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanes10(uint3 t : SV_DispatchThreadID, uint3 place : SV_GroupThreadID) {
    const Composed picture = {};
    const VideoSrgb video = {};
    fusedPlanes10(picture, video, t.xy, place.xy);
}

#ifndef FUSED_FINISHED
[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedPlanesWide(uint3 t : SV_DispatchThreadID, uint3 place : SV_GroupThreadID) {
    const ComposedWide picture = { outputBlock() };
    const VideoOutput video = { picture.output };
    fusedPlanes10(picture, video, t.xy, place.xy);
}
#endif
