// A layer's picture as it is kept (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md, section 3), from the
// overlay the front passes drew of it, a pixel a cell: a group for each tile of 16 x 16 cells.
//
// `out`: a word a tile, row after row: what it is (LAYER_ below), LAYER_OPAQUE if all of it is, and from bit 4 the first
// of its words, counted from the tiles' own first. What a tile is said to be holds for the LAYER_BORDER cells around it
// too, so that a pixel whose middle is in it reads no other.
//   LAYER_ONE     two words: the value, 16 bits a channel
//   LAYER_EIGHTH  nine such values, at the cells 0, 8 and 16 both ways: along each axis it is the parabola through them,
//                 to LAYER_CURVE. They are fitted to all of the tile's cells (LAYER_FIT), in whole numbers
//   LAYER_FULL    the least and the span of its values, then a word a cell, borders and all: 8 bits a channel of the span
// The tiles take their words in no fixed order; whoever reads one finds the same in it.
import palladion.gpu.bump;
#include "../tier1/half16.slang"
#include "overlay_record.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"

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
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Pack> g;

static const int kSide = LAYER_TILE + 2 * LAYER_BORDER;
static const uint kCells = LAYER_PITCH * LAYER_PITCH, kLanes = 64u;
groupshared uint4 sRecords[9];
groupshared uint2 sCells[kCells];
groupshared uint sLeast[4], sMost[4];
groupshared uint sBent, sKind, sAt;
groupshared int4 sRows[LAYER_PITCH * 3], sNine[9];
static const int kFit[3 * LAYER_PITCH] = {LAYER_FIT_0, LAYER_FIT_8, LAYER_FIT_16};

uint4 wide(uint2 c) { return uint4(c.x & 0xFFFFu, c.x >> 16, c.y & 0xFFFFu, c.y >> 16); }
uint2 narrow(uint4 c) { return uint2(c.x | (c.y << 16), c.z | (c.w << 16)); }
uint2 cellIn(uint2 halves) {  // an overlay's colours are halves
    const float4 v = float4(unpackHalf2(halves.x), unpackHalf2(halves.y));
    return narrow(uint4(saturate(v) * 65535.0f + 0.5f));
}
uint2 cellOf(uint i) {  // of the kSide x kSide around the tile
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

[shader("compute")]
[numthreads(64, 1, 1)]
void packLayer(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 tile = group.xy;
    if (any(tile >= uint2(g.across, g.down))) return;
    uint failed = 0u;
    [ForceUnroll] for (uint i = K_ERROR; i < K_PAIRS; ++i) failed |= g.front[i];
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
    if (lane == 0u) sBent = 0u;
    GroupMemoryBarrierWithGroupSync();
    bool same = sRecords[4].x < OVERLAY_OPAQUE;
    for (uint k = 0u; k < 9u; ++k) same = same && all(sRecords[k].xy == sRecords[4].xy);
    if (!same) {
        uint4 least = uint4(0xFFFFu), most = uint4(0u);
        for (uint i = lane; i < kCells; i += kLanes) {
            const uint2 c = cellOf(i);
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
    if (lane == 0u) {
        const uint kind = all(most == 0u) ? LAYER_EMPTY : one ? LAYER_ONE : sBent == 0u ? LAYER_EIGHTH : LAYER_FULL;
        uint at = 0u;
        if (kind != LAYER_EMPTY) at = bumpTake((BumpCounter*)g.report, kind == LAYER_ONE ? LAYER_ONE_WORDS : kind == LAYER_EIGHTH ? LAYER_EIGHTH_WORDS : LAYER_FULL_WORDS);
        InterlockedAdd(g.report[4u + kind], 1u);
        sKind = bumpRefused(at) ? LAYER_EMPTY : kind;
        sAt = at + g.first;
        g.out[tile.y * g.across + tile.x] = sKind == LAYER_EMPTY ? 0u : kind | (least.w == 0xFFFFu ? LAYER_OPAQUE : 0u) | (sAt << 4);
    }
    GroupMemoryBarrierWithGroupSync();
    uint* to = g.out + sAt;
    if (sKind == LAYER_ONE && lane == 0u) *(uint2*)to = same ? cellIn(sRecords[4].xy) : inside(int2(8, 8));
    if (sKind == LAYER_EIGHTH && lane < 9u) ((uint2*)to)[lane] = narrow(uint4(sNine[lane] + int4(least)));
    if (sKind != LAYER_FULL) return;
    const uint4 span = most - least;
    if (lane == 0u) *(uint4*)to = uint4(narrow(least), narrow(span));
    const uint4 of = max(span, 1u);
    for (uint i = lane; i < kCells; i += kLanes) {
        const uint4 v = ((wide(sCells[i]) - least) * 510u + of) / (2u * of);
        to[4u + i] = v.x | (v.y << 8) | (v.z << 16) | (v.w << 24);
    }
}
