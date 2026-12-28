// The frame loop's output kinds (C12 N4, the frame loop plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md,
// S16): each reads the display-linear picture and writes one form.
//   csRgba8, csRgba32
//              engine.out.rgba8: RGBA8, sRGB-encoded, four bytes a texel (R, G, B, 255), rows 4 * width bytes apart.
//   csNv12, csPack32
//              engine.out.nv12: NV12 of the even extent, luma rows `width` bytes apart, then interleaved CbCr rows, in
//              whole words (a zero tail where the bytes are not a multiple of 4).
//              csPack32 also writes engine.out.surface's linear form: the same bytes with rows `pitch` bytes apart.
//   csPack10   engine.out.surface10's linear form: 10-bit samples in 16 bits, laid out like csPack32's.
//   csPlanes   engine.out.surface: the same NV12 into an encoder surface's two planes (R8 luma, RG8 CbCr at half size).
//   csPlanes10 engine.out.surface10: 10-bit samples at the top of 16 bits in two such planes (R16, RG16).
//   csPackWide, csPlanesWide
//              the last two for the outputs beside sRGB, by what `output` says of the one asked for.
// The arithmetic is the present path's, with every rounding pinned so that each byte equals the CPU reference's on every
// device (the coordinator's gate, 2026-12-22: exact equality, both GPUs): writeFinal's code (shaders/frame/
// composite_common.slang: floor(srgbEncode(saturate(lin)) * 255 + 0.5)), decided by thresholds rather than pow; then
// for the NV12 kinds shaders/media/convert.slang's matrix on that RGBA8 as a load of it reads it (k / 255, exactly:
// N3's unorm8Value), as explicit products and sums in a fixed order in place of dot, with each destination's own order
// of the 2x2 sum (csBuffer's for the bytes, csPlanes' for the planes). Contraction is pinned off (NO_CONTRACT: the
// module's noContract mark, which a test asserts), and nothing here divides a float.
//
// The NV12 kinds own the 2x2 chroma footprint and odd extents here, in one place: a picture of odd width or height is
// padded to even by repeating its last column and row (the coordinator's ruling, S16), so the last block averages real
// colour. Each NV12 dispatch covers a chunk of row pairs, [pair0, pair0 + pairs); the local pair index is compared with
// `pairs` before the base is added (the last chunk's guard). Every word of the readback NV12 has one owner: a pair owns
// its two luma rows' words and the CbCr words whose first byte is in its CbCr row, so any width that is even (1366
// included) is written in whole words with no byte stores and no word written twice.
//
// The hang rule: no loop bound, address or memory index here depends on data another pass wrote. The one index the
// picture's values reach is the sRGB search's, into a constant array of the module, in range by construction.
//
// The arithmetic and the cut are output_codes.slang's, which a kernel that computes its picture itself includes too.
import palladion.gpu.push;
#include "output_codes.slang"
#define ROW_CELLS_ONE
#define ROW_CELLS_MANY
#define ROW_CELLS_PLANES
#include "row_cells.slang"

#ifdef FINISHED
// A picture that is finished where it is coded (finish_outputs.slang): the address of a Finish, as an integer, since Metal allows
// no pointer to textures in a pushed block.
#include "finish_picture.slang"
typedef uint64_t PictureWord;
struct Texels {
    Finish* finish;  // not the record itself: a copy of all of it for each pixel costs more than what is read of it
    float3 at(uint2 xy) { return finished(finish, xy); }
};
Texels texelsOf(PictureWord w) {
    const Texels t = { (Finish*)w };
    return t;
}
#else
// A picture an earlier pass stored.
typedef DescriptorHandle<Texture2D<float4>> PictureWord;
struct Texels {
    PictureWord texture;
    float3 at(uint2 xy) { return texture.Load(int3(int2(xy), 0)).rgb; }
};
Texels texelsOf(PictureWord w) {
    const Texels t = { w };
    return t;
}
#endif
struct Stored : IPicture {
    Texels texels;
    float3 linearAt(uint2 xy) { return texels.at(xy); }
    float3 valueAt(uint2 xy) { return finalValue(linearAt(xy)); }
    float3 encodedAt(uint2 xy) { return encodedValue(linearAt(xy)); }
};
struct StoredWide : IPicture {
    Texels texels;
    OutputBlock output;
    float3 linearAt(uint2 xy) { return texels.at(xy); }
    float3 valueAt(uint2 xy) { return float3(0); }  // no conversion to 10 bits asks for it
    float3 encodedAt(uint2 xy) { return outputValue(output, linearAt(xy)); }
};

// ---- RGBA8 into Readback memory -----------------------------------------------------------------------------------

