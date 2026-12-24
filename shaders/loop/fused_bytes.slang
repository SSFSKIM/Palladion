// engine.composite at one step and an output kind of whole words, in one pass (fused_picture.slang).
//   csFusedRgba8   engine.out.rgba8's bytes.
//   csFusedBlocks  NV12 in rows of whole words, `stride` words apart: engine.out.nv12 where the width is a multiple of 4,
//                  and engine.out.surface's linear plane.
//   csFusedBlocks10  engine.out.surface10's linear plane.
//   csFusedBlocksWide  the same for the outputs beside sRGB (output_codes.slang, OutputBlock).
//   csFusedWords   engine.out.nv12 at any other even width: every texel is composed twice or more.
//   csShadedBlocks, csShadedBlocks10, csShadedBlocksWide  the linear planes where the kernel shades too (FUSED_SHADED). The bytes that go to
//                  memory of the host keep the wide groups, whose neighbouring words it takes together.
// csFusedRgba32 and csFusedBlocks32 are the first two for Vulkan, in groups 32 threads wide (kFusedWideGroup).
import palladion.gpu.push;
struct FusedBytesPush {
    uint* bytes;      // the product
    float* tables;
#ifndef FUSED_SHADED  // which finds its scene through it
    [MayBeNull]
#endif
    uint4* samples;  // HAS_VIEW
    [MayBeNull] uint4* overlay;  // HAS_OVERLAY
    float4 yRow;
    float4 cbRow;
    float2 crRest;
    [MayBeNull] uint4* overlayTiles;  // of a tiled one
    uint extent;
    uint chunk;
    uint flags;       // compose_step.slang's; above them, the words from one luma row to the next (csFusedBlocks)
    uint records;
    [MayBeNull] uint2* cells;  // a linear plane's (row_cells.slang), or null
    DescriptorHandle<Backdrop> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
};
[[vk::push_constant]] ConstantBuffer<FusedBytesPush> g;
#include "fused_picture.slang"
#include "row_cells.slang"

uint stride() { return g.flags >> 16; }

void fusedRgba8(uint3 t) {
    const uint width = low(g.extent);
    if (t.x >= width || t.y >= high(g.chunk)) return;  // the local row, before the base
    const uint2 xy = uint2(t.x, low(g.chunk) + t.y);
    const Composed picture = {};
    g.bytes[xy.y * width + xy.x] = rgba8Word(picture, xy);
}

bool blockInside(uint2 t) { return t.y < high(g.chunk) && t.x < (even().x + 3u) / 4u; }
// Block t of the chunk; what it wrote.
uint3 fusedBlock(uint2 t) {
    const uint pair = low(g.chunk) + t.y, plane = even().y * stride();
    float3 linear;
    if (flatAt(uint2(t.x * 4u, pair * 2u), linear)) return nv12Flat(linear, videoRows(), g.bytes, stride(), plane, pair, t.x);
    const Composed picture = {};
    return nv12Block(picture, source(), videoRows(), g.bytes, stride(), plane, pair, t.x);
}
void fusedBlock10(uint2 t, out uint2 words[3]) {
    const uint pair = low(g.chunk) + t.y, plane = even().y * stride();
    const VideoRows rows = videoRows(512.0);
    float3 linear;
    if (flatAt(uint2(t.x * 4u, pair * 2u), linear)) {
        p010Flat(encodedValue(linear), rows, g.bytes, stride(), plane, pair, t.x, words);
        return;
    }
    const Composed picture = {};
    p010Block(picture, source(), rows, g.bytes, stride(), plane, pair, t.x, words);
}
void fusedBlockWide(uint2 t, out uint2 words[3]) {
    const uint pair = low(g.chunk) + t.y, plane = even().y * stride();
    const VideoRows rows = videoRows(512.0);
    const OutputBlock output = outputBlock();
    const bool sited = sitedTopLeft(output);
    float3 linear;
    if (flatAbout(uint2(t.x * 4u, pair * 2u), sited, linear)) {
        p010Flat(outputValue(output, linear), rows, g.bytes, stride(), plane, pair, t.x, words);
        return;
    }
    const ComposedWide picture = { output };
    if (sited) p010Sited(picture, source(), rows, g.bytes, stride(), plane, pair, t.x, words);
    else p010Block(picture, source(), rows, g.bytes, stride(), plane, pair, t.x, words);
}
// A linear plane's chunks start at an even pair (its cut's finest chunk), so a group writes one cell whole.
uint cellOf(uint2 group) { return (low(g.chunk) / 2u + group.y) * ((even().x + 127u) / 128u) + group.x; }

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedRgba32(uint3 t : SV_DispatchThreadID) { fusedRgba8(t); }

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedBlocks32(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint2 part = uint2(0u);
    if (blockInside(t.xy)) part = cellPart(uint2(t.x, low(g.chunk) + t.y), fusedBlock(t.xy));
    closeCell<64>(g.cells, part, thread, cellOf(group.xy));
}

