// A layer's picture as it is kept (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md, section 3), from the
// overlay the front passes drew of it, a pixel a cell: a group for each tile of 16 x 16 cells.
//
// `out`: a word a tile, row after row: what it is (LAYER_ below), LAYER_OPAQUE if all of it is, and from bit 4 the first
// of its words, counted from the tiles' own first. What a tile is said to be holds for the LAYER_BORDER cells around it
// too, so that a pixel whose middle is in it reads no other.
//   LAYER_ONE     two words: the value, 16 bits a channel
//   LAYER_EIGHTH  nine such values, at the cells 0, 8 and 16 both ways: along each axis it is the parabola through them,
//                 to LAYER_CURVE. They are fitted to all of the tile's cells (LAYER_FIT), in whole numbers
//   LAYER_FULL    the least and the span of its values, then a word a cell, borders and all: 8 bits a channel of the span,
//                 in which every 255th has a place of its own
//   LAYER_PAIRS   the same cells by blocks of 4 x 4, each cell between two of its block's
// The tiles take their words in no fixed order; whoever reads one finds the same in it.
import palladion.gpu.bump;
#include "../tier1/half16.slang"
#include "overlay_record.slang"
#include "coverage2d_light.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"
#include "layer_cell.slang"

struct Pack {
    uint4* pixels;  // motion.overlay.v2 of the cells drawn
    uint4* tiles;
    uint* out;
    uint* report;  // LAYER_REPORT_WORDS: a bump counter, then the tiles of each kind
    uint* front;   // the front passes' own: once they have failed, what the overlay says is not to be followed
    uint drawn_across, drawn_down;  // tiles
    uint across, down;              // tiles kept
    uint skip_x, skip_y;            // tiles drawn before the first of those
    uint first;                     // word of the tiles' values
    uint pairs;                     // 1: LAYER_PAIRS in place of LAYER_FULL
    uint* strips;                   // STRIPS: of a drawing on a plane, layer_layout.h's; the node's overlays, from which theirs are counted
    uint4* all_pixels;
    uint4* all_tiles;
};
[[vk::push_constant]] ConstantBuffer<Pack> g;

static const int kSide = LAYER_TILE + 2 * LAYER_BORDER;
static const uint kCells = LAYER_PITCH * LAYER_PITCH, kLanes = 64u;
groupshared uint4 sRecords[9];
groupshared uint2 sCells[kCells];
groupshared uint sLeast[4], sMost[4];
groupshared uint sBent, sKind, sAt;
groupshared uint4 sBlocks[LAYER_BLOCKS * LAYER_BLOCKS];
groupshared uint sFar[LAYER_BLOCKS * LAYER_BLOCKS];  // how far off each is at the most, in 255ths of 65535ths
groupshared uint sOff[2];  // the blocks that keep their cells, a bit each
groupshared int4 sRows[LAYER_PITCH * 3], sNine[9];
static const int kFit[3 * LAYER_PITCH] = {LAYER_FIT_0, LAYER_FIT_8, LAYER_FIT_16};

