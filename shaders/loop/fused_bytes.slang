// engine.composite at one step and an output kind of whole words, in one pass (fused_picture.slang).
//   csFusedRgba8   engine.out.rgba8's bytes.
//   csFusedBlocks  NV12 in rows of whole words, `stride` words apart: engine.out.nv12 where the width is a multiple of 4,
//                  and engine.out.surface's linear plane.
//   csFusedBlocks10  engine.out.surface10's linear plane.
//   csFusedBlocksWide  the same for the outputs beside sRGB (output_codes.slang, OutputBlock).
//   csFusedWords   engine.out.nv12 at any other even width: every texel is composed twice or more.
//   csShadedBlocks, csShadedBlocks10, csShadedBlocksWide  the linear planes where the kernel shades too (FUSED_SHADED). The bytes that go to
//                  memory of the host keep the wide groups, whose neighbouring words it takes together.
//   csSquareBlocks, csSquareBlocks10  the linear planes over a stored view, in the same squares (fused_squares.slang).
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
#ifdef FUSED_FINISHED
    uint64_t finish;  // of a Finish, in the place of the three rows; an integer, since Metal allows no pointer to textures here
    uint2 pad;
    float4 pads;  // so that the block is as large as with the rows
#else
    float4 yRow;
    float4 chromaRows;
#endif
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
#define ROW_CELLS_ONE
#if !defined(FUSED_SQUARES) && !defined(FUSED_SHADED)
#define ROW_CELLS_MANY
#endif
#include "row_cells.slang"

uint stride() { return g.flags >> 16; }
#ifdef TRIAL_FLAT_FREE
bool trialFlat(uint2 xy) {
    if ((g.flags & HAS_VIEW) != 0u) return false;
    return (g.flags & HAS_OVERLAY) == 0u || overlayTile(g.overlayTiles, min(xy, source() - 1u), low(g.extent)).x < OVERLAY_OPAQUE;
}
#endif

