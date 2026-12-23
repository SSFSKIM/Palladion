// The output kinds' arithmetic and the cut of NV12 into rows and words (outputs.slang says what each kind writes and why
// each rounding is pinned), written over where a texel's display-linear value comes from. outputs.slang gives them a
// stored picture; a kernel that computes the picture itself gives them its own and so writes the same bytes. The one
// copy: a kernel of an output kind includes this file and repeats none of it. Only in a module with NO_CONTRACT.
import palladion.graph.forms;

// The display-linear value of a texel inside the picture.
interface IPicture {
    uint3 codeAt(uint2 xy);  // finalCode of the display-linear picture there
    uint lumaAt(VideoRows m, uint2 xy, float3 value);  // lumaCode of `value`, codeValue of codeAt there
}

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
float3 codeValue(uint3 c) { return float3(unorm8Value(c.x), unorm8Value(c.y), unorm8Value(c.z)); }
float3 finalValue(float3 lin) { return codeValue(finalCode(lin)); }

// The word of csRgba8's product: R, G, B, 255.
uint rgba8Word<P : IPicture>(P picture, uint2 xy) {
    const uint3 c = picture.codeAt(xy);
    return c.x | (c.y << 8) | (c.z << 16) | (255u << 24);
}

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
float3 paddedValue<P : IPicture>(P picture, uint2 source, uint x, uint y) {
    return codeValue(picture.codeAt(min(uint2(x, y), source - 1u)));
}

uint paddedLuma<P : IPicture>(P picture, VideoRows m, uint2 source, uint x, uint y, float3 value) {
    return picture.lumaAt(m, min(uint2(x, y), source - 1u), value);
}

// ---- NV12 in words ------------------------------------------------------------------------------------------------

// The CbCr pair of the 2x2 block whose top-left luma sample is (x, y), summed as csBuffer sums it: (a0 + b0) + (a1 + b1),
// a the top row and b the bottom, 0 the left column.
uint2 nv12Chroma<P : IPicture>(P picture, uint2 source, VideoRows m, uint x, uint y) {
    float3 sum = float3(0, 0, 0);
    for (uint i = 0; i < 2; ++i) {
        float3 a = paddedValue(picture, source, x + i, y), b = paddedValue(picture, source, x + i, y + 1u);
        sum += a + b;
    }
    return chromaCode(m, sum);
}

// Word t of row pair p of the NV12 of the even extent (w, h), its rows w bytes apart, for any even w. t below w / 2: the
// pair's luma words (its two rows hold w / 2 words, word-aligned, as w is even); past it, the CbCr words the pair owns,
// those whose first byte is in its CbCr row. A CbCr word starts at an even byte of the plane (the plane starts at w * h,
// a multiple of 4), so it holds two whole pairs.
void nv12Word<P : IPicture>(P picture, uint2 source, VideoRows m, uint* bytes, uint w, uint h, uint p, uint t) {
    const uint lumaWords = w / 2u;
    const uint plane = w * h;
    if (t < lumaWords) {
        const uint word = p * lumaWords + t;
        uint v = 0;
        for (uint k = 0; k < 4; ++k) {
            const uint b = word * 4u + k;
            v |= lumaCode(m, paddedValue(picture, source, b % w, b / w)) << (8u * k);
        }
        bytes[word] = v;
        return;
    }
    // CbCr: the words of row p, [ceil((plane + p w) / 4), ceil((plane + (p + 1) w) / 4)).
    const uint first = (plane + p * w + 3u) / 4u, end = (plane + (p + 1u) * w + 3u) / 4u;
    const uint word = first + (t - lumaWords);
    if (word >= end) return;
    const uint total = plane + plane / 2u;  // the NV12 bytes; past them the last word's tail is zero
    uint v = 0;
    for (uint k = 0; k < 4; k += 2) {
        const uint b = word * 4u + k;
        if (b >= total) break;
        const uint c = b - plane, row = c / w, col = c % w;  // col is even: a Cb, then its Cr
        const uint2 cc = nv12Chroma(picture, source, m, col, row * 2u);
        v |= (cc.x | (cc.y << 8)) << (8u * k);
    }
    bytes[word] = v;
}

