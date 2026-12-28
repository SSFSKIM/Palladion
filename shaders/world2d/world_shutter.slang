// How a tile of 16 x 16 pixels reads a kept picture that moves while the shutter is open (C4). Any kernel with 256 lanes to
// a tile can call it, one layer after another; it has world_read.slang's needs. What the lens has blurred needs none of it:
// its copies are textures, which every pixel reads along its own way (copyAlong). A picture itself has more cells to a
// pixel, and most of its tiles are one colour, which its own form holds in a word and a texture in every cell.
//
// The tile's pixels see nearly the same of a layer, each a little further along, so they share their reads: those lie on a
// grid along the movement, their running sums follow, and the mean over any part of the shutter is the difference of two.
// What a tile reads then grows with the path and not with the path times its pixels, and past kMostReads no more: on a
// longer way they lie further apart. Where a pixel's own reads are fewer, on a path of a pixel or two, each reads for itself.
//
// Such a grid is straight, and a pixel's way through it two of its rows, one for each half. On a way that bends, or that
// differs between the tile's pixels, the shutter is cut into so many pieces that this is no further off than kOff, and each
// has its own grid. The pieces are shorter, so that together they read little more.
#pragma once
#include "world_read.slang"

// With a pixel's parts (world_lay.slang) and the paths this is 31.5 KB of group memory: Metal has 32, and makes no pipeline of a
// kernel with more.
static const uint kReads = 2432u, kRows = 60u, kBlock = 16u, kSums = 256u;
static const float kOff = 0.125f;       // px, times the grain
static const uint kMostReads = 4096u;  // of a layer by a tile, in all its pieces together twice as many. Twice of either takes twice as long, for .2 of a code
#ifdef WORLD_LAYS_NOTHING  // on Metal each kernel holds all that any of its module shares among its lanes: another module leaves this out
groupshared uint2 sRead[1];
groupshared float4 sSum[1];
#else
groupshared uint2 sRead[kReads];    // by row, along the movement: what is seen there; then the sum of those of its block so far
groupshared float4 sSum[kSums];     // by row: of all blocks before each
#endif

uint2 packed4(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }

// Where a pixel's look goes in the middle of the shutter's picture, at a time from 0 to 1.
float2 gone(float2 back, float2 on, float t) { return ((2.0f * t - 1.0f) * (t - 1.0f)) * back + (t * (2.0f * t - 1.0f)) * on; }
float2 along(float2 q, float2 back, float2 on, float t) { return q + gone(back, on, t); }

// What moves: a layer; or the picture of a plane, which world_planes.slang reads.
interface IMoves {
    float2 gains(uint end, float2 q);  // `gain`
    float4 at(float2 q);               // one of many reads, there in the middle's picture
};
struct Layers<let TURNS : bool, let BLURS : bool> : IMoves {
    uint top;
    uint mask;  // of `together`
    float2 gains(uint end, float2 q) { return gain(layerOf(top), end, q); }
    float4 at(float2 q) { return together<TURNS, BLURS, true>(top, mask, q); }
};

// A piece of the shutter, as a pixel sees it: where it looks in the piece's middle, and what it gains to there at its ends.
struct Piece {
    float2 middle, back, on;
    __init(float2 back_, float2 on_, uint which, uint many) {
        const float each = 1.0f / float(many);
        middle = gone(back_, on_, (float(which) + 0.5f) * each);  // beside the pixel; one piece: 0, and the two as they are
        back = gone(back_, on_, float(which) * each) - middle, on = gone(back_, on_, float(which + 1u) * each) - middle;
    }
};
// Into how many pieces the shutter is cut for a tile: 1, 2, 4 or 8.
uint piecesOf<M : IMoves>(M m, float2 corner, float grain) {
    const float2 centre = corner + 7.5f, chord = m.gains(1u, centre) - m.gains(0u, centre), one = m.gains(1u, centre);
    const float2 way = dot(chord, chord) >= 0.25f * dot(one, one) ? chord : one;
    const float len = length(way);
    if (len < 1e-6f) return 1u;
    const float2 side = float2(-way.y, way.x) * (1.0f / len);
    // A row lies in the middle between a half's ends. A bend goes with the square of a piece's length, a way that leaves the
    // tile's with the length.
    float bends = 0.0f, leaves = 0.0f;
    [ForceUnroll] for (uint i = 0u; i < 4u; ++i) {
        const float2 q = centre + float2((i & 1u) != 0u ? 7.5f : -7.5f, (i & 2u) != 0u ? 7.5f : -7.5f);
        const float back = dot(m.gains(0u, q), side), on = dot(m.gains(1u, q), side);
        bends = max(bends, abs(back + on)), leaves = max(leaves, abs(on - back));
    }
    for (uint many = 1u; many < 8u; many *= 2u)
        if (0.25f * (bends / float(many) + leaves) / float(many) <= kOff * grain) return many;
    return 8u;
}