void fusedRgba8(uint3 t) {
    const uint width = low(g.extent);
    if (t.x >= width || t.y >= high(g.chunk)) return;  // the local row, before the base
    const uint2 xy = uint2(t.x, low(g.chunk) + t.y);
#ifdef TRIAL_FLAT_FREE  // a trial's bound: a tile of one value costs its writing alone
    if (trialFlat(xy)) {
        g.bytes[xy.y * width + xy.x] = asuint(g.yRow.x);
        return;
    }
#endif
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
// A linear plane's chunks start at an even pair (its cut's finest chunk), so a group writes one cell whole.
uint cellOf(uint2 group) { return (low(g.chunk) / 2u + group.y) * ((even().x + 127u) / 128u) + group.x; }

#ifndef FUSED_SQUARES
[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedRgba32(uint3 t : SV_DispatchThreadID) { fusedRgba8(t); }

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedBlocks32(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint4 part = uint4(0u);
    if (blockInside(t.xy)) part = cellPart(uint2(t.x, low(g.chunk) + t.y), even().x, fusedBlock(t.xy));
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

// Samples of 10 bits (samples10.slang), in groups of eight squares; a chunk starts at a square's first row.
void fusedBlocks10<P : IPicture, S : IVideo>(P picture, S video, uint2 t, uint2 group, uint2 place, uint thread) {
    const uint pair = low(g.chunk) + t.y;
    const VideoRows rows = videoRows(512.0);
    const bool mine = blockInside(t);
    Kept42 kept;
#ifdef TRIAL_FLAT_FREE
    const uint2 flatWords = asuint(g.yRow.xy);
    const bool flat = mine && trialFlat(uint2(t.x * 4u, pair * 2u));
    if (flat) {
        const uint at = 2u * pair * stride() + 2u * t.x;
        g.bytes[at] = flatWords.x, g.bytes[at + 1u] = flatWords.x;
        g.bytes[at + stride()] = flatWords.x, g.bytes[at + stride() + 1u] = flatWords.x;
    }
    if (mine && !flat) {
#else
    if (mine) {
#endif
        Block42 b;
        float3 linear;
        if (flatAbout(uint2(t.x * 4u, pair * 2u), video.topLeft(), linear)) b = flat42(video.encoded(linear));
        else b = block42(picture, source(), video.topLeft(), t.x * 4u, pair * 2u);
        kept = keep42<64>(rows, b, video.topLeft(), place, g.bytes, stride(), pair, t.x);
    }
    GroupMemoryBarrierWithGroupSync();
    uint4 part = uint4(0u);
    if (mine) {
        const int2 first = int2(uint2(t.x * 2u, pair) - place * uint2(2u, 1u)), whole = int2(even() / 2u);
        uint2 words[3];
#ifdef TRIAL_FLAT_FREE
        if (flat) {
            words[0] = words[1] = flatWords.xx, words[2] = flatWords.yy;
            const uint at = even().y * stride() + pair * stride() + t.x * 2u;
            g.bytes[at] = flatWords.y, g.bytes[at + 1u] = flatWords.y;
        } else
#endif
        write42<64>(kept, video.topLeft(), place, first, whole, g.bytes, stride(), even().y * stride(), pair, t.x, words);
#ifdef TRIAL_COUNT  // a trial's count of the overlay's tiles, by their first blocks: empty, of one value, opaque pixels, other pixels
        part = uint4(0u);
        if (t.x % 4u == 0u && pair % 8u == 0u && (g.flags & HAS_OVERLAY) != 0u) {
            const uint4 tile = overlayTile(g.overlayTiles, uint2(t.x * 4u, pair * 2u), low(g.extent));
            if (tile.x == OVERLAY_OPAQUE) part.y = 1u;
            else if (tile.x == OVERLAY_STORED) part.y = 1u << 16;
            else part.x = all(tile == 0u) ? 1u : 1u << 16;
        }
#else
        part = cellPart10(uint2(t.x, pair), even().x, words);
#endif
    }
    const uint across = (even().x + 127u) / 128u, row = low(g.chunk) / 2u + 4u * group.y;
    closeCells<64, 4>(g.cells, part, thread, row * across + group.x, across, (even().y + 3u) / 4u - row);
}
[shader("compute")]
[numthreads(32, 8, 1)]
void csFusedBlocks10(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 place : SV_GroupThreadID, uint thread : SV_GroupIndex) {
    const Composed picture = {};
    const VideoSrgb video = {};
    fusedBlocks10(picture, video, t.xy, group.xy, place.xy, thread);
}

#ifndef FUSED_FINISHED
[shader("compute")]
[numthreads(32, 8, 1)]
void csFusedBlocksWide(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 place : SV_GroupThreadID, uint thread : SV_GroupIndex) {
    const ComposedWide picture = { outputBlock() };
    const VideoOutput video = { picture.output };
    fusedBlocks10(picture, video, t.xy, group.xy, place.xy, thread);
}
#endif
#endif

[shader("compute")]
[numthreads(64, 1, 1)]
void csFusedWords(uint3 t : SV_DispatchThreadID) {
    if (t.y >= high(g.chunk)) return;
    const uint2 e = even();
    const Composed picture = {};
    nv12Word(picture, source(), videoRows(), g.bytes, e.x, e.y, low(g.chunk) + t.y, t.x);
}
#endif

#if defined(FUSED_SHADED) || defined(FUSED_SQUARES)
// The block of a thread of a group, once the group has its square: 4x2 texels, in the chunk's own row pairs.
bool blockOf(uint2 group, uint lane, out uint2 t) {
    t = uint2(SQUARE / 4u * group.x + lane % (SQUARE / 4u), SQUARE / 2u * group.y + lane / (SQUARE / 4u));
    return lane < SQUARE * SQUARE / 8u && blockInside(t);
}
// Its cell: a chunk starts at a multiple of SQUARE rows (its cut's finest chunk).
uint squareOf(uint2 group) { return (low(g.chunk) / (SQUARE / 2u) + group.y) * ((even().x + SQUARE - 1u) / SQUARE) + group.x; }
void shadedBlocks(ShadedPicture picture, uint2 group, uint lane) {
    uint2 t;
    uint4 part = uint4(0u);
    if (blockOf(group, lane, t)) {
        const uint pair = low(g.chunk) + t.y;
        part = cellPart(uint2(t.x, pair), even().x, nv12Block(picture, source(), videoRows(), g.bytes, stride(), even().y * stride(), pair, t.x));
    }
    closeCell<SQUARE * SQUARE / 8u>(g.cells, part, lane, squareOf(group));
}
void shadedBlocks10(ShadedPicture picture, uint2 group, uint lane) {
    const VideoRows rows = videoRows(512.0);
    const uint2 place = uint2(lane % (SQUARE / 4u), lane / (SQUARE / 4u));
    uint2 t;
    uint4 part = uint4(0u);
    const bool mine = blockOf(group, lane, t);
    const uint pair = low(g.chunk) + t.y;
    Kept42 kept;
    if (mine) kept = keep42<8>(rows, block42(picture, source(), false, t.x * 4u, pair * 2u), false, place, g.bytes, stride(), pair, t.x);
    GroupMemoryBarrierWithGroupSync();
    if (mine) {
        const int2 first = int2(uint2(t.x * 2u, pair) - place * uint2(2u, 1u)), whole = int2(even() / 2u);
        uint2 words[3];
        write42<8>(kept, false, place, first, whole, g.bytes, stride(), even().y * stride(), pair, t.x, words);
        part = cellPart10(uint2(t.x, pair), even().x, words);
    }
    closeCell<SQUARE * SQUARE / 8u>(g.cells, part, lane, squareOf(group));
}
#ifdef FUSED_SQUARES
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csSquareBlocks(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    shadedBlocks(storedSquare<EIGHT_BITS>(gid.xy, at.xy, lane), gid.xy, lane);
}
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csSquareBlocks10(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    shadedBlocks10(storedSquare<TEN_BITS>(gid.xy, at.xy, lane), gid.xy, lane);
}
#else
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedBlocks(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    shadedBlocks(shadedSquare<EIGHT_BITS>(gid.xy, at.xy), gid.xy, lane);
}
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedBlocks10(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    shadedBlocks10(shadedSquare<TEN_BITS>(gid.xy, at.xy), gid.xy, lane);
}
// The outputs whose chroma sits at the left: at the top left a square would need the pixels before it.
[shader("compute")]
[numthreads(SQUARE, SQUARE, 1)]
void csShadedBlocksWide(uint3 gid : SV_GroupID, uint3 at : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    shadedBlocks10(shadedSquare<WIDE_OUTPUT>(gid.xy, at.xy), gid.xy, lane);
}
#endif
#endif