// Rows of whole words, `stride` words apart, the CbCr rows from word `chroma`: block t of row pair p, 4x2 texels, owns
// exactly two luma words and one CbCr word. Codes each texel once, keeping nv12Chroma's column-first sum.
// Where rows are padded, a width of 2 mod 4 has a last block too, whose last two columns repeat the edge's.
void nv12Block<P : IPicture>(P picture, uint2 source, VideoRows m, uint* bytes, uint stride, uint chroma, uint p, uint t) {
    uint top = 0, bottom = 0, uv = 0;
    for (uint i = 0; i < 4; i += 2) {
        const uint x = t * 4u + i, y = p * 2u;
        const float3 a = paddedValue(picture, source, x, y), b = paddedValue(picture, source, x, y + 1u);
        const float3 c = paddedValue(picture, source, x + 1u, y), d = paddedValue(picture, source, x + 1u, y + 1u);
        const uint2 cc = chromaCode(m, (a + b) + (c + d));
        top |= (paddedLuma(picture, m, source, x, y, a) | (paddedLuma(picture, m, source, x + 1u, y, c) << 8)) << (8u * i);
        bottom |= (paddedLuma(picture, m, source, x, y + 1u, b) | (paddedLuma(picture, m, source, x + 1u, y + 1u, d) << 8)) << (8u * i);
        uv |= (cc.x | (cc.y << 8)) << (8u * i);
    }
    bytes[2u * p * stride + t] = top;
    bytes[(2u * p + 1u) * stride + t] = bottom;
    bytes[chroma + p * stride + t] = uv;
}

// nv12Block where its eight texels have the one display-linear value.
void nv12Flat(float3 linear, VideoRows m, uint* bytes, uint stride, uint chroma, uint p, uint t) {
    const float3 v = finalValue(linear);
    const uint2 cc = chromaCode(m, (v + v) + (v + v));
    const uint y = lumaCode(m, v) * 0x01010101u;
    bytes[2u * p * stride + t] = y;
    bytes[(2u * p + 1u) * stride + t] = y;
    bytes[chroma + p * stride + t] = (cc.x | (cc.y << 8)) * 0x00010001u;
}

// ---- NV12 in planes -----------------------------------------------------------------------------------------------

// The 2x2 block (bx, by): four luma samples and one CbCr pair, summed as csPlanes sums them (row by row). Each code is
// stored as the value the 8-bit format holds (unorm8Value), so the store has nothing to round.
void planesBlock<P : IPicture>(P picture, uint2 source, VideoRows m, RWTexture2D<float> luma,
                               RWTexture2D<float2> chroma, uint2 block) {
    float3 sum = float3(0, 0, 0);
    for (uint j = 0; j < 2; ++j)
        for (uint i = 0; i < 2; ++i) {
            const uint2 at = block * 2u + uint2(i, j);
            float3 c = paddedValue(picture, source, at.x, at.y);
            luma[at] = unorm8Value(lumaCode(m, c));
            sum += c;
        }
    const uint2 cc = chromaCode(m, sum);
    chroma[block] = float2(unorm8Value(cc.x), unorm8Value(cc.y));
}

// planesBlock's CbCr pair alone, of a picture whose texels are at hand.
void planesChroma<P : IPicture>(P picture, uint2 source, VideoRows m, RWTexture2D<float2> chroma, uint2 block) {
    float3 sum = float3(0, 0, 0);
    for (uint k = 0; k < 4; ++k) sum += paddedValue(picture, source, block.x * 2u + (k & 1u), block.y * 2u + (k >> 1u));
    const uint2 cc = chromaCode(m, sum);
    chroma[block] = float2(unorm8Value(cc.x), unorm8Value(cc.y));
}

// planesBlock where its four texels have the one display-linear value.
void planesFlat(float3 linear, VideoRows m, RWTexture2D<float> luma, RWTexture2D<float2> chroma, uint2 block) {
    const float3 v = finalValue(linear);
    const float y = unorm8Value(lumaCode(m, v));
    for (uint k = 0; k < 4; ++k) luma[block * 2u + uint2(k & 1u, k >> 1u)] = y;
    const uint2 cc = chromaCode(m, ((v + v) + v) + v);
    chroma[block] = float2(unorm8Value(cc.x), unorm8Value(cc.y));
}
