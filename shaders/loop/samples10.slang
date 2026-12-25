// The samples of the 10-bit surface kinds (output_codes.slang includes this): P010 in words, or in two planes of 16 bits.
//
// A picture of 4:2:0 has one colour for four pixels, and a player spreads it back over them bilinearly, which softens colour
// once more than the mean over four pixels has. So chroma is sharpened by what the spreading takes away, to the first order: a
// sample less an eighth of what its four neighbours have more than it. The picture that is shown then comes nearer to
// the frame's, most of all at the size at which a video is seen (docs/doperpowers/plans/2026-12-24-c12-n4-chroma-for-420.md).
//
// A sample's neighbours are those within its own square of CHROMA_SQUARE px. What lies past the square's edge is guessed from
// the pixels before it. So no pixel is made twice, no sample depends on another group, and every kernel here, whatever its
// groups, writes the same samples. (Chroma sited at the top left reads the picture one column and one row before the square.)
// A work group is one square, or several, and a chunk starts at a multiple of CHROMA_SQUARE rows (outputs.h, kChromaSquare).
static const uint CHROMA_SQUARE = 16u;

// An output: the R'G'B' of a display-linear value, and whether its chroma sits at the block's top left sample or its centre.
interface IVideo {
    float3 encoded(float3 linear);
    bool topLeft();
}
struct VideoSrgb : IVideo {
    float3 encoded(float3 linear) { return encodedValue(linear); }
    bool topLeft() { return false; }
};
struct VideoOutput : IVideo {
    OutputBlock o;
    float3 encoded(float3 linear) { return outputValue(o, linear); }
    bool topLeft() { return asuint(o.at(12u)) != 0u; }
};

// A sample as P010 stores it: ten bits at the top of sixteen.
uint sample10(float v) { return uint(clamp(floor(v + 0.5), 0.0, 1023.0)) << 6; }
uint luma10(VideoRows m, float3 v) { return sample10(rowOf(v, m.yRow)); }
// Cb and Cr of a sum over 4, unrounded.
float2 chromaOf(VideoRows m, float3 sum4) {
    const float3 mean = sum4 * 0.25;
    return float2(rowOf(mean, m.cbRow), rowOf(mean, m.crRow));
}
// What a difference of two values makes of a difference in Cb and Cr.
float2 chromaChange(VideoRows m, float3 d) {
    return float2((d.x * m.cbRow.x + d.y * m.cbRow.y) + d.z * m.cbRow.z, (d.x * m.crRow.x + d.y * m.crRow.y) + d.z * m.crRow.z);
}

// The chroma of the blocks of a group: of 64x8 where it is 128 px wide, and of 8x8 where it is one square.
groupshared float2 wideChroma[512];
groupshared float2 squareChroma[64];
void keepChroma<let ACROSS : uint>(uint2 at, float2 chroma) {
    if (ACROSS == 64u) wideChroma[64u * at.y + at.x] = chroma;
    else squareChroma[8u * at.y + at.x] = chroma;
}
float2 keptChroma<let ACROSS : uint>(int2 at) {
    if (ACROSS == 64u) return wideChroma[64 * at.y + at.x];
    return squareChroma[8 * at.y + at.x];
}
// Where a block lies: in its group, and in the picture, whose first blocks and number of blocks each way these are.
struct ChromaPlace {
    uint2 at;     // among the group's
    int2 first;   // the group's first block, in the picture
    int2 whole;   // the picture's
};
// Of two changes the smaller where they go one way, and none where they don't.
float2 lesserChange(float2 a, float2 b) { return select(a > 0.0, max(min(a, b), 0.0), min(max(a, b), 0.0)); }

