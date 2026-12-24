// engine.world2d: lays a frame's layers down as light, from the front, up to where nothing behind shows, and the background
// behind them (C4; docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The graph").
//
// `find` first asks the layers' own tiles what each layer is under each tile of the frame, so that `lay` goes through those
// alone that show there, and ends at one that hides the rest.
//
// A layer that moves while the shutter is open is the mean over its path. The pixels of a tile see nearly the same of it,
// each a little further along, so the tile shares its reads: they lie on a grid along the movement, their running sums
// follow, and a pixel takes the difference of two. What a tile reads then grows with the path and not with the path
// times its pixels. A path of a few pixels is read by each pixel for itself, where that is less.
#include "world_read.slang"

struct World {
    uint* table;
    uint64_t* products;
    uint* seen;       // by tile, a word for each eight layers
    uint width;
    uint height;
    uint layers;
    uint reads;       // products: the kept parts, then
    uint copies;      // the lens copies, then those drawn for the frame
    uint begin;       // the first tile
    uint count;       // and how many
    uint columns;     // groups in a row of the dispatch
    uint exact;       // tests: every pixel reads its whole path, this many times
    uint pad;
    float4 background;  // light
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<World> g;

static const uint kTile = 16u;
uint across() { return (g.width + kTile - 1u) / kTile; }
uint wordsEach() { return (g.layers + 7u) / 8u; }

// ---- What shows under a tile --------------------------------------------------------------------------------------

struct Look {
    bool shows, fine, hides;
};
// The tiles of a picture under a box of its cells. `side`: of a part, tiles.
void lookAt(inout Look look, uint partsAt, uint2 parts, uint first, uint side, float2 low, float2 high) {
    const int2 from = int2(floor(low * (1.0f / 16.0f))), to = int2(floor(high * (1.0f / 16.0f)));
    const int2 many = to - from + 1;
    if (many.x * many.y > 144) {  // a long way across: read it
        look.shows = look.fine = true, look.hides = false;
        return;
    }
    for (int y = from.y; y <= to.y; ++y)
        for (int x = from.x; x <= to.x; ++x) {
            uint* at = tileWord(partsAt, parts, first, int2(x, y), side);
            const uint word = at == nullptr ? 0u : *at;
            // A kept picture's kinds are numbers, a copy's word is as this shader's own.
            const bool kept = side == uint(LAYER_PART), shows = kept ? (word & 7u) != LAYER_EMPTY : (word & SEEN_SHOWS) != 0u;
            look.shows = look.shows || shows;
            look.fine = look.fine || (kept ? (word & 7u) == LAYER_FULL : (word & SEEN_FINE) != 0u);
            look.hides = look.hides && shows && (word & 8u) != 0u;
        }
}
void lookOwn(inout Look look, uint4* L, float2 low, float2 high) {
    const uint4 own = L[WORLD_OWN / 4], rest = L[WORLD_OWN / 4 + 1];
    const int2 corner = int2(int(own.w), int(rest.x)), size = int2(rest.yz);
    const int2 from = int2(floor(low)) - corner, to = int2(ceil(high)) - corner;
    if (any(from < 0) || any(to >= size)) look.hides = false;
    const int2 a = clamp(from, int2(0), size - 1) >> 4, b = clamp(to, int2(0), size - 1) >> 4;
    if (any(to < 0) || any(from >= size)) return;
    uint4* tiles = (uint4*)g.products[g.reads + g.copies + 2u * own.z + 1u];
    const uint wide = (rest.y + 15u) / 16u;
    if ((b.x - a.x + 1) * (b.y - a.y + 1) > 144) {
        look.shows = look.fine = true, look.hides = false;
        return;
    }
    uint4 same = uint4(0u);
    for (int y = a.y; y <= b.y; ++y)
        for (int x = a.x; x <= b.x; ++x) {
            const uint4 word = tiles[uint(y) * wide + uint(x)];
            const bool stored = word.x >= OVERLAY_OPAQUE, empty = !stored && all(word.xy == 0u);
            if (x == a.x && y == a.y) same = word;
            look.shows = look.shows || !empty;
            look.fine = look.fine || stored || any(word.xy != same.xy);
            look.hides = look.hides && (stored ? word.x == OVERLAY_OPAQUE : (word.y >> 16) == 0x3C00u);
        }
}
uint found(uint k, uint2 tile) {
    uint4* L = (uint4*)g.table + WORLD_LAYER_WORDS / 4 * k;
    const uint4 head = L[WORLD_FLAGS / 4];
    const uint flags = head.x;
    const float2 a = float2(kTile * tile), b = min(a + float(kTile) - 1.0f, float2(float(g.width), float(g.height)) - 1.0f);
    float2 low = a, high = b;  // of the frame's pixels, where the middle of the shutter shows it
    if ((flags & WORLD_IS_SMEARED) != 0u)
        for (uint i = 0u; i < 4u; ++i) {
            const float2 q = float2((i & 1u) != 0u ? b.x : a.x, (i & 2u) != 0u ? b.y : a.y);
            for (uint end = 0u; end < 2u; ++end) {
                const float2 d = gain(L, end, q);
                // The parabola goes past its ends by an eighth at most.
                low = min(low, q + min(d, -0.125f * abs(d))), high = max(high, q + max(d, 0.125f * abs(d)));
            }
        }
    Look look = {false, false, true};
    if ((flags & WORLD_IS_SHARP) != 0u) {
        if ((flags & WORLD_IS_OWN) != 0u) lookOwn(look, L, low, high);
        else {
            const float4 turn = asfloat(L[0]);
            const float2 from = asfloat(L[LAYER_FROM / 4]).xy, x0 = turn.xy * low.x, x1 = turn.xy * high.x, y0 = turn.zw * low.y, y1 = turn.zw * high.y;
            lookAt(look, head.y, L[LAYER_ACROSS / 4].xy, 0u, uint(LAYER_PART), min(x0, x1) + min(y0, y1) + from, max(x0, x1) + max(y0, y1) + from);
        }
    }
    for (uint c = 0u; c < 2u; ++c) {
        if ((flags & (WORLD_IS_COPY << c)) == 0u) continue;
        uint4* C = L + (WORLD_COPY + COPY_WORDS * c) / 4;
        const float4 turn = asfloat(C[0]);
        const float2 from = asfloat(C[1].xy), x0 = turn.xy * low.x, x1 = turn.xy * high.x, y0 = turn.zw * low.y, y1 = turn.zw * high.y;
        lookAt(look, C[2].x, C[1].zw, g.reads, uint(COPY_PART), min(x0, x1) + min(y0, y1) + from, max(x0, x1) + max(y0, y1) + from);
    }
    if (!look.shows) return 0u;
    const bool over = (flags & (WORLD_IS_PLUS | WORLD_IS_MULTIPLY)) == 0u && asfloat(head.z) == 1.0f;
    return SEEN_SHOWS | (look.fine ? SEEN_FINE : 0u) | (look.hides && over ? SEEN_HIDES : 0u);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void find(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint each = wordsEach(), at = 64u * (group.y * g.columns + group.x) + lane;
    if (at >= g.count * each) return;
    const uint tile = g.begin + at / each, w = at % each;
    const uint2 xy = uint2(tile % across(), tile / across());
    uint word = 0u;
    for (uint k = 8u * w; k < min(8u * w + 8u, g.layers); ++k) word |= found(k, xy) << (4u * (k % 8u));
    g.seen[tile * each + w] = word;
}

// ---- Over the shutter ---------------------------------------------------------------------------------------------

static const uint kReads = 2816u, kRows = 60u, kBlock = 8u, kSums = 480u;
groupshared uint2 sRead[kReads];    // by row, along the movement: what is seen there; then the sum of those of its block so far
groupshared float4 sSum[kSums];     // by row: of all blocks before each

uint2 packed4(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }

// Where a pixel's look goes in the middle of the shutter's picture, at a time from 0 to 1.
float2 along(float2 q, float2 back, float2 on, float t) { return q + ((2.0f * t - 1.0f) * (t - 1.0f)) * back + (t * (2.0f * t - 1.0f)) * on; }

struct Path {
    float2 centre, ahead;  // the middle of the tile, and the direction of the movement there
    float s0, r0, ds, dr;  // the grid: along it, and across
    uint cols, rows, blocks, each;  // `each`: reads for a column
    bool shared;
};
// How a tile reads a layer that moves; the same in all of its lanes.
Path pathOf(uint4* L, float2 corner, float grain, out float most) {
    Path p = {};
    p.centre = corner + 7.5f;
    const float2 back = gain(L, 0u, p.centre), on = gain(L, 1u, p.centre), chord = on - back;
    most = 0.0f;
    float2 way = dot(chord, chord) >= 0.25f * max(dot(back, back), dot(on, on)) ? chord : dot(on, on) > dot(back, back) ? on : back;
    const float len = length(way);
    p.ahead = len > 1e-6f ? way * (1.0f / len) : float2(1.0f, 0.0f);
    const float2 side = float2(-p.ahead.y, p.ahead.x);
    float2 s = float2(1e9f, -1e9f), r = s;
    [ForceUnroll] for (uint i = 0u; i < 4u; ++i) {
        const float2 o = float2((i & 1u) != 0u ? 7.5f : -7.5f, (i & 2u) != 0u ? 7.5f : -7.5f), q = p.centre + o;
        const float2 a = o + gain(L, 0u, q), b = o + gain(L, 1u, q);
        most = max(most, length(a - o) + length(b - o));
        const float3 u = float3(dot(a, p.ahead), dot(o, p.ahead), dot(b, p.ahead)), v = float3(dot(a, side), dot(o, side), dot(b, side));
        s = float2(min(s.x, min(u.x, min(u.y, u.z))), max(s.y, max(u.x, max(u.y, u.z))));
        const float v0 = 0.5f * (v.x + v.y), v1 = 0.5f * (v.y + v.z);  // a pixel looks along the middles of its path's halves
        r = float2(min(r.x, min(v0, v1)), max(r.y, max(v0, v1)));
    }
    const float wide = r.y - r.x, long_ = s.y - s.x;
    // Half a grain apart; a whole one where the pixels' own lines lie on the rows, as in a pan along an axis.
    p.dr = grain == 1.0f && wide < 15.5f ? 1.0f : 0.5f * grain * clamp(most / (32.0f * grain), 1.0f, 1.5f);
    p.ds = grain * max(most / (24.0f * grain), 0.5f);
    p.dr = max(p.dr, wide / float(kRows - 5u));
    p.r0 = r.x - p.dr;
    p.rows = uint(ceil((r.y - p.r0) / p.dr)) + 2u;
    const uint fits = min(kReads / p.rows, (kSums / p.rows - 1u) * kBlock);
    p.ds = max(p.ds, long_ / float(fits - 2u));
    p.s0 = s.x - 0.5f * p.ds;
    p.cols = min(uint(ceil(long_ / p.ds)) + 1u, fits);
    p.blocks = (p.cols + kBlock - 1u) / kBlock;
    p.each = max(uint(ceil(p.ds / grain - 0.01f)), 1u);
    p.shared = most > 3.0f * grain;
    return p;
}
// The sum of a row up to x columns.
float4 upTo(Path p, uint row, float x) {
    const float c = clamp(x, 0.0f, float(p.cols));
    const uint i = min(uint(c), p.cols - 1u), b = i / kBlock, in = i % kBlock, at = row * p.cols + i;
    const float4 to = halves4(sRead[at]);  // with column i
    const float f = c - float(i);
    const float4 before = in != 0u ? halves4(sRead[at - 1u]) : float4(0.0f);
    return sSum[row * (p.blocks + 1u) + b] + ((1.0f - f) * before + f * to);
}
// The mean between two places along the movement, r across it.
float4 between(Path p, float r, float from, float to) {
    float a = min(from, to), b = max(from, to);
    const float less = 0.5f * max(p.ds - (b - a), 0.0f);  // a path shorter than a column is its middle
    a = (a - less - p.s0) / p.ds, b = (b + less - p.s0) / p.ds;
    const float y = (r - p.r0) / p.dr, low = clamp(floor(y), 1.0f, float(p.rows - 3u)), f = y - low;
    const float4 w = float4(((-0.5f * f + 1.0f) * f - 0.5f) * f, (1.5f * f - 2.5f) * f * f + 1.0f, ((-1.5f * f + 2.0f) * f + 0.5f) * f, (0.5f * f - 0.5f) * f * f);
    float4 v = float4(0.0f);
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        const uint row = uint(low) - 1u + k;
        v += w[k] * (upTo(p, row, b) - upTo(p, row, a));
    }
    return max(v * (1.0f / (b - a)), float4(0.0f));
}

float4 smeared<let TURNS : bool, let BLURS : bool>(uint4* L, uint flags, float2 corner, float2 pixel, uint lane, bool fine, bool open) {
    const float grain = asfloat(L[WORLD_SHARE / 4].y);
    float most;
    const Path p = pathOf(L, corner, grain, most);
    const float2 back = gain(L, 0u, pixel), on = gain(L, 1u, pixel);
    if (!p.shared || !fine || g.exact != 0u) {
        const uint n = g.exact != 0u ? g.exact : fine ? clamp(uint(ceil(2.0f * most / grain)), 2u, 6u) : 4u;
        float4 v = float4(0.0f);
        if (open)
            for (uint i = 0u; i < n; ++i) v += throughLens<TURNS, BLURS>(L, flags, along(pixel, back, on, (float(i) + 0.5f) / float(n)));
        return v * (1.0f / float(n));
    }
    GroupMemoryBarrierWithGroupSync();  // the layer before may still be read from
    const float2 side = float2(-p.ahead.y, p.ahead.x);
    for (uint i = lane; i < p.rows * p.cols; i += 256u) {
        const uint row = i / p.cols, col = i % p.cols;
        const float2 q = p.centre + (p.r0 + float(row) * p.dr) * side;
        float4 v = float4(0.0f);
        for (uint k = 0u; k < p.each; ++k)
            v += throughLens<TURNS, BLURS>(L, flags, q + (p.s0 + (float(col) + (float(k) + 0.5f) / float(p.each)) * p.ds) * p.ahead);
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
    if (!open) return float4(0.0f);
    const float2 o = pixel - p.centre;
    const float3 s = float3(dot(o + back, p.ahead), dot(o, p.ahead), dot(o + on, p.ahead)), r = float3(dot(o + back, side), dot(o, side), dot(o + on, side));
    return 0.5f * (between(p, 0.5f * (r.x + r.y), s.x, s.y) + between(p, 0.5f * (r.y + r.z), s.y, s.z));
}

// ---- Laying down --------------------------------------------------------------------------------------------------

void layTile<let TURNS : bool, let BLURS : bool, let SMEARS : bool>(uint3 group, uint lane) {
    const uint slot = group.y * g.columns + group.x;
    if (slot >= g.count) return;
    const uint tile = g.begin + slot, each = wordsEach();
    const uint2 corner = kTile * uint2(tile % across(), tile / across()), pixel = corner + uint2(lane & 15u, lane >> 4);
    const bool inside = pixel.x < g.width && pixel.y < g.height;
    if (!SMEARS && !inside) return;
    const float2 q = float2(pixel);
    float3 light = float3(0.0f), left = float3(inside ? 1.0f : 0.0f);
    uint seen = 0u;
    for (uint end = g.layers; end > 0u; --end) {
        const uint k = end - 1u;
        if (end == g.layers || k % 8u == 7u) seen = g.seen[tile * each + k / 8u];
        if (seen == 0u) {  // nothing of these eight
            end = k / 8u * 8u + 1u;
            continue;
        }
        const uint is = seen >> (4u * (k % 8u));
        if ((is & SEEN_SHOWS) == 0u) continue;
        uint4* L = (uint4*)g.table + WORLD_LAYER_WORDS / 4 * k;
        const uint4 head = L[WORLD_FLAGS / 4];
        const bool open = any(left > 0.0f);
        float4 v = float4(0.0f);
        if (SMEARS && (head.x & WORLD_IS_SMEARED) != 0u) v = smeared<TURNS, BLURS>(L, head.x, float2(corner), q, lane, (is & SEEN_FINE) != 0u, open);
        else if (open) v = throughLens<TURNS, BLURS>(L, head.x, q);
        const float3 c = asfloat(head.w) * v.xyz;
        const float a = asfloat(head.z) * v.w;
        if ((head.x & WORLD_IS_MULTIPLY) != 0u) left *= c + (1.0f - a);
        else {
            light += left * c;
            if ((head.x & WORLD_IS_PLUS) == 0u) left *= 1.0f - a;
        }
        if ((is & SEEN_HIDES) != 0u) {
            left = float3(0.0f);
            break;
        }
    }
    if (inside) g.picture[pixel] = roundHalf4(float4(light + left * g.background.xyz, 1.0f));
}

#define LAY(NAME, TURNS, BLURS, SMEARS)         \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { layTile<TURNS, BLURS, SMEARS>(group, lane); }

LAY(lay, false, false, false)
LAY(layTurned, true, false, false)
LAY(layBlurred, false, true, false)
LAY(layBlurredTurned, true, true, false)
LAY(laySmeared, false, false, true)
LAY(laySmearedTurned, true, false, true)
LAY(laySmearedBlurred, false, true, true)
LAY(laySmearedBlurredTurned, true, true, true)