// How long a pixel's way is over the whole shutter, in what is finest of the layer, and so into how many parts it is told
// apart, half of that each at least. The pixels of a tile share their reads where it is longer than kAlone.
float pathIn(uint4* L, float2 q, float grain) { return (length(gain(L, 0u, q)) + length(gain(L, 1u, q))) * (1.0f / grain); }
uint stepsFor(float path) { return path <= 0.6f ? 2u : path <= 2.0f ? 4u : path <= 8.0f ? 8u : 16u; }
static const float kAlone = 2.0f;

struct Path {
    float2 centre, ahead;  // the middle of the tile, and the direction of the movement there
    float s0, r0, ds, dr;  // the grid: along it, and across
    uint cols, rows, blocks, each;  // `each`: reads for a column
    bool shared;           // by the grid; else each pixel reads
    uint steps;            // 2, 4, 8 or 16: into how many parts of the shutter its reads tell it apart
    bool whole;            // its rows are the picture's own (world_planes.slang)
};
#ifdef WORLD_LAYS_NOTHING
groupshared Path sPath[1];
#else
groupshared Path sPath[kHasPlanes ? 1u : 8u];  // of each piece: working one out costs as much as a read or two, so one lane does it for all
#endif
// The same in all of a tile's lanes. `grain`: px, the finest that can be seen of the layer.
Path pathOf<M : IMoves>(M m, float2 corner, float grain, uint which = 0u, uint many = 1u) {
    Path p = {};
    const float2 middle = corner + 7.5f;
    const Piece own = Piece(m.gains(0u, middle), m.gains(1u, middle), which, many);
    p.centre = middle + own.middle;
    const float2 back = own.back, on = own.on, chord = on - back;
    float2 way = dot(chord, chord) >= 0.25f * max(dot(back, back), dot(on, on)) ? chord : dot(on, on) > dot(back, back) ? on : back;
    const float len = length(way);
    p.ahead = len > 1e-6f ? way * (1.0f / len) : float2(1.0f, 0.0f);
    const float2 side = float2(-p.ahead.y, p.ahead.x);
    // Where the movement goes along an axis of the frame, the pixels' own lines can be the rows.
    const float2 axis = abs(side.x) > abs(side.y) ? float2(side.x < 0.0f ? -1.0f : 1.0f, 0.0f) : float2(0.0f, side.y < 0.0f ? -1.0f : 1.0f);
    float most = 0.0f, beyond = 0.0f;
    float2 s = float2(1e9f, -1e9f), r = s;
    [ForceUnroll] for (uint i = 0u; i < 4u; ++i) {
        const float2 beside = float2((i & 1u) != 0u ? 7.5f : -7.5f, (i & 2u) != 0u ? 7.5f : -7.5f), q = middle + beside;
        const Piece at = Piece(m.gains(0u, q), m.gains(1u, q), which, many);
        const float2 o = beside + (at.middle - own.middle), a = o + at.back, b = o + at.on;
        most = max(most, length(a - o) + length(b - o));
        const float3 u = float3(dot(a, p.ahead), dot(o, p.ahead), dot(b, p.ahead)), v = float3(dot(a, side), dot(o, side), dot(b, side));
        s = float2(min(s.x, min(u.x, min(u.y, u.z))), max(s.y, max(u.x, max(u.y, u.z))));
        const float v0 = 0.5f * (v.x + v.y), v1 = 0.5f * (v.y + v.z);  // a pixel looks along the middles of its path's halves
        r = float2(min(r.x, min(v0, v1)), max(r.y, max(v0, v1)));
        beyond = max(beyond, max(abs(v0 - dot(beside, axis)), abs(v1 - dot(beside, axis))));
    }
    const float wide = r.y - r.x, long_ = s.y - s.x, path = float(many) * most / grain;  // of the whole shutter
    // Half a grain apart; a whole one where the pixels' own lines are the rows, as in a pan along an axis.
    const bool rows = many == 1u && grain == 1.0f && beyond < 0.0625f;
    p.dr = rows ? 1.0f : 0.5f * grain * clamp(path / 32.0f, 1.0f, 1.5f);
    p.ds = grain * max(path / 24.0f, 0.5f);
    p.dr = max(p.dr, wide / float(kRows - 5u));
    // The grid's places are the frame's: tiles that see a layer go the same way read it in the same places, so that where
    // those lie apart no tile differs from the next.
    const float across = dot(p.centre, side), at = dot(p.centre, p.ahead);
    p.r0 = rows ? floor(r.x - 0.5f - 0.999f) + 0.5f : floor((across + r.x) / p.dr - 0.999f) * p.dr - across;
    p.rows = uint(ceil((r.y - p.r0) / p.dr)) + 2u;
    const uint fits = min(kReads / p.rows, (kSums / p.rows - 1u) * kBlock);
    p.ds = max(p.ds, long_ / float(fits - 3u));
    p.s0 = floor((at + s.x) / p.ds - 0.499f) * p.ds - at;
    p.cols = min(uint(ceil((s.y - p.s0) / p.ds + 0.499f)), fits);
    p.blocks = (p.cols + kBlock - 1u) / kBlock;
    p.each = min(max(uint(ceil(p.ds / grain - 0.01f)), 1u), max((many == 1u ? kMostReads : 2u * kMostReads / many) / (p.rows * p.cols), 1u));
    p.shared = path > kAlone, p.steps = stepsFor(path);
    return p;
}