// How much more the two neighbours along an axis have than a block's `own` together: `one` is the next block's place, `at`
// the block's number along the axis, in the square and in the picture. Past the picture's edge a player has nothing but the
// edge's own. Past the square's, the change across the block's own two pixels goes on (`rise`, the change over a block's
// width), but no faster than from the block before: nothing is sharpened on an even gradient, so that no square shows in one.
float2 chromaNeighbours<let ACROSS : uint>(ChromaPlace p, int2 one, uint at, float2 own, float2 rise) {
    const int2 block = int2(p.at);
    const bool low = all(p.first + block - one >= 0), high = all(p.first + block + one < p.whole);
    float2 before = float2(0.0), after = float2(0.0);
    if (low && at != 0u) before = keptChroma<ACROSS>(block - one) - own;
    if (high && at != CHROMA_SQUARE / 2u - 1u) after = keptChroma<ACROSS>(block + one) - own;
    if (low && at == 0u) before = lesserChange(-rise, -after);
    if (high && at == CHROMA_SQUARE / 2u - 1u) after = lesserChange(rise, -before);
    return before + after;
}
// What a block keeps for its chroma while its neighbours are made: the change over a block's width across it, and down it.
struct ChromaRises {
    float2 across, down;
};
ChromaRises risesOf(VideoRows m, float3 v[4]) {  // R'G'B' row by row
    return { chromaChange(m, (v[1] + v[3]) - (v[0] + v[2])), chromaChange(m, (v[2] + v[3]) - (v[0] + v[1])) };
}
// The CbCr word of a 2x2 block. One whose neighbours have the same chroma keeps it to the bit.
uint chroma10<let ACROSS : uint>(ChromaRises rises, ChromaPlace p) {
    const float2 own = keptChroma<ACROSS>(int2(p.at));
    const float2 more = chromaNeighbours<ACROSS>(p, int2(1, 0), p.at.x % (CHROMA_SQUARE / 2u), own, rises.across)
                      + chromaNeighbours<ACROSS>(p, int2(0, 1), p.at.y % (CHROMA_SQUARE / 2u), own, rises.down);
    const float2 sharp = own - more * 0.125;
    return sample10(sharp.x) | (sample10(sharp.y) << 16);
}

// ---- In words

// The texels of a 4x2 block, encoded, row by row, and the sum over 4 that each of its two chroma samples is made of.
struct Block42 {
    float3 v[8];
    float3 sum[2];
};
// The sum, over 4, of the values about column i of the middle one of three rows, weighted 1 2 1 each way: chroma at the
// place of a 2x2 block's top left sample. In this order: across each row (left + right) + 2 middle, then the rows likewise.
float3 across(float3 left, float3 middle, float3 right) { return (left + right) + 2.0 * middle; }
float3 sited(float3 above, float3 middle, float3 below) { return ((above + below) + 2.0 * middle) * 0.25; }

// The block at (x, y). At the top left, chroma reads the column and the row before it too.
Block42 block42<P : IPicture>(P picture, uint2 source, bool topLeft, uint x, uint y) {
    Block42 b;
    if (topLeft) {
        float3 v[3][5];
        for (uint j = 0; j < 3; ++j)
            for (uint i = 0; i < 5; ++i) v[j][i] = paddedEncoded(picture, source, max(x + i, 1u) - 1u, max(y + j, 1u) - 1u);
        for (uint k = 0; k < 8; ++k) b.v[k] = v[1u + (k >> 2)][1u + (k & 3u)];
        for (uint i = 0; i < 2; ++i) {
            const uint c = 2u * i;
            b.sum[i] = sited(across(v[0][c], v[0][c + 1u], v[0][c + 2u]), across(v[1][c], v[1][c + 1u], v[1][c + 2u]),
                             across(v[2][c], v[2][c + 1u], v[2][c + 2u]));
        }
        return b;
    }
    for (uint k = 0; k < 8; ++k) b.v[k] = paddedEncoded(picture, source, x + (k & 3u), y + (k >> 2));
    for (uint i = 0; i < 2; ++i) b.sum[i] = (b.v[2u * i] + b.v[2u * i + 4u]) + (b.v[2u * i + 1u] + b.v[2u * i + 5u]);
    return b;
}
// The same where every texel that it reads has the one value.
Block42 flat42(float3 v) {
    Block42 b;
    for (uint k = 0; k < 8; ++k) b.v[k] = v;
    b.sum[0] = b.sum[1] = (v + v) + (v + v);
    return b;
}
// Block t of row pair p has four luma words and two CbCr words, in rows `stride` words apart, the CbCr rows from word `chroma`.
// Before the group's barrier: its luma, and its two chroma samples for their neighbours. So that little is held over the
// barrier, only what this returns. `place`: the block's, in 4x2 blocks of the group.
struct Kept42 {
    uint2 top, bottom;  // its luma words
    ChromaRises rises[2];
};
Kept42 keep42<let ACROSS : uint>(VideoRows m, Block42 b, uint2 place, uint* bytes, uint stride, uint p, uint t) {
    Kept42 k;
    for (uint i = 0; i < 2; ++i) {
        const float3 v[4] = { b.v[2u * i], b.v[2u * i + 1u], b.v[2u * i + 4u], b.v[2u * i + 5u] };
        k.top[i] = luma10(m, v[0]) | (luma10(m, v[1]) << 16);
        k.bottom[i] = luma10(m, v[2]) | (luma10(m, v[3]) << 16);
        k.rises[i] = risesOf(m, v);
        const uint to = t * 2u + i;
        bytes[2u * p * stride + to] = k.top[i];
        bytes[(2u * p + 1u) * stride + to] = k.bottom[i];
        keepChroma<ACROSS>(uint2(2u * place.x + i, place.y), chromaOf(m, b.sum[i]));
    }
    return k;
}
// After it: its CbCr words. Returns all of them, the top, the bottom and the CbCr ones. `first` and `whole` as ChromaPlace has them.
void write42<let ACROSS : uint>(Kept42 k, uint2 place, int2 first, int2 whole, uint* bytes, uint stride, uint chroma, uint p,
                                uint t, out uint2 words[3]) {
    words[0] = k.top;
    words[1] = k.bottom;
    for (uint i = 0; i < 2; ++i) {
        const ChromaPlace at = { uint2(2u * place.x + i, place.y), first, whole };
        words[2][i] = chroma10<ACROSS>(k.rises[i], at);
        bytes[chroma + p * stride + t * 2u + i] = words[2][i];
    }
}

