// The frame loop's output kinds (C12 N4, the frame loop plan docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md,
// S16): each reads the display-linear picture and writes one form.
//   csRgba8, csRgba32
//              engine.out.rgba8: RGBA8, sRGB-encoded, four bytes a texel (R, G, B, 255), rows 4 * width bytes apart.
//   csNv12, csPack32
//              engine.out.nv12: NV12 of the even extent, luma rows `width` bytes apart, then interleaved CbCr rows, in
//              whole words (a zero tail where the bytes are not a multiple of 4).
//              csPack32 also writes engine.out.surface's linear form: the same bytes with rows `pitch` bytes apart.
//   csPlanes   engine.out.surface: the same NV12 into an encoder surface's two planes (R8 luma, RG8 CbCr at half size).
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
import palladion.graph.forms;

// ---- The sRGB code ------------------------------------------------------------------------------------------------

#include "srgb_thresholds.slang"

// writeFinal's 8-bit code of a display-linear channel (floor(srgbEncode(saturate(lin)) * 255 + 0.5)), decided exactly:
// the number of thresholds at or below it (srgb_thresholds.py: the smallest binary32 of each code under the CPU
// reference's binary64 encode). Comparisons only, no pow, whose rounding is the driver's (pow is an extended instruction
// that NO_CONTRACT does not reach), so every device gives the reference's code: below 0 (and -0, and NaN) 0, above 1
// 255. Eight steps of a search over the 255 thresholds, straight-line; each index is below 255 by construction (after
// the steps above s, c is at most 256 - 2s, so c + s - 1 is at most 254), and the table is a constant of the module.
uint srgbCode(float x) {
    uint c = 0;
    [ForceUnroll]
    for (uint s = 128u; s > 0u; s >>= 1u)
        if (x >= asfloat(kSrgbThreshold[c + s - 1u])) c += s;
    return c;
}
uint3 finalCode(float3 lin) { return uint3(srgbCode(lin.x), srgbCode(lin.y), srgbCode(lin.z)); }
// The R'G'B' a load of that RGBA8 texel gives: code / 255, rounded to nearest (N3's exact form of the conversion).
float3 finalValue(float3 lin) {
    const uint3 c = finalCode(lin);
    return float3(unorm8Value(c.x), unorm8Value(c.y), unorm8Value(c.z));
}

// ---- RGBA8 into Readback memory -----------------------------------------------------------------------------------

