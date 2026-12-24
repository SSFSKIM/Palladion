// The samples of the 10-bit surface kinds (output_codes.slang includes this): P010 in words, or in two planes of 16 bits.
//
// A picture of 4:2:0 has one colour for four pixels, and a player spreads it back over them, so where colours meet, a pixel
// is shown with colour that isn't its own. Its light is then not its own either, unless its luma allows for that: here luma
// is the value with which the pixel is as bright as the frame has it, once the player has put the spread colour to it.
// Beside the frame's own luma, the error in brightness falls to a third or a fifth where every pixel has a colour of its own
// (docs/doperpowers/plans/2026-12-24-c12-n4-luma-for-420.md).
//
// The spread colour of a pixel is taken from the 2x2 blocks about it, within its own square of LUMA_SQUARE px alone: the colour
// of a block past the square's edge is guessed from the pixels before it. So no pixel is made twice, no sample depends on
// anything outside its square, and every kernel here, whatever its groups, writes the same samples. A work group is one square,
// or several, and a chunk starts at a multiple of LUMA_SQUARE rows (outputs.h, kLumaSquare).
static const uint LUMA_SQUARE = 16u;
static const uint LIGHT_STEPS = 256u;

// An output, and how a pixel of it is seen: the R'G'B' of a display-linear value; whether its chroma sits at the block's top
// left sample, or at its centre; how much of red's and of blue's distance from luma green's makes up for (the matrix's Kr / Kg
// and Kb / Kg, since the three, weighted, add up to 0); and the brightness of R'G'B', the output's own encoding of its light,
// whose weights are the display's.
interface IShown {
    float3 encoded(float3 linear);
    bool topLeft();
    float2 shares();
    float brightness(float3 v);
}
struct ShownSrgb : IShown {
    float3 encoded(float3 linear) { return encodedValue(linear); }
    bool topLeft() { return false; }
    float2 shares() { return float2(0.2972595078, 0.1009507830); }
    // The light of an encoded value by a cubic, no lookup: two brightnesses are only ever compared, and beside the exact light
    // that moves a sample by a tenth of a code on a film's frames. Fitted for the least error in the encoding, 4.6 codes of
    // the value, the same way for both.
    float brightness(float3 v) {
        const float3 c = clamp(v, float3(0.0), float3(1.0));
        const float3 l = c * (c * (c * 0.446091011 + 0.514395401) + 0.0514991772);
        return srgbValue((l.x * 0.2126 + l.y * 0.7152) + l.z * 0.0722);
    }
};
struct ShownOutput : IShown {
    OutputBlock o;
    float3 encoded(float3 linear) { return outputValue(o, linear); }
    bool topLeft() { return asuint(o.at(12u)) != 0u; }
    float2 shares() { return float2(o.at(16u), o.at(17u)); }
    float light(uint knots, float v) {
        const float t = clamp(v, 0.0, 1.0) * float(LIGHT_STEPS);
        const uint i = min(uint(t), LIGHT_STEPS - 1u);
        const float a = o.at(knots + i), b = o.at(knots + i + 1u);
        return a + (b - a) * (t - float(i));
    }
    float brightness(float3 v) {
        const uint knots = OUTPUT_SEGMENTS + 2u * asuint(o.at(11u));
        float3 l;
        for (uint i = 0; i < 3; ++i) l[i] = light(knots, v[i]);
        return curveValue(o, (l.x * o.at(13u) + l.y * o.at(14u)) + l.z * o.at(15u));
    }
};

// A sample as P010 stores it: ten bits at the top of sixteen.
uint sample10(float v, float least, float most) { return uint(clamp(floor(v + 0.5), least, most)) << 6; }
uint chroma10(VideoRows m, float3 sum4) {
    const float3 m4 = sum4 * 0.25;
    return sample10(rowOf(m4, m.cbRow), 0.0, 1023.0) | (sample10(rowOf(m4, m.crRow), 0.0, 1023.0) << 16);
}
// Red's and blue's distances from luma.
float2 colourOf(VideoRows m, float3 v) {
    const float y = ((v.x * m.yRow.x + v.y * m.yRow.y) + v.z * m.yRow.z) * (1.0 / 876.0);
    return float2(v.x - y, v.z - y);
}

// The colours of the blocks of a group: of 64x8 where it is 128 px wide, and of 8x8 where it is one square.
groupshared float2 wideColours[512];
groupshared float2 squareColours[64];
void keepColour<let ACROSS : uint>(uint2 at, float2 colour) {
    if (ACROSS == 64u) wideColours[64u * at.y + at.x] = colour;
    else squareColours[8u * at.y + at.x] = colour;
}
float2 keptColour<let ACROSS : uint>(uint2 at) {
    if (ACROSS == 64u) return wideColours[64u * at.y + at.x];
    return squareColours[8u * at.y + at.x];
}
// Where a block lies: in its group, and in the picture, whose first blocks and number of blocks each way these are.
struct Place {
    uint2 at;     // among the group's
    int2 first;   // the group's first block, in the picture
    int2 whole;   // the picture's
    bool holds(int2 b) { return all(b + first >= 0) && all(b + first < whole); }
};
bool inSquare(int2 at, int2 other) { return all((other ^ at) < int(LUMA_SQUARE / 2u) && other >= 0); }
// Of two changes the smaller where they go one way, and none where they don't.
float2 lesser(float2 a, float2 b) { return select(a > 0.0, max(min(a, b), 0.0), min(max(a, b), 0.0)); }