// ---- In planes

// The texels of a 2x2 block, row by row, and the sum over 4 of its chroma sample, as block42 makes them.
struct Block22 {
    float3 v[4];
    float3 sum;
};
Block22 block22<P : IPicture>(P picture, uint2 source, bool topLeft, uint2 block) {
    Block22 b;
    const uint x = block.x * 2u, y = block.y * 2u;
    if (topLeft) {
        float3 rows[3];
        for (uint j = 0; j < 3; ++j) {
            float3 v[3];
            for (uint i = 0; i < 3; ++i) v[i] = paddedEncoded(picture, source, max(x + i, 1u) - 1u, max(y + j, 1u) - 1u);
            rows[j] = across(v[0], v[1], v[2]);
            if (j > 0u) b.v[2u * j - 2u] = v[1], b.v[2u * j - 1u] = v[2];
        }
        b.sum = sited(rows[0], rows[1], rows[2]);
        return b;
    }
    for (uint k = 0; k < 4; ++k) b.v[k] = paddedEncoded(picture, source, x + (k & 1u), y + (k >> 1u));
    b.sum = (b.v[0] + b.v[2]) + (b.v[1] + b.v[3]);
    return b;
}
Block22 flat22(float3 v) {
    Block22 b;
    for (uint k = 0; k < 4; ++k) b.v[k] = v;
    b.sum = (v + v) + (v + v);
    return b;
}
// A 16-bit sample as its normalized format holds it, to a rounding or two of binary32: 1/200 of a step of the format's
// 65535 at most, so the store's own rounding gives the sample back.
float unorm16Value(uint stored) { return float(stored) * (1.0 / 65535.0); }
float2 unorm16Pair(uint cc) { return float2(unorm16Value(cc & 0xffffu), unorm16Value(cc >> 16)); }
// Before the group's barrier, and after it, as keep42 and write42.
ChromaRises keep22(VideoRows m, Block22 b, uint2 place, RWTexture2D<float> luma, uint2 block) {
    for (uint k = 0; k < 4; ++k) luma[block * 2u + uint2(k & 1u, k >> 1u)] = unorm16Value(luma10(m, b.v[k]));
    keepChroma<8>(place, chromaOf(m, b.sum));
    return risesOf(m, b.v);
}
void write22(ChromaRises rises, ChromaPlace place, RWTexture2D<float2> chroma, uint2 block) {
    chroma[block] = unorm16Pair(chroma10<8>(rises, place));
}