uint4 wide(uint2 c) { return uint4(c.x & 0xFFFFu, c.x >> 16, c.y & 0xFFFFu, c.y >> 16); }
uint2 narrow(uint4 c) { return uint2(c.x | (c.y << 16), c.z | (c.w << 16)); }
uint2 cellIn(uint2 halves) {  // an overlay's colours are halves
    const float4 v = float4(unpackHalf2(halves.x), unpackHalf2(halves.y));
    return narrow(uint4(saturate(v) * 65535.0f + 0.5f));
}
#ifdef STRIPS
// A row of pixels far off on a plane holds many of the drawing's shapes, and what covers a pixel in parts that don't meet
// would be laid as if they did by chance. So it is drawn at several cells a pixel, across the horizon, in rows along it,
// and here a pixel is their mean in light.
float4 stripCell(uint* strip, int2 at) {
    const uint across = strip[STRIP_ACROSS];
    if (any(at < 0) || at.x >= int(16u * across) || at.y >= int(16u * strip[STRIP_DOWN])) return float4(0.0f);
    uint4* pixels = g.all_pixels + strip[STRIP_PIXELS];
    const uint2 t = uint2(at) / 16u, in = uint2(at) % 16u;
    const uint4 r = (g.all_tiles + strip[STRIP_PIXELS + 1])[t.y * across + t.x];
    const uint q = in.y * 16u + in.x;
    const uint2 halves = r.x < OVERLAY_OPAQUE ? r.xy : r.x == OVERLAY_OPAQUE ? ((uint2*)(pixels + r.y))[q] : pixels[r.y + q].xy;
    const float4 v = saturate(float4(unpackHalf2(halves.x), unpackHalf2(halves.y)));
    return lightOf(v);
}
// False: it is drawn at one cell a pixel.
bool stripped(int2 p, out uint2 cell) {
    uint* all = g.strips;
    const bool turned = all[STRIPS_TURNED] != 0u;
    const int a = turned ? p.y : p.x, b = (turned ? p.x : p.y) - int(all[STRIPS_FROM]);
    const float first = float(b) - asfloat(all[STRIPS_SLOPE]) * (float(a) + 0.5f);  // of the pixel, where its middle column is
    const float away = asfloat(all[STRIPS_SIDE]) * (first + 0.5f - asfloat(all[STRIPS_AT]));
    uint* strip = all + STRIPS_WORDS;
    cell = uint2(0u);
    if (away >= asfloat(strip[STRIP_NEAR + 1])) return false;
    for (uint k = 1u; k < all[STRIPS_COUNT] && away < asfloat(strip[STRIP_NEAR]); ++k) strip = strip + STRIP_WORDS;
    const int n = int(strip[STRIP_CELLS]);
    const float v = float(n) * first - float(int(strip[STRIP_U + 1])), whole = floor(v), part = v - whole;
    const int2 from = int2(a - int(strip[STRIP_U]), int(whole));
    float4 sum = float4(0.0f);
    for (int i = 0; i <= n; ++i) {
        const float w = i == 0 ? 1.0f - part : i == n ? part : 1.0f;
        if (w > 0.0f) sum += w * stripCell(strip, from + int2(0, i));
    }
    sum *= 1.0f / float(n);
    cell = narrow(uint4(saturate(unlightOf(sum)) * 65535.0f + 0.5f));
    return true;
}
#endif
#ifdef STRIPS
bool nearStrips(uint2 tile) {  // whether some of the cells around it are in one
    uint* all = g.strips;
    const float2 middle = float2(int2(int(all[STRIPS_X]), int(all[STRIPS_X + 1])) + int2(tile) * LAYER_TILE) + 0.5f * float(LAYER_TILE);
    const float2 at = all[STRIPS_TURNED] != 0u ? middle.yx : middle;
    const float slope = asfloat(all[STRIPS_SLOPE]);
    return asfloat(all[STRIPS_SIDE]) * (at.y - float(int(all[STRIPS_FROM])) - slope * at.x - asfloat(all[STRIPS_AT])) - 0.5f * float(kSide) * (1.0f + abs(slope)) < asfloat(all[STRIPS_WORDS + STRIP_NEAR + 1]);
}
#endif
uint2 cellOf(uint i, uint2 tile) {  // of the kSide x kSide around the tile
#ifdef STRIPS
    uint2 cell;
    if (stripped(int2(int(g.strips[STRIPS_X]), int(g.strips[STRIPS_X + 1])) + int2(tile) * LAYER_TILE + int2(int(i) % kSide, int(i) / kSide) - LAYER_BORDER, cell)) return cell;
#endif
    const uint2 at = uint2(i % uint(kSide), i / uint(kSide)) + uint(LAYER_TILE - LAYER_BORDER), t = at / uint(LAYER_TILE), in = at % uint(LAYER_TILE);
    const uint4 r = sRecords[3u * t.y + t.x];
    if (r.x < OVERLAY_OPAQUE) return cellIn(r.xy);
    const uint q = in.y * uint(LAYER_TILE) + in.x;
    return cellIn(r.x == OVERLAY_OPAQUE ? ((uint2*)(g.pixels + r.y))[q] : g.pixels[r.y + q].xy);
}
// What the values at 0, 8 and 16 count at cell x, of 128.
int3 parabola(int x) { return int3((x - 8) * (x - 16), 2 * x * (16 - x), x * (x - 8)); }
int4 fitted(int4 sum) { return (sum + (1 << (LAYER_FIT_BITS - 1))) >> LAYER_FIT_BITS; }
uint2 inside(int2 c) { return sCells[uint((c.y + LAYER_BORDER) * kSide + c.x + LAYER_BORDER)]; }