// The colours of the nine blocks about one, row by row. Those past the group's edge hold anything, and nobody asks for them.
struct About {
    float2 colour[9];
    float2 at(int2 way) { return colour[4 + way.x + 3 * way.y]; }
};
About about<let ACROSS : uint>(uint2 at) {
    About a;
    for (int k = 0; k < 9; ++k) a.colour[k] = keptColour<ACROSS>(uint2(clamp(int2(at) + int2(k % 3, k / 3) - 1, int2(0), int2(int(ACROSS) - 1, 7))));
    return a;
}

// How far the colour of the next block along an axis is from this one's, `own`: `way` is one block on the pixel's side.
// Past the picture's edge a player has nothing but the edge's own. Past the square's, the change across this block's own two
// pixels (`rise`, from the other to this one) goes on, but no faster than from the block before: exact on an even
// gradient, so that no square shows in one, and nothing past an edge that lies whole within the block.
float2 changeTo(Place p, About near, float2 own, int2 way, float2 rise) {
    const int2 at = int2(p.at), next = at + way;
    const float2 guess = p.holds(at - way) ? lesser(2.0 * rise, own - near.at(-way)) : float2(0.0);
    return !p.holds(next) ? float2(0.0) : inSquare(at, next) ? near.at(way) - own : guess;
}

// The luma samples of a 2x2 block, `v` its R'G'B' row by row: the frame's own, and what its brightness lacks once the colour is
// spread. The encoding of light rises no faster than luma (it is a mean of the three channels of the kind whose slope is at
// most 1, and 1 on grey), so that doesn't go too far. A pixel whose colour is spread to itself unchanged keeps its luma to the bit.
uint4 luma10<let ACROSS : uint, S : IShown>(S shown, VideoRows m, float3 v[4], Place p) {
    const bool topLeft = shown.topLeft();
    const About near = about<ACROSS>(p.at);
    const float2 own = near.at(int2(0));
    float2 colour[4];
    for (uint k = 0; k < 4; ++k) colour[k] = colourOf(m, v[k]);
    float2 off[4];  // how far the colour that each is shown with is from its own
    [ForceUnroll]
    for (uint k = 0; k < 4; ++k) {
        const uint2 corner = uint2(k & 1u, k >> 1u);
        const int2 way = int2(topLeft || corner.x != 0u ? 1 : -1, topLeft || corner.y != 0u ? 1 : -1), both = int2(p.at) + way;
        const float2 w = topLeft ? float2(corner) * 0.5 : float2(0.25);
        const float2 side = changeTo(p, near, own, int2(way.x, 0), colour[k] - colour[k ^ 1u]);
        const float2 above = changeTo(p, near, own, int2(0, way.y), colour[k] - colour[k ^ 2u]);
        const float2 past = p.holds(both) && inSquare(int2(p.at), both) ? near.at(way) - own : side + above;
        const float2 spread = own + ((side * (w.x * (1.0 - w.y)) + above * ((1.0 - w.x) * w.y)) + past * (w.x * w.y));
        off[k] = spread - colour[k];
    }
    const float2 share = shown.shares();
    uint4 samples;
    for (uint k = 0; k < 4; ++k) {
        float more = 0.0;
        if (any(off[k] != 0.0)) {
            const float3 with = float3(v[k].x + off[k].x, v[k].y - (off[k].x * share.x + off[k].y * share.y), v[k].z + off[k].y);
            for (uint i = 0; i < 2; ++i) more = shown.brightness(i == 0u ? v[k] : with) - more;  // one place that reads the tables, for the compiler's sake
            more = -more;
        }
        samples[k] = sample10(rowOf(v[k], m.yRow) + more * 876.0, 64.0, 940.0);
    }
    return samples;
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
// Before the group's barrier: the block's two colours, for its neighbours. `place`: the block's, in 4x2 blocks of the group.
void keep42<let ACROSS : uint>(VideoRows m, Block42 b, uint2 place) {
    for (uint i = 0; i < 2; ++i) keepColour<ACROSS>(uint2(2u * place.x + i, place.y), colourOf(m, b.sum[i] * 0.25));
}
// After it, `first` and `whole` as Place has them: block t of row pair p, four luma words and two CbCr words, in rows `stride` words apart, the CbCr rows from word
// `chroma`. Returns them: its top, bottom and CbCr ones.
void write42<let ACROSS : uint, S : IShown>(S shown, VideoRows m, Block42 b, uint2 place, int2 first, int2 whole, uint* bytes,
                                            uint stride, uint chroma, uint p, uint t, out uint2 words[3]) {
    for (uint i = 0; i < 2; ++i) {
        const Place at = { uint2(2u * place.x + i, place.y), first, whole };
        const float3 v[4] = { b.v[2u * i], b.v[2u * i + 1u], b.v[2u * i + 4u], b.v[2u * i + 5u] };
        const uint4 s = luma10<ACROSS>(shown, m, v, at);
        words[0][i] = s[0] | (s[1] << 16);
        words[1][i] = s[2] | (s[3] << 16);
        words[2][i] = chroma10(m, b.sum[i]);
        const uint to = t * 2u + i;
        bytes[2u * p * stride + to] = words[0][i];
        bytes[(2u * p + 1u) * stride + to] = words[1][i];
        bytes[chroma + p * stride + to] = words[2][i];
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
// After the group's barrier, its colour being kept at `place.at` before it.
void write22<S : IShown>(S shown, VideoRows m, Block22 b, Place place, RWTexture2D<float> luma,
                         RWTexture2D<float2> chroma, uint2 block) {
    const uint4 s = luma10<8>(shown, m, b.v, place);
    for (uint k = 0; k < 4; ++k) luma[block * 2u + uint2(k & 1u, k >> 1u)] = unorm16Value(s[k]);
    chroma[block] = unorm16Pair(chroma10(m, b.sum));
}