struct Rgba8Push {
    uint* bytes;   // the product: one word a texel, row-major, `width` words a row
    uint width;    // the picture's extent
    uint height;
    uint row0;     // the chunk: rows [row0, row0 + rows)
    uint rows;
    PictureWord picture;
};
[[vk::push_constant]] ConstantBuffer<Rgba8Push> gRgba8;

void rgbaAt(uint3 t) {
    if (t.x >= gRgba8.width || t.y >= gRgba8.rows) return;
    const uint y = gRgba8.row0 + t.y;
    const Stored picture = { texelsOf(gRgba8.picture) };
    gRgba8.bytes[y * gRgba8.width + t.x] = rgba8Word(picture, uint2(t.x, y));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csRgba8(uint3 t : SV_DispatchThreadID) { rgbaAt(t); }

// Each warp writes 128 contiguous bytes to Readback instead of four short runs.
[shader("compute")]
[numthreads(32, 2, 1)]
void csRgba32(uint3 t : SV_DispatchThreadID) { rgbaAt(t); }

// ---- NV12 into Readback memory ------------------------------------------------------------------------------------

struct Nv12Push {
    uint* bytes;     // the product: luma rows `width` bytes apart, then CbCr rows, in whole words
    uint width;      // the even extent
    uint height;
    uint srcWidth;   // the picture's extent
    uint srcHeight;
    VideoRows rows;
    uint pair0;      // the chunk: row pairs [pair0, pair0 + pairs)
    uint pairs;
    uint pitch;      // csPack32: the bytes from one row to the next, a multiple of 4 (csNv12's rows are `width` apart)
    uint pad1;
    [MayBeNull] uint2* cells;  // of a linear plane (row_cells.slang), or null
    float* output;   // csPackWide: the output's block
    PictureWord picture;
};
[[vk::push_constant]] ConstantBuffer<Nv12Push> gNv12;

// One thread per word of a row pair, for any even width.
[shader("compute")]
[numthreads(64, 1, 1)]
void csNv12(uint3 t : SV_DispatchThreadID) {
    if (t.y >= gNv12.pairs) return;  // the local pair index, before the base
    const Stored picture = { texelsOf(gNv12.picture) };
    nv12Word(picture, uint2(gNv12.srcWidth, gNv12.srcHeight), gNv12.rows, gNv12.bytes, gNv12.width, gNv12.height,
             gNv12.pair0 + t.y, t.x);
}

// One thread per 4x2 block, where rows are word-aligned. For widths of 2 mod 4, csNv12 owns the straddling words.
// A linear plane's chunks start at an even pair (its cut's finest chunk), so a group writes one cell whole.
bool blockInside(uint2 t, uint align) {
    return (gNv12.pitch & align) == 0u && t.y < gNv12.pairs && t.x < (gNv12.width + 3u) / 4u;
}
uint cellOf(uint2 group) { return (gNv12.pair0 / 2u + group.y) * ((gNv12.width + 127u) / 128u) + group.x; }

[shader("compute")]
[numthreads(32, 2, 1)]
void csPack32(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    uint4 part = uint4(0u);
    if (blockInside(t.xy, 3u)) {
        const uint stride = gNv12.pitch / 4u, pair = gNv12.pair0 + t.y;
        const Stored picture = { texelsOf(gNv12.picture) };
        const uint3 words = nv12Block(picture, uint2(gNv12.srcWidth, gNv12.srcHeight), gNv12.rows,
                                      gNv12.bytes, stride, gNv12.height * stride, pair, t.x);
        part = cellPart(uint2(t.x, pair), gNv12.width, words);
    }
    closeCell<64>(gNv12.cells, part, thread, cellOf(group.xy));
}

// csPack32 for 10-bit samples (samples10.slang), in groups of eight squares; a chunk starts at a square's first row.
void pack10<P : IPicture, S : IVideo>(P picture, S video, uint2 t, uint2 group, uint2 place, uint thread) {
    const uint stride = gNv12.pitch / 4u, pair = gNv12.pair0 + t.y;
    const bool mine = blockInside(t, 7u);
    Kept42 kept;
    if (mine) {
        const Block42 b = block42(picture, uint2(gNv12.srcWidth, gNv12.srcHeight), video.topLeft(), t.x * 4u, pair * 2u);
        kept = keep42<64>(gNv12.rows, b, video.topLeft(), place, gNv12.bytes, stride, pair, t.x);
    }
    GroupMemoryBarrierWithGroupSync();
    uint4 part = uint4(0u);
    if (mine) {
        const uint2 first = uint2(t.x * 2u, pair) - place * uint2(2u, 1u), whole = uint2(gNv12.width, gNv12.height) / 2u;
        uint2 words[3];
        write42<64>(kept, video.topLeft(), place, int2(first), int2(whole), gNv12.bytes, stride, gNv12.height * stride, pair, t.x, words);
        part = cellPart10(uint2(t.x, pair), gNv12.width, words);
    }
    const uint across = (gNv12.width + 127u) / 128u, row = gNv12.pair0 / 2u + 4u * group.y;
    closeCells<64, 4>(gNv12.cells, part, thread, row * across + group.x, across, (gNv12.height + 3u) / 4u - row);
}
[shader("compute")]
[numthreads(32, 8, 1)]
void csPack10(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 place : SV_GroupThreadID, uint thread : SV_GroupIndex) {
    const Stored picture = { texelsOf(gNv12.picture) };
    const VideoSrgb video = {};
    pack10(picture, video, t.xy, group.xy, place.xy, thread);
}

// csPack10 for the outputs beside sRGB.
[shader("compute")]
[numthreads(32, 8, 1)]
void csPackWide(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 place : SV_GroupThreadID, uint thread : SV_GroupIndex) {
    const VideoOutput video = { { gNv12.output, 0u } };
    const StoredWide picture = { texelsOf(gNv12.picture), video.o };
    pack10(picture, video, t.xy, group.xy, place.xy, thread);
}

// ---- NV12 into an encoder surface's planes ------------------------------------------------------------------------

struct PlanesPush {
    VideoRows rows;
    uint width;      // the even extent (the luma plane's)
    uint height;
    uint srcWidth;   // the picture's extent
    uint srcHeight;
    uint pair0;      // the chunk: row pairs [pair0, pair0 + pairs)
    uint pairs;
    uint2* cells;
    float* output;   // csPlanesWide: the output's block
    PictureWord picture;
    DescriptorHandle<RWTexture2D<float>> luma;     // R8Unorm (csPlanes10: R16Unorm), the even extent
    DescriptorHandle<RWTexture2D<float2>> chroma;  // RG8Unorm (csPlanes10: RG16Unorm), Cb and Cr, half of it
};
[[vk::push_constant]] ConstantBuffer<PlanesPush> gPlanes;

// One thread per 2x2 block.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPlanes(uint3 t : SV_DispatchThreadID) {
    const uint2 block = uint2(t.x, gPlanes.pair0 + t.y);
    uint3 codes = uint3(0u);
    if (t.y < gPlanes.pairs && t.x * 2u < gPlanes.width) {
        const Stored picture = { texelsOf(gPlanes.picture) };
        codes = planesBlock(picture, uint2(gPlanes.srcWidth, gPlanes.srcHeight), gPlanes.rows, gPlanes.luma, gPlanes.chroma, block);
    }
    closePlane(gPlanes.cells, codes, block, gPlanes.width);
}