// The tile's lanes read what their pixels share, of one layer or of neighbours that move alike. No lane may still read what was
// shared before.
void readHere<M : IMoves>(M m, Path p, uint lane) {
    const float2 side = float2(-p.ahead.y, p.ahead.x);
    for (uint i = lane; i < p.rows * p.cols; i += 256u) {
        const uint row = i / p.cols, col = i % p.cols;
        const float2 q = p.centre + (p.r0 + float(row) * p.dr) * side;
        float4 v = float4(0.0f);
        for (uint k = 0u; k < p.each; ++k)
            v += m.at(q + (p.s0 + (float(col) + (float(k) + 0.5f) / float(p.each)) * p.ds) * p.ahead);
        sRead[i] = packed4(v * (1.0f / float(p.each)));
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint j = lane; j < p.rows * p.blocks; j += 256u) {
        const uint row = j / p.blocks, b = j % p.blocks, first = row * p.cols + b * kBlock;
        float4 sum = float4(0.0f);
        for (uint c = 0u; c < min(kBlock, p.cols - b * kBlock); ++c) {
            sum += halves4(sRead[first + c]);
            sRead[first + c] = packed4(sum);
        }
        sSum[row * (p.blocks + 1u) + b + 1u] = sum;
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane < p.rows) {
        const uint first = lane * (p.blocks + 1u);
        float4 sum = float4(0.0f);
        sSum[first] = sum;
        for (uint b = 1u; b <= p.blocks; ++b) sum += sSum[first + b], sSum[first + b] = sum;
    }
    GroupMemoryBarrierWithGroupSync();
}

void readShared<M : IMoves>(M m, Path p, uint lane) {
    GroupMemoryBarrierWithGroupSync();
    readHere(m, p, lane);
}

// A half of the shutter as a pixel sees it: straight, from one place along the movement to another.
struct Half {
    float from, to;  // in columns
    uint row;        // the first of four rows,
    float4 w;        // and their weights
};
Half halfOf(Path p, float2 o, float2 a, float2 b) {
    const float2 side = float2(-p.ahead.y, p.ahead.x);
    const float y = (dot(o + 0.5f * (a + b), side) - p.r0) / p.dr, low = clamp(floor(y), 1.0f, float(p.rows - 3u)), f = y - low;
    Half h;
    h.from = (dot(o + a, p.ahead) - p.s0) / p.ds, h.to = (dot(o + b, p.ahead) - p.s0) / p.ds;
    h.row = uint(low) - 1u;
    h.w = float4(((-0.5f * f + 1.0f) * f - 0.5f) * f, (1.5f * f - 2.5f) * f * f + 1.0f, ((-1.5f * f + 2.0f) * f + 0.5f) * f, (0.5f * f - 0.5f) * f * f);
    return h;
}
// The rows' weights go below nought and past one beside an edge: none covers less than nothing, or more than all.
float4 asLight(float4 v) { return float4(max(v.xyz, float3(0.0f)), clamp(v.w, 0.0f, 1.0f)); }
// The sum of a pixel's line up to x columns.
float4 upTo(Path p, Half h, float x) {
    const float c = clamp(x, 0.0f, float(p.cols));
    const uint i = min(uint(c), p.cols - 1u), b = i / kBlock, in = i % kBlock;
    const float f = c - float(i);
    float4 v = float4(0.0f);
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        if (h.w[k] == 0.0f) continue;  // in a pan along an axis the pixels' lines are rows
        const uint row = h.row + k, at = row * p.cols + i;
        const float4 before = in != 0u ? halves4(sRead[at - 1u]) : float4(0.0f);
        v += h.w[k] * (sSum[row * (p.blocks + 1u) + b] + ((1.0f - f) * before + f * halves4(sRead[at])));
    }
    return v;
}
// The mean over the part of it from a to b, 0 to 1; over a whole column at least.
float4 meanOf(Path p, Half h, float a, float b) {
    const float u = lerp(h.from, h.to, a), v = lerp(h.from, h.to, b), less = 0.5f * max(1.0f - abs(v - u), 0.0f);
    const float low = min(u, v) - less, high = max(u, v) + less;
    return asLight((upTo(p, h, high) - upTo(p, h, low)) * (1.0f / (high - low)));
}
