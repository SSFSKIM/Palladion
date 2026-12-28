// The strands of a frame put into the picture's tiles (engine.strands.tiles, cpp's tiles.cpp): each piece into those that it can touch while the shutter is open
// but for what lies behind all that is solid there (csMany counts, and says how near what comes into each tile is, csSum says where, csPieces writes: always in one order); then one order of them all (csCount, csBefore, csPlace, eight bits at a time, as cpp/render/cells
// has it) by the tile and by how far away it is there; and where each tile's begin and end (csRanges).
import palladion.gpu.push;
#include "tiles.h.slang"
#include "../regions/solids.h.slang"
#include "../tier1/half16.slang"
struct Push {
    StrandsDrawn* drawn;
    StrandPoint* points;
    SolidTile* solids;
    uint* asked;             // [solid tile]
    StrandsTiles* tiles;
    StrandPair* from;
    StrandPair* to;
    uint* counts;            // of each block of kBlock pairs each digit's, then each digit's sum
    uint2* ranges;           // [tile], then which have any
    uint2* depths;           // [tile]: of what comes into it one over the distance, the most and the complement of the least, as they are kept
    uint width, height;
    uint shift, digits;      // which bits of a key; from where the sums begin in `counts`
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kBlock = 1024u;
// How many pairs there are to order: none where not all have room, for the frame is drawn again with more then.
uint many() { return g.tiles->pairs <= g.tiles->room ? g.tiles->pairs : 0u; }

// The tiles that a piece can touch.
struct PieceTiles {
    int2 from, to;
    float2 middle, u, n;     // its first point in the middle of the shutter, the way to its second, and across
    float len, reach, across;
    float near[2], nearLeast, nearMost;
    static PieceTiles of(uint at) {
        PieceTiles o = (PieceTiles)0;
        o.from = 1, o.to = 0;
        if (at + 1u >= min(g.drawn->points, g.drawn->room)) return o;
        const StrandPoint a = g.points[at];
        if (a.on == 0u) return o;
        const StrandPoint b = g.points[at + 1u];
        const float wide = max(unpackHalf2(a.wide).x, unpackHalf2(b.wide).x);
        if (!(wide > 0.0) || a.near <= 0.0 || b.near <= 0.0) return o;
        const float2 size = float2(g.width, g.height), low = min(min(min(a.opens, a.middle), min(a.shuts, b.opens)), min(b.middle, b.shuts)), high = max(max(max(a.opens, a.middle), max(a.shuts, b.opens)), max(b.middle, b.shuts));
        const float2 lo = low - 0.5 * wide - 0.5, hi = high + 0.5 * wide + 0.5;
        if (!all(hi > 0.0) || !all(lo < size)) return o;
        const float2 tiles = float2(strandTiles(uint2(g.width, g.height)));
        o.from = int2(clamp(floor(lo / float(kStrandTile)), 0.0, tiles - 1.0)), o.to = int2(clamp(floor(hi / float(kStrandTile)), 0.0, tiles - 1.0));
        // The box about it that lies along it, in the middle of the shutter, and wider by its way to the side.
        o.middle = a.middle, o.u = b.middle - a.middle, o.len = length(o.u);
        o.n = o.len > 1e-6 ? float2(-o.u.y, o.u.x) / o.len : float2(1, 0);
        const float4 off = float4(dot(a.opens - a.middle, o.n), dot(a.shuts - a.middle, o.n), dot(b.opens - a.middle, o.n), dot(b.shuts - a.middle, o.n));
        const float least = min(min(min(off.x, off.y), min(off.z, off.w)), 0.0), most = max(max(max(off.x, off.y), max(off.z, off.w)), 0.0);
        o.reach = 0.5 * (most - least) + 0.5 * wide + 0.5 * (abs(o.n.x) + abs(o.n.y)) * (1.0 + float(kStrandTile)), o.across = dot(a.middle, o.n) + 0.5 * (most + least);
        const float2 ga = unpackHalf2(a.goes), gb = unpackHalf2(b.goes);
        o.near = { a.near, b.near };
        o.nearMost = max(a.near * (1.0 + max(max(ga.x, ga.y), 0.0)), b.near * (1.0 + max(max(gb.x, gb.y), 0.0))), o.nearLeast = min(a.near * (1.0 + min(min(ga.x, ga.y), 0.0)), b.near * (1.0 + min(min(gb.x, gb.y), 0.0)));
        return o;
    }
    static uint solidOf(int2 tile) { return uint(tile.y) * kStrandTile / kSolidTile * ((g.width + kSolidTile - 1u) / kSolidTile) + uint(tile.x) * kStrandTile / kSolidTile; }
    // How near it is where it is nearest to the tile's middle.
    float nearIn(int2 tile) {
        const float along = len > 1e-6 ? saturate(dot((float2(tile) + 0.5) * float(kStrandTile) - middle, u) / (len * len)) : 0.5;
        return lerp(near[0], near[1], along);
    }
    bool touches(int2 tile) {
        return abs(dot((float2(tile) + 0.5) * float(kStrandTile), n) - across) <= reach && nearMost >= g.solids[solidOf(tile)].least * 0.9999;
    }
};
// Whether a piece may be gone through (kMostWide). Those over few tiles come to no such number, however many there are.
bool laid(PieceTiles p) {
    const uint n = p.to.x < p.from.x ? 0u : uint(p.to.x - p.from.x + 1) * uint(p.to.y - p.from.y + 1);
    if (n <= 64u) return true;
    uint before;
    InterlockedOr(g.tiles->wide, 0u, before);
    if (before <= kMostWide) InterlockedAdd(g.tiles->wide, n / 16u + 1u, before);
    return before <= kMostWide;
}
groupshared uint gsMany[128];
[shader("compute")]
[numthreads(128, 1, 1)]
void csMany(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) gsMany[0] = 0u;
    GroupMemoryBarrierWithGroupSync();
    PieceTiles p = PieceTiles.of(group.x * 128u + lane);
    if (!laid(p)) p.to = p.from - 1;
    uint own = 0u;
    [loop] for (int y = p.from.y; y <= p.to.y; ++y)
        [loop] for (int x = p.from.x; x <= p.to.x; ++x) {
            if (!p.touches(int2(x, y))) continue;
            // Read as it is first: these only rise, so an old value asks once more and does no harm.
            const uint tile = uint(y) * g.tiles->across + uint(x), near = asuint(p.nearIn(int2(x, y)));
            if (g.depths[tile].x < near) InterlockedMax(g.depths[tile].x, near);
            if (g.depths[tile].y < ~near) InterlockedMax(g.depths[tile].y, ~near);
            ++own;
        }
    InterlockedAdd(gsMany[0], own);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) g.counts[group.x] = gsMany[0];
}
[shader("compute")]
[numthreads(128, 1, 1)]
void csPieces(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (many() == 0u) return;
    const uint at = group.x * 128u + lane, deep = g.tiles->deep;
    const PieceTiles p = PieceTiles.of(at);
    uint own = 0u;
    [loop] for (int y = p.from.y; y <= p.to.y; ++y)
        [loop] for (int x = p.from.x; x <= p.to.x; ++x) own += p.touches(int2(x, y)) ? 1u : 0u;
    gsMany[lane] = own;
    GroupMemoryBarrierWithGroupSync();
    if (own == 0u) return;
    uint to = g.counts[group.x];
    [loop] for (uint k = 0; k < lane; ++k) to += gsMany[k];
    const float top = float((1u << deep) - 1u);
    [loop] for (int y = p.from.y; y <= p.to.y; ++y)
        [loop] for (int x = p.from.x; x <= p.to.x; ++x) {
            if (!p.touches(int2(x, y))) continue;
            const uint its = PieceTiles.solidOf(int2(x, y));
            const SolidTile s = g.solids[its];
            const uint ask = (p.nearLeast < s.most ? ASKS_SOLID : 0u) | (s.veiled != 0u ? ASKS_VEIL : 0u);
            if ((g.asked[its] & ask) != ask) InterlockedOr(g.asked[its], ask);
            // By one over the distance, which goes evenly on the picture, between the nearest and the farthest that comes into this tile.
            const uint tile = uint(y) * g.tiles->across + uint(x);
            const float most = asfloat(g.depths[tile].x), least = asfloat(~g.depths[tile].y);
            const uint far = uint(saturate((most - p.nearIn(int2(x, y))) / max(most - least, 1e-30)) * top + 0.5);
            const StrandPair pair = { tile << deep | far, at };
            g.to[to++] = pair;
        }
}
groupshared uint gsCount[256], gsSum[512], gsMask[256 * 8], gsTo[256];
[shader("compute")]
[numthreads(256, 1, 1)]
void csCount(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    gsCount[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint n = many();
    [loop] for (uint k = 0; k < 4u; ++k) {
        const uint i = group.x * kBlock + k * 256u + lane;
        if (i < n) InterlockedAdd(gsCount[g.from[i].key >> g.shift & 255u], 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    g.counts[group.x * 256u + lane] = gsCount[lane];
}
uint before(uint lane, uint own) {
    gsSum[lane] = own;
    uint half_ = 0u;
    [loop] for (uint by = 1u; by < 256u; by *= 2u) {
        GroupMemoryBarrierWithGroupSync();
        const uint v = gsSum[half_ + lane] + (lane >= by ? gsSum[half_ + lane - by] : 0u);
        half_ ^= 256u;
        gsSum[half_ + lane] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    return gsSum[half_ + lane] - own;
}
// Where each group's pairs begin, and how many there are in all.
[shader("compute")]
[numthreads(256, 1, 1)]
void csSum(uint lane : SV_GroupIndex) {
    const uint n = g.drawn->pieceGroups[0], part = (n + 255u) / 256u, first = min(lane * part, n), end = min(first + part, n);
    uint own = 0u;
    [loop] for (uint i = first; i < end; ++i) own += g.counts[i];
    uint sum = before(lane, own);
    if (lane == 255u) {
        g.tiles->pairs = g.tiles->wide <= kMostWide ? sum + own : ~0u;
        g.tiles->groups[0] = (many() + kBlock - 1u) / kBlock, g.tiles->groups[1] = 1u, g.tiles->groups[2] = 1u;
    }
    [loop] for (uint i = first; i < end; ++i) {
        const uint of = g.counts[i];
        g.counts[i] = sum;
        sum += of;
    }
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csBefore(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {  // a group for each digit
    const uint blocks = (many() + kBlock - 1u) / kBlock, part = (blocks + 255u) / 256u, first = min(lane * part, blocks), end = min(first + part, blocks);
    uint own = 0u;
    [loop] for (uint b = first; b < end; ++b) own += g.counts[b * 256u + group.x];
    uint sum = before(lane, own);
    if (lane == 255u) g.counts[g.digits + group.x] = sum + own;
    [loop] for (uint b = first; b < end; ++b) {
        const uint of = g.counts[b * 256u + group.x];
        g.counts[b * 256u + group.x] = sum;
        sum += of;
    }
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csPlace(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    gsTo[lane] = before(lane, g.counts[g.digits + lane]) + g.counts[group.x * 256u + lane];
    const uint n = many();
    [loop] for (uint k = 0; k < 4u; ++k) {
        [ForceUnroll] for (uint j = 0; j < 8u; ++j) gsMask[8u * lane + j] = 0u;
        GroupMemoryBarrierWithGroupSync();
        const uint i = group.x * kBlock + k * 256u + lane;
        StrandPair pair = { 0u, 0u };
        uint digit = 0u;
        if (i < n) {
            pair = g.from[i], digit = pair.key >> g.shift & 255u;
            InterlockedOr(gsMask[8u * digit + lane / 32u], 1u << (lane & 31u));
        }
        GroupMemoryBarrierWithGroupSync();
        if (i < n) {
            uint to = gsTo[digit] + countbits(gsMask[8u * digit + lane / 32u] & ((1u << (lane & 31u)) - 1u));
            [loop] for (uint j = 0; j < lane / 32u; ++j) to += countbits(gsMask[8u * digit + j]);
            g.to[to] = pair;
        }
        GroupMemoryBarrierWithGroupSync();
        uint had = 0u;
        [ForceUnroll] for (uint j = 0; j < 8u; ++j) had += countbits(gsMask[8u * lane + j]);
        gsTo[lane] += had;
    }
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csRanges(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = many(), deep = g.tiles->deep;
    [loop] for (uint k = 0; k < 4u; ++k) {
        const uint i = group.x * kBlock + k * 256u + lane;
        if (i >= n) return;
        const uint tile = g.from[i].key >> deep;
        if (i == 0u || g.from[i - 1u].key >> deep != tile) {
            g.ranges[tile].x = i;
            uint* some = someTiles(g.ranges, uint2(g.width, g.height));
            uint to;
            InterlockedAdd(some[0], 1u, to);
            some[kSomeWords + to] = tile;
            if (i == 0u) some[1] = 1u, some[2] = 1u;
        }
        if (i + 1u == n || g.from[i + 1u].key >> deep != tile) g.ranges[tile].y = i + 1u;
    }
}