struct Rgba8Push {
    uint* bytes;   // the product: one word a texel, row-major, `width` words a row
    uint width;    // the picture's extent
    uint height;
    uint row0;     // the chunk: rows [row0, row0 + rows)
    uint rows;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Rgba8Push> gRgba8;

void rgbaAt(uint3 t) {
    if (t.x >= gRgba8.width || t.y >= gRgba8.rows) return;
    const uint y = gRgba8.row0 + t.y;
    const uint3 c = finalCode(gRgba8.picture.Load(int3(int(t.x), int(y), 0)).rgb);
    gRgba8.bytes[y * gRgba8.width + t.x] = c.x | (c.y << 8) | (c.z << 16) | (255u << 24);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csRgba8(uint3 t : SV_DispatchThreadID) { rgbaAt(t); }

// Each warp writes 128 contiguous bytes to Readback instead of four short runs.
[shader("compute")]
[numthreads(32, 2, 1)]
void csRgba32(uint3 t : SV_DispatchThreadID) { rgbaAt(t); }

// ---- The conversion (shaders/media/convert.slang's codes) -----------------------------------------------------------

// The matrix's rows in codes, as Converter's rows() makes them (kVideoTags: BT.709, limited range): a code is the row
// applied to R'G'B' (rowOf), rounded and clamped to 0..255.
struct VideoRows {
    float4 yRow;
    float4 cbRow;
    float4 crRow;
};
// In binary32, in this order, each product and sum rounded (contraction pinned off; no dot, whose order and fusion are
// the driver's): ((r * row.x + g * row.y) + b * row.z) + row.w. Rounded to an integer by floor(v + 0.5), clamped.
float rowOf(float3 c, float4 row) { return ((c.x * row.x + c.y * row.y) + c.z * row.z) + row.w; }
uint code(float v) { return uint(clamp(floor(v + 0.5), 0.0, 255.0)); }
uint lumaCode(VideoRows m, float3 c) { return code(rowOf(c, m.yRow)); }
uint2 chromaCode(VideoRows m, float3 sum4) {
    float3 m4 = sum4 * 0.25;
    return uint2(code(rowOf(m4, m.cbRow)), code(rowOf(m4, m.crRow)));
}

// The R'G'B' of texel (x, y) of the even extent: the picture's, its last column and row repeated past an odd edge.
float3 paddedValue(Texture2D<float4> picture, uint2 source, uint x, uint y) {
    const uint sx = min(x, source.x - 1u), sy = min(y, source.y - 1u);
    return finalValue(picture.Load(int3(int(sx), int(sy), 0)).rgb);
}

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
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Nv12Push> gNv12;

float3 nv12Texel(uint x, uint y) { return paddedValue(gNv12.picture, uint2(gNv12.srcWidth, gNv12.srcHeight), x, y); }

// The CbCr pair of the 2x2 block whose top-left luma sample is (x, y), summed as csBuffer sums it: (a0 + b0) + (a1 + b1),
// a the top row and b the bottom, 0 the left column.
uint2 nv12Chroma(uint x, uint y) {
    float3 sum = float3(0, 0, 0);
    for (uint i = 0; i < 2; ++i) {
        float3 a = nv12Texel(x + i, y), b = nv12Texel(x + i, y + 1u);
        sum += a + b;
    }
    return chromaCode(gNv12.rows, sum);
}

// One thread per word. x below width / 2: the pair's luma words (its two rows hold width / 2 words, word-aligned, as
// width is even); past it, the CbCr words the pair owns, those whose first byte is in its CbCr row. A CbCr word starts
// at an even byte of the plane (the plane starts at width * height, a multiple of 4), so it holds two whole pairs.
[shader("compute")]
[numthreads(64, 1, 1)]
void csNv12(uint3 t : SV_DispatchThreadID) {
    if (t.y >= gNv12.pairs) return;  // the local pair index, before the base
    const uint w = gNv12.width, h = gNv12.height, p = gNv12.pair0 + t.y;
    const uint lumaWords = w / 2u;
    const uint plane = w * h;
    if (t.x < lumaWords) {
        const uint word = p * lumaWords + t.x;
        uint v = 0;
        for (uint k = 0; k < 4; ++k) {
            const uint b = word * 4u + k;
            v |= lumaCode(gNv12.rows, nv12Texel(b % w, b / w)) << (8u * k);
        }
        gNv12.bytes[word] = v;
        return;
    }
    // CbCr: the words of row p, [ceil((plane + p w) / 4), ceil((plane + (p + 1) w) / 4)).
    const uint first = (plane + p * w + 3u) / 4u, end = (plane + (p + 1u) * w + 3u) / 4u;
    const uint word = first + (t.x - lumaWords);
    if (word >= end) return;
    const uint total = plane + plane / 2u;  // the NV12 bytes; past them the last word's tail is zero
    uint v = 0;
    for (uint k = 0; k < 4; k += 2) {
        const uint b = word * 4u + k;
        if (b >= total) break;
        const uint c = b - plane, row = c / w, col = c % w;  // col is even: a Cb, then its Cr
        const uint2 cc = nv12Chroma(col, row * 2u);
        v |= (cc.x | (cc.y << 8)) << (8u * k);
    }
    gNv12.bytes[word] = v;
}

// For word-aligned rows a 4x2 block owns exactly two luma words and one CbCr word. Code the eight texels
// once, keeping nv12Chroma's column-first sum. For tight rows of 2 mod 4, csNv12 still owns the straddling words; in
// padded rows the last block of such a width repeats the last column into the padding.
[shader("compute")]
[numthreads(32, 2, 1)]
void csPack32(uint3 t : SV_DispatchThreadID) {
    if ((gNv12.pitch & 3u) != 0u || t.y >= gNv12.pairs || t.x >= (gNv12.width + 3u) / 4u) return;
    const uint p = gNv12.pair0 + t.y;
    uint top = 0, bottom = 0, uv = 0;
    for (uint i = 0; i < 4; i += 2) {
        const uint x = t.x * 4u + i, y = p * 2u;
        const float3 a = nv12Texel(x, y), b = nv12Texel(x, y + 1u);
        const float3 c = nv12Texel(x + 1u, y), d = nv12Texel(x + 1u, y + 1u);
        const uint2 cc = chromaCode(gNv12.rows, (a + b) + (c + d));
        top |= (lumaCode(gNv12.rows, a) | (lumaCode(gNv12.rows, c) << 8)) << (8u * i);
        bottom |= (lumaCode(gNv12.rows, b) | (lumaCode(gNv12.rows, d) << 8)) << (8u * i);
        uv |= (cc.x | (cc.y << 8)) << (8u * i);
    }
    const uint stride = gNv12.pitch / 4u;
    gNv12.bytes[2u * p * stride + t.x] = top;
    gNv12.bytes[(2u * p + 1u) * stride + t.x] = bottom;
    gNv12.bytes[(gNv12.height + p) * stride + t.x] = uv;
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
    uint pad0;
    uint pad1;
    DescriptorHandle<Texture2D<float4>> picture;
    DescriptorHandle<RWTexture2D<float>> luma;     // R8Unorm, the even extent
    DescriptorHandle<RWTexture2D<float2>> chroma;  // RG8Unorm (Cb, Cr), half of it
};
[[vk::push_constant]] ConstantBuffer<PlanesPush> gPlanes;

// One thread per 2x2 block: four luma samples and one CbCr pair, summed as csPlanes sums them (row by row). Each code is
// stored as the value the 8-bit format holds (unorm8Value), so the store has nothing to round.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPlanes(uint3 t : SV_DispatchThreadID) {
    if (t.y >= gPlanes.pairs) return;  // the local pair index, before the base
    const uint bx = t.x * 2u, by = (gPlanes.pair0 + t.y) * 2u;
    if (bx >= gPlanes.width) return;
    const uint2 source = uint2(gPlanes.srcWidth, gPlanes.srcHeight);
    float3 sum = float3(0, 0, 0);
    for (uint j = 0; j < 2; ++j)
        for (uint i = 0; i < 2; ++i) {
            float3 c = paddedValue(gPlanes.picture, source, bx + i, by + j);
            gPlanes.luma[uint2(bx + i, by + j)] = unorm8Value(lumaCode(gPlanes.rows, c));
            sum += c;
        }
    const uint2 cc = chromaCode(gPlanes.rows, sum);
    gPlanes.chroma[uint2(t.x, by / 2u)] = float2(unorm8Value(cc.x), unorm8Value(cc.y));
}
