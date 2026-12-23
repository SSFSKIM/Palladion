// The output kinds' arithmetic and the cut of NV12 into rows and words (outputs.slang says what each kind writes and why
// each rounding is pinned), written over where a texel's display-linear value comes from. outputs.slang gives them a
// stored picture; a kernel that computes the picture itself gives them its own and so writes the same bytes. The one
// copy: a kernel of an output kind includes this file and repeats none of it. Only in a module with NO_CONTRACT.
import palladion.graph.forms;

// A texel inside the picture: its display-linear value, and what the conversions take of it, finalValue and encodedValue of
// that, which a picture that has them at hand returns as they are.
interface IPicture {
    float3 linearAt(uint2 xy);
    float3 valueAt(uint2 xy);
    float3 encodedAt(uint2 xy);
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
float3 finalValue(float3 lin) {
    const uint3 c = finalCode(lin);
    return float3(unorm8Value(c.x), unorm8Value(c.y), unorm8Value(c.z));
}

// The word of csRgba8's product: R, G, B, 255.
uint rgba8Word<P : IPicture>(P picture, uint2 xy) {
    const uint3 c = finalCode(picture.linearAt(xy));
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
    return picture.valueAt(min(uint2(x, y), source - 1u));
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
// Returns the three words.
uint3 nv12Block<P : IPicture>(P picture, uint2 source, VideoRows m, uint* bytes, uint stride, uint chroma, uint p, uint t) {
    uint top = 0, bottom = 0, uv = 0;
    for (uint i = 0; i < 4; i += 2) {
        const uint x = t * 4u + i, y = p * 2u;
        const float3 a = paddedValue(picture, source, x, y), b = paddedValue(picture, source, x, y + 1u);
        const float3 c = paddedValue(picture, source, x + 1u, y), d = paddedValue(picture, source, x + 1u, y + 1u);
        const uint2 cc = chromaCode(m, (a + b) + (c + d));
        top |= (lumaCode(m, a) | (lumaCode(m, c) << 8)) << (8u * i);
        bottom |= (lumaCode(m, b) | (lumaCode(m, d) << 8)) << (8u * i);
        uv |= (cc.x | (cc.y << 8)) << (8u * i);
    }
    bytes[2u * p * stride + t] = top;
    bytes[(2u * p + 1u) * stride + t] = bottom;
    bytes[chroma + p * stride + t] = uv;
    return uint3(top, bottom, uv);
}

// nv12Block where its eight texels have the one display-linear value.
uint3 nv12Flat(float3 linear, VideoRows m, uint* bytes, uint stride, uint chroma, uint p, uint t) {
    const float3 v = finalValue(linear);
    const uint2 cc = chromaCode(m, (v + v) + (v + v));
    const uint y = lumaCode(m, v) * 0x01010101u;
    bytes[2u * p * stride + t] = y;
    bytes[(2u * p + 1u) * stride + t] = y;
    const uint uv = (cc.x | (cc.y << 8)) * 0x00010001u;
    bytes[chroma + p * stride + t] = uv;
    return uint3(y, y, uv);
}

// ---- 10-bit samples in words ----------------------------------------------------------------------------------------

#include "srgb_segments.slang"

// The sRGB encoding of a display-linear channel, unrounded: the picture has more than 8 bits, and a code between would take
// them. By a table of straight segments, 32 between each power of two and the next (srgb_segments.py), since pow is the
// driver's: a product and a sum, so every device gives the same value, below the curve by 2.4e-5 at most, 0.02 of a code.
// Below 0 (and -0, and NaN) 0, above 1 the end of the last segment; the first one's law holds from 0 on.
float srgbValue(float x) {
    const float v = x > 0.0 ? min(x, 1.0) : 0.0;
    const int at = int(asuint(v) >> 18) - kSrgbSegmentFirst;
    const uint i = uint(clamp(at, 0, kSrgbSegments - 1));
    return v * asfloat(kSrgbSegment[2u * i]) + asfloat(kSrgbSegment[2u * i + 1u]);
}
float3 encodedValue(float3 lin) { return float3(srgbValue(lin.x), srgbValue(lin.y), srgbValue(lin.z)); }
float3 paddedEncoded<P : IPicture>(P picture, uint2 source, uint x, uint y) {
    return picture.encodedAt(min(uint2(x, y), source - 1u));
}
// A sample as P010 stores it: ten bits at the top of sixteen.
uint sample10(float v) { return uint(clamp(floor(v + 0.5), 0.0, 1023.0)) << 6; }
uint luma10(VideoRows m, float3 c) { return sample10(rowOf(c, m.yRow)); }
uint chroma10(VideoRows m, float3 sum4) {
    const float3 m4 = sum4 * 0.25;
    return sample10(rowOf(m4, m.cbRow)) | (sample10(rowOf(m4, m.crRow)) << 16);
}

// nv12Block for them: block t owns four luma words and two CbCr words. `words`: its top, bottom and CbCr ones.
void p010Block<P : IPicture>(P picture, uint2 source, VideoRows m, uint* bytes, uint stride, uint chroma, uint p, uint t,
                             out uint2 words[3]) {
    for (uint i = 0; i < 2; ++i) {
        const uint x = t * 4u + i * 2u, y = p * 2u, at = t * 2u + i;
        const float3 a = paddedEncoded(picture, source, x, y), b = paddedEncoded(picture, source, x, y + 1u);
        const float3 c = paddedEncoded(picture, source, x + 1u, y), d = paddedEncoded(picture, source, x + 1u, y + 1u);
        words[0][i] = luma10(m, a) | (luma10(m, c) << 16);
        words[1][i] = luma10(m, b) | (luma10(m, d) << 16);
        words[2][i] = chroma10(m, (a + b) + (c + d));
        bytes[y * stride + at] = words[0][i];
        bytes[(y + 1u) * stride + at] = words[1][i];
        bytes[chroma + p * stride + at] = words[2][i];
    }
}

// p010Block where its eight texels have the one encoded value.
void p010Flat(float3 v, VideoRows m, uint* bytes, uint stride, uint chroma, uint p, uint t, out uint2 words[3]) {
    const uint y = luma10(m, v) * 0x00010001u, cc = chroma10(m, (v + v) + (v + v));
    words[0] = words[1] = uint2(y);
    words[2] = uint2(cc);
    for (uint i = 0; i < 2; ++i) {
        const uint at = t * 2u + i;
        bytes[2u * p * stride + at] = y;
        bytes[(2u * p + 1u) * stride + at] = y;
        bytes[chroma + p * stride + at] = cc;
    }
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

// planesBlock where its four texels have the one display-linear value.
void planesFlat(float3 linear, VideoRows m, RWTexture2D<float> luma, RWTexture2D<float2> chroma, uint2 block) {
    const float3 v = finalValue(linear);
    const float y = unorm8Value(lumaCode(m, v));
    for (uint k = 0; k < 4; ++k) luma[block * 2u + uint2(k & 1u, k >> 1u)] = y;
    const uint2 cc = chromaCode(m, ((v + v) + v) + v);
    chroma[block] = float2(unorm8Value(cc.x), unorm8Value(cc.y));
}

// A 16-bit sample as its normalized format holds it, to a rounding or two of binary32: 1/200 of a step of the format's
// 65535 at most, so the store's own rounding gives the sample back.
float unorm16Value(uint stored) { return float(stored) * (1.0 / 65535.0); }
float2 unorm16Pair(uint cc) { return float2(unorm16Value(cc & 0xffffu), unorm16Value(cc >> 16)); }

// planesBlock for 10-bit samples: planes of 16-bit texels, summed row by row too.
void planes10Block<P : IPicture>(P picture, uint2 source, VideoRows m, RWTexture2D<float> luma,
                                 RWTexture2D<float2> chroma, uint2 block) {
    float3 sum = float3(0, 0, 0);
    for (uint k = 0; k < 4; ++k) {
        const uint2 at = block * 2u + uint2(k & 1u, k >> 1u);
        const float3 c = paddedEncoded(picture, source, at.x, at.y);
        luma[at] = unorm16Value(luma10(m, c));
        sum += c;
    }
    chroma[block] = unorm16Pair(chroma10(m, sum));
}

// planes10Block where its four texels have the one encoded value.
void planes10Flat(float3 v, VideoRows m, RWTexture2D<float> luma, RWTexture2D<float2> chroma, uint2 block) {
    const float y = unorm16Value(luma10(m, v));
    for (uint k = 0; k < 4; ++k) luma[block * 2u + uint2(k & 1u, k >> 1u)] = y;
    chroma[block] = unorm16Pair(chroma10(m, ((v + v) + v) + v));
}

// ---- The outputs beside sRGB, in 10 bits ------------------------------------------------------------------------------

// What the last step does for the output that a video asked for, as the host wrote it (outputs.h, output_block): words from
// `first` on, the matrix from the picture's primaries to the output's row by row, the largest value the curve takes, the
// number (bits >> 18) of its first segment and how many there are, and whether chroma sits at the top left; then a slope and
// a value at 0 for each segment. So one kernel makes all of them.
struct OutputBlock {
    float* words;
    uint first;
    float at(uint i) { return words[first + i]; }
};
static const uint OUTPUT_SEGMENTS = 16u;  // where they begin

// A channel the matrix can take: 65504 in the place of what is past it, an infinity among them, and 0 of a NaN.
float finite(float x) { return abs(x) <= 65504.0 ? x : x > 0.0 ? 65504.0 : x < 0.0 ? -65504.0 : 0.0; }
// The transfer curve by srgbValue's rule: a product and a sum on the segment that holds the value.
float curveValue(OutputBlock o, float x) {
    const float v = x > 0.0 ? min(x, o.at(9u)) : 0.0;
    const int at = int(asuint(v) >> 18) - asint(o.at(10u));
    const uint i = OUTPUT_SEGMENTS + 2u * uint(clamp(at, 0, asint(o.at(11u)) - 1));
    return v * o.at(i) + o.at(i + 1u);
}
float3 outputValue(OutputBlock o, float3 lin) {
    const float3 c = float3(finite(lin.x), finite(lin.y), finite(lin.z));
    float3 v;
    [ForceUnroll]
    for (uint i = 0; i < 3; ++i) v[i] = curveValue(o, (c.x * o.at(3u * i) + c.y * o.at(3u * i + 1u)) + c.z * o.at(3u * i + 2u));
    return v;
}
bool sitedTopLeft(OutputBlock o) { return asuint(o.at(12u)) != 0u; }

// The sum, over 4, of the values about column i of the middle one of three rows, weighted 1 2 1 each way: chroma at the
// place of a 2x2 block's top left sample. In this order: across each row (left + right) + 2 middle, then the rows likewise.
float3 across(float3 left, float3 middle, float3 right) { return (left + right) + 2.0 * middle; }
float3 sited(float3 above, float3 middle, float3 below) { return ((above + below) + 2.0 * middle) * 0.25; }

// p010Block with chroma sited there: a block's eight texels, and the column and the row before it.
void p010Sited<P : IPicture>(P picture, uint2 source, VideoRows m, uint* bytes, uint stride, uint chroma, uint p, uint t,
                             out uint2 words[3]) {
    float3 v[3][5];
    for (uint j = 0; j < 3; ++j)
        for (uint i = 0; i < 5; ++i) v[j][i] = paddedEncoded(picture, source, max(t * 4u + i, 1u) - 1u, max(p * 2u + j, 1u) - 1u);
    for (uint i = 0; i < 2; ++i) {
        const uint c = 2u * i, at = t * 2u + i;
        float3 rows[3];
        for (uint j = 0; j < 3; ++j) rows[j] = across(v[j][c], v[j][c + 1u], v[j][c + 2u]);
        words[0][i] = luma10(m, v[1][c + 1u]) | (luma10(m, v[1][c + 2u]) << 16);
        words[1][i] = luma10(m, v[2][c + 1u]) | (luma10(m, v[2][c + 2u]) << 16);
        words[2][i] = chroma10(m, sited(rows[0], rows[1], rows[2]));
        bytes[2u * p * stride + at] = words[0][i];
        bytes[(2u * p + 1u) * stride + at] = words[1][i];
        bytes[chroma + p * stride + at] = words[2][i];
    }
}
// The same samples for a 2x2 block of two planes.
void planes10Sited<P : IPicture>(P picture, uint2 source, VideoRows m, RWTexture2D<float> luma, RWTexture2D<float2> chroma,
                                 uint2 block) {
    float3 rows[3];
    for (uint j = 0; j < 3; ++j) {
        float3 v[3];
        for (uint i = 0; i < 3; ++i) v[i] = paddedEncoded(picture, source, max(block.x * 2u + i, 1u) - 1u, max(block.y * 2u + j, 1u) - 1u);
        rows[j] = across(v[0], v[1], v[2]);
        for (uint i = 1; i < 3 && j > 0u; ++i) luma[block * 2u + uint2(i, j) - 1u] = unorm16Value(luma10(m, v[i]));
    }
    chroma[block] = unorm16Pair(chroma10(m, sited(rows[0], rows[1], rows[2])));
}