#ifndef FUSED_SHADED
[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedRgba8(uint3 t : SV_DispatchThreadID) { fusedRgba8(t); }

[shader("compute")]
[numthreads(8, 4, 1)]
void csFusedBlocks(uint3 t : SV_DispatchThreadID) {
    if (blockInside(t.xy)) fusedBlock(t.xy);
}

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedBlocks10(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint2 part = uint2(0u);
    if (blockInside(t.xy)) {
        uint2 words[3];
        fusedBlock10(t.xy, words);
        part = cellPart10(uint2(t.x, low(g.chunk) + t.y), words);
    }
    closeCell<64>(g.cells, part, thread, cellOf(group.xy));
}

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedBlocksWide(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint2 part = uint2(0u);
    if (blockInside(t.xy)) {
        uint2 words[3];
        fusedBlockWide(t.xy, words);
        part = cellPart10(uint2(t.x, low(g.chunk) + t.y), words);
    }
    closeCell<64>(g.cells, part, thread, cellOf(group.xy));
}
#endif

[shader("compute")]
[numthreads(64, 1, 1)]
void csFusedWords(uint3 t : SV_DispatchThreadID) {
    if (t.y >= high(g.chunk)) return;
    const uint2 e = even();
    const Composed picture = {};
    nv12Word(picture, source(), videoRows(), g.bytes, e.x, e.y, low(g.chunk) + t.y, t.x);
}

#ifdef FUSED_SHADED
// The block of a thread of a group, once the group has its square: 4x2 texels, in the chunk's own row pairs.
bool blockOf(uint2 group, uint lane, out uint2 t) {
    t = uint2(SQUARE / 4u * group.x + lane % (SQUARE / 4u), SQUARE / 2u * group.y + lane / (SQUARE / 4u));
    return lane < SQUARE * SQUARE / 8u && blockInside(t);
}
// Its cell: a chunk starts at a multiple of SQUARE rows (its cut's finest chunk).
uint squareOf(uint2 group) { return (low(g.chunk) / (SQUARE / 2u) + group.y) * ((even().x + SQUARE - 1u) / SQUARE) + group.x; }
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedBlocks(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    const ShadedPicture picture = shadedSquare<EIGHT_BITS>(gid.xy, at.xy);
    uint2 t, part = uint2(0u);
    if (blockOf(gid.xy, lane, t)) {
        const uint pair = low(g.chunk) + t.y;
        part = cellPart(uint2(t.x, pair), nv12Block(picture, source(), videoRows(), g.bytes, stride(), even().y * stride(), pair, t.x));
    }
    closeCell<SQUARE * SQUARE / 8u>(g.cells, part, lane, squareOf(gid.xy));
}
void shadedBlocks10(ShadedPicture picture, uint2 group, uint lane) {
    uint2 t, part = uint2(0u);
    if (blockOf(group, lane, t)) {
        const uint pair = low(g.chunk) + t.y;
        uint2 words[3];
        p010Block(picture, source(), videoRows(512.0), g.bytes, stride(), even().y * stride(), pair, t.x, words);
        part = cellPart10(uint2(t.x, pair), words);
    }
    closeCell<SQUARE * SQUARE / 8u>(g.cells, part, lane, squareOf(group));
}
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedBlocks10(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    shadedBlocks10(shadedSquare<TEN_BITS>(gid.xy, at.xy), gid.xy, lane);
}
// The outputs whose chroma sits at the centre: at the top left a square would need the pixels before it.
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedBlocksWide(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    shadedBlocks10(shadedSquare<WIDE_OUTPUT>(gid.xy, at.xy), gid.xy, lane);
}
#endif