// csPlanes for 10-bit samples (samples10.slang): a group is a square, and a chunk starts at one's first row.
void planes10<P : IPicture, S : IVideo>(P picture, S video, uint2 t, uint2 place) {
    const bool mine = t.y < gPlanes.pairs && t.x * 2u < gPlanes.width;
    const uint2 block = uint2(t.x, gPlanes.pair0 + t.y);
    ChromaRises rises;
    uint y;
    if (mine) {
        const Block22 b = block22(picture, uint2(gPlanes.srcWidth, gPlanes.srcHeight), video.topLeft(), block);
        rises = keep22(gPlanes.rows, b, video.topLeft(), place, gPlanes.luma, block, y);
    }
    GroupMemoryBarrierWithGroupSync();
    const ChromaPlace at = { video.topLeft(), place, int2(block - place), int2(uint2(gPlanes.width, gPlanes.height) / 2u) };
    uint3 codes = uint3(0u);
    if (mine) codes = write22(rises, at, gPlanes.chroma, block, y);
    closePlane(gPlanes.cells, codes, block, gPlanes.width);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csPlanes10(uint3 t : SV_DispatchThreadID, uint3 place : SV_GroupThreadID) {
    const Stored picture = { texelsOf(gPlanes.picture) };
    const VideoSrgb video = {};
    planes10(picture, video, t.xy, place.xy);
}

// csPlanes10 for the outputs beside sRGB.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPlanesWide(uint3 t : SV_DispatchThreadID, uint3 place : SV_GroupThreadID) {
    const VideoOutput video = { { gPlanes.output, 0u } };
    const StoredWide picture = { texelsOf(gPlanes.picture), video.o };
    planes10(picture, video, t.xy, place.xy);
}