float over(float v) {  // 1 / v, as coverage2d_paint.slang's
    float y = asfloat(0x7EF311C7u - asuint(v));
    [ForceUnroll] for (uint i = 0u; i < 3u; ++i) y = y * (2.0f - v * y);
    return y;
}
float along(float4 a, float4 b) { return ((a.x * b.x + a.y * b.y) + a.z * b.z) + a.w * b.w; }
uint stepsOf(uint2 cell, uint4 least, uint4 span) {
    const uint4 v = ((wide(cell) - least) * 510u + span) / (2u * span);
    return v.x | (v.y << 8) | (v.z << 16) | (v.w << 24);
}
uint blockCell(uint block, uint k) {  // of its sixteen, its place in the tile
    return min(4u * (block / LAYER_BLOCKS) + k / 4u, LAYER_PITCH - 1u) * LAYER_PITCH + min(4u * (block % LAYER_BLOCKS) + k % 4u, LAYER_PITCH - 1u);
}
int4 unpacked(uint c) { return int4(int(c & 255u), int((c >> 8) & 255u), int((c >> 16) & 255u), int(c >> 24)); }
// A block's cells by two of them: the ends of the line along which they differ most. How far the cells lie off it.
uint paired(uint block, uint4 least, uint4 span, out uint4 words) {
    const int4 unit = int4(span);
    const float kDown = 1.0f / 16777216.0f;
    uint cells[16];
    float4 d[16];
    int4 sum = int4(0);
    [ForceUnroll] for (uint k = 0u; k < 16u; ++k) cells[k] = stepsOf(sCells[blockCell(block, k)], least, span), sum += unpacked(cells[k]) * unit;
    const int4 mean = sum >> 4;
    float4 m[4];
    [ForceUnroll] for (uint c = 0u; c < 4u; ++c) m[c] = float4(0.0f);
    [ForceUnroll] for (uint k = 0u; k < 16u; ++k) {
        d[k] = float4(unpacked(cells[k]) * unit - mean) * kDown;
        [ForceUnroll] for (uint c = 0u; c < 4u; ++c) m[c] += d[k][c] * d[k];
    }
    uint of = 0u;
    [ForceUnroll] for (uint c = 1u; c < 4u; ++c) if (m[c][c] > m[of][of]) of = c;
    const float4 a = m[of], axis = float4(along(m[0], a), along(m[1], a), along(m[2], a), along(m[3], a));
    uint lo = 0u, hi = 0u;
    float low = along(d[0], axis), high = low;
    [ForceUnroll] for (uint k = 1u; k < 16u; ++k) {
        const float p = along(d[k], axis);
        if (p < low) low = p, lo = k;
        if (p > high) high = p, hi = k;
    }
    const uint first = max(cells[lo], cells[hi]), last = min(cells[lo], cells[hi]);
    const int4 from = unpacked(first);
    const float4 way = float4((unpacked(last) - from) * unit) * kDown;
    const float per = first == last ? 0.0f : over(along(way, way));
    words = uint4(first, last, 0u, 0u);
    int far = 0;
    [ForceUnroll] for (uint k = 0u; k < 16u; ++k) {
        const int4 its = unpacked(cells[k]);
        const uint at = uint(clamp(along(float4((its - from) * unit) * kDown, way) * per, 0.0f, 1.0f) * 15.0f + 0.5f);
        words[2u + k / 8u] |= at << (4u * (k % 8u));
        const uint2 two = layerBetween(first, last, at);
        const int4 off = abs(unpacked(two.x | (two.y << 8)) - its) * unit;
        far = max(far, max(max(off.x, off.y), max(off.z, off.w)));
    }
    return uint(far);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void packLayer(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 tile = group.xy;
    if (any(tile >= uint2(g.across, g.down))) return;
    uint failed = 0u;
    [ForceUnroll] for (uint i = K_ERROR; i < K_PAIRS; ++i) failed |= g.front[i];
#ifdef STRIPS
    for (uint k = 0u; k < g.strips[STRIPS_COUNT]; ++k)
        [ForceUnroll] for (uint i = K_ERROR; i < K_PAIRS; ++i) failed |= g.front[g.strips[STRIPS_WORDS + STRIP_WORDS * k + STRIP_REPORT] + i];
#endif
    if (failed != 0u) {
        if (lane == 0u) g.out[tile.y * g.across + tile.x] = 0u;
        return;
    }
    if (lane < 9u) {
        const int2 t = int2(tile + uint2(g.skip_x, g.skip_y)) + int2(int(lane % 3u) - 1, int(lane / 3u) - 1);
        const bool there = all(t >= 0) && all(t < int2(int(g.drawn_across), int(g.drawn_down)));
        sRecords[lane] = there ? g.tiles[uint(t.y) * g.drawn_across + uint(t.x)] : uint4(0u);
    }
    if (lane < 4u) { sLeast[lane] = 0xFFFFu; sMost[lane] = 0u; }
    if (lane == 0u) sBent = 0u, sOff[0] = sOff[1] = 0u;
    GroupMemoryBarrierWithGroupSync();
    bool same = sRecords[4].x < OVERLAY_OPAQUE;
    for (uint k = 0u; k < 9u; ++k) same = same && all(sRecords[k].xy == sRecords[4].xy);
#ifdef STRIPS
    same = same && !nearStrips(tile);
#endif
    if (!same) {
        uint4 least = uint4(0xFFFFu), most = uint4(0u);
        for (uint i = lane; i < kCells; i += kLanes) {
            const uint2 c = cellOf(i, tile);
            sCells[i] = c;
            least = min(least, wide(c)), most = max(most, wide(c));
        }
        [ForceUnroll] for (uint c = 0u; c < 4u; ++c) InterlockedMin(sLeast[c], least[c]), InterlockedMax(sMost[c], most[c]);
    }
    GroupMemoryBarrierWithGroupSync();
    uint4 least, most;
    if (same) least = most = wide(cellIn(sRecords[4].xy));
    else [ForceUnroll] for (uint c = 0u; c < 4u; ++c) least[c] = sLeast[c], most[c] = sMost[c];
    const bool one = all(most - least <= uint(LAYER_NEAR));
    // From the least: a row's three, then the nine; and back, to an eighth, then all. Nothing here passes 31 bits.
    if (!one)
        for (uint i = lane; i < LAYER_PITCH * 3u; i += kLanes) {
            int4 sum = int4(0);
            const uint row = i / 3u * LAYER_PITCH, of = i % 3u * LAYER_PITCH;
            for (uint x = 0u; x < LAYER_PITCH; ++x) sum += kFit[of + x] * int4(wide(sCells[row + x]) - least);
            sRows[i] = fitted(sum);
        }
    GroupMemoryBarrierWithGroupSync();
    if (!one && lane < 9u) {
        int4 sum = int4(0);
        for (uint y = 0u; y < LAYER_PITCH; ++y) sum += kFit[lane / 3u * LAYER_PITCH + y] * sRows[3u * y + lane % 3u];
        sNine[lane] = clamp(fitted(sum), -int4(least), 0xFFFF - int4(least));
    }
    GroupMemoryBarrierWithGroupSync();
    if (!one) {
        bool bent = false;
        for (uint i = lane; i < kCells && !bent; i += kLanes) {
            const int3 x = parabola(int(i) % kSide - LAYER_BORDER), y = parabola(int(i) / kSide - LAYER_BORDER);
            int4 v = -(int4(wide(sCells[i]) - least) << 11);
            [ForceUnroll] for (int b = 0; b < 3; ++b) v += y[b] * ((x[0] * sNine[3 * b] + x[1] * sNine[3 * b + 1] + x[2] * sNine[3 * b + 2] + 4) >> 3);
            bent = any(abs(v) > (LAYER_CURVE << 11));
        }
        if (bent) InterlockedOr(sBent, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    // From a whole 255th on, and a whole number of steps to each: an author's colour is 8 bits a channel, and stays itself.
    // Steps of just the span would lie half a 255th off it, and the overlay's halves then take it to the next one.
    const uint4 low = least - least % 257u, steps = 65535u / max(most - low, 1u), span = (65535u + steps / 2u) / steps;
    const bool block = g.pairs != 0u && sBent != 0u && lane < LAYER_BLOCKS * LAYER_BLOCKS;
    if (block) sFar[lane] = paired(lane, low, span, sBlocks[lane]);
    GroupMemoryBarrierWithGroupSync();
    if (block && sFar[lane] > LAYER_PAIR_OFF * 255) {
        uint worse = 0u;
        for (uint k = 0u; k < LAYER_BLOCKS * LAYER_BLOCKS; ++k) worse += uint(sFar[k] > sFar[lane] || (sFar[k] == sFar[lane] && k < lane));
        if (worse < LAYER_MOST_CELLS) InterlockedOr(sOff[lane / 32u], 1u << (lane % 32u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint off = countbits(sOff[0]) + countbits(sOff[1]);
    if (lane == 0u) {
        const uint kind = all(most == 0u) ? LAYER_EMPTY : one ? LAYER_ONE : sBent == 0u ? LAYER_EIGHTH : g.pairs != 0u ? LAYER_PAIRS : LAYER_FULL;
        uint at = 0u;
        if (kind != LAYER_EMPTY)
            at = bumpTake((BumpCounter*)g.report, kind == LAYER_ONE ? LAYER_ONE_WORDS : kind == LAYER_EIGHTH ? LAYER_EIGHTH_WORDS :
                                                  kind == LAYER_PAIRS ? LAYER_PAIRS_WORDS + LAYER_CELLS_WORDS * off : LAYER_FULL_WORDS);
        InterlockedAdd(g.report[4u + kind], 1u);
        sKind = bumpRefused(at) ? LAYER_EMPTY : kind;
        sAt = at + g.first;
        g.out[tile.y * g.across + tile.x] = sKind == LAYER_EMPTY ? 0u : kind | (least.w == 0xFFFFu ? LAYER_OPAQUE : 0u) | (sAt << 4);
    }
    GroupMemoryBarrierWithGroupSync();
    uint* to = g.out + sAt;
    if (sKind == LAYER_ONE && lane == 0u) *(uint2*)to = same ? cellIn(sRecords[4].xy) : inside(int2(8, 8));
    if (sKind == LAYER_EIGHTH && lane < 9u) ((uint2*)to)[lane] = narrow(uint4(sNine[lane] + int4(least)));
    if (sKind < LAYER_FULL) return;
    if (lane == 0u) *(uint4*)to = uint4(narrow(low), narrow(span));
    if (sKind == LAYER_FULL) {
        for (uint i = lane; i < kCells; i += kLanes) to[4u + i] = stepsOf(sCells[i], low, span);
        return;
    }
    if (lane >= LAYER_BLOCKS * LAYER_BLOCKS) return;
    if ((sOff[lane / 32u] >> (lane % 32u) & 1u) == 0u) {
        ((uint4*)to)[1u + lane] = sBlocks[lane];
        return;
    }
    const uint before = countbits(sOff[lane / 32u] & ((1u << (lane % 32u)) - 1u)) + (lane < 32u ? 0u : countbits(sOff[0]));
    const uint cells = LAYER_PAIRS_WORDS - 4u + LAYER_CELLS_WORDS * before;
    ((uint4*)to)[1u + lane] = uint4(0u, cells, 0u, 0u);
    for (uint k = 0u; k < LAYER_CELLS_WORDS; ++k) to[4u + cells + k] = stepsOf(sCells[blockCell(lane, k)], low, span);
}
