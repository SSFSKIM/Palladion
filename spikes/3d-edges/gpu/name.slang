#include "clip_common.slang"
#ifdef FUSE
#include "plane.slang"
groupshared uint gKept;
#endif
#ifdef MORE
#define FROM g.scene->tiles.x * g.scene->tiles.y
#else
#define FROM 0
#endif
#ifndef HASH
#define HASH 1024
#endif
#ifndef STEPS
#define STEPS 1
#endif
static const uint kHash = HASH, kNamed = HASH * 7 / 8;
groupshared uint gHash[kHash];
groupshared uint gNamed[kNamed];
groupshared uint gCount[2];  // named, whether a sample sees the background
groupshared uint gFrom, gPixels;
static uint gTile;  // of the list
void name(uint id) {
    uint h = id * 2654435761u >> (HASH == 1024 ? 22 : HASH == 512 ? 23 : 24);
    [loop] for (uint k = 0; k < 48; ++k, h = (h + 1) & (kHash - 1)) {
        uint was = gHash[h];
        if (was == id) return;
        if (was != 0) continue;
        InterlockedCompareExchange(gHash[h], 0, id, was);
        if (was == id) return;
        if (was != 0) continue;
        uint n;
        InterlockedAdd(gCount[0], 1, n);
        if (n < kNamed) gNamed[n] = id;
        return;
    }
}
#ifdef LEAN
// Whether an open pixel of the tile is this one (from the tile's corner) or beside it: only what those see is named.
bool nearOpen(int2 q) {
    const uint2 open = g.open[g.list[4 + gTile]];
    bool any = false;
#ifdef QUICK  // open pixels are spread by one already
    if (all(q >= 0) && all(q < 8)) return (open[q.y >> 2] >> ((q.y & 3) * 8 + q.x) & 1) != 0;
#endif
    [ForceUnroll] for (int k = 0; k < 9; ++k) {
        const int2 o = q + int2(k % 3, k / 3) - 1;
        if (all(o >= 0) && all(o < 8)) any = any || (open[o.y >> 2] >> ((o.y & 3) * 8 + o.x) & 1) != 0;
    }
    return any;
}
#endif
void namePixel(int2 p) {
#ifdef LEAN
    if (!nearOpen(p - cornerOf(g.list[4 + gTile]))) return;
#endif
    if (any(p < 0) || any(p >= int2(g.scene->size))) return;
    uint last = 0;
    bool sky = false;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        const uint id = ids.Load(p, i);
        if (id == 0) sky = true;
        else if (id != last) name(id), last = id;
    }
    if (sky) gCount[1] = 1;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csName(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
    gTile = FROM + gid.x;
    const uint tile = g.list[4 + FROM + gid.x];
    const int2 corner = cornerOf(tile), p = corner + int2(lane & 7, lane >> 3);
    [ForceUnroll] for (uint k = 0; k < kHash / 64; ++k) gHash[lane * (kHash / 64) + k] = 0;
    if (lane < 2) gCount[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    namePixel(p);
    if (lane < 36) {
        const int k = int(lane);
        namePixel(corner + (k < 10 ? int2(k - 1, -1) : k < 20 ? int2(k - 11, 8) : k < 28 ? int2(-1, k - 20) : int2(8, k - 28)));
    }
    GroupMemoryBarrierWithGroupSync();
    uint done = 0, seen = min(gCount[0], kNamed);
    const bool crowded = seen >= 24;
#ifdef LATER  // left to the kernel with more steps and a larger table: its list grows down from the end of the tiles'
    if (crowded) {
        if (lane == 0) { uint n; InterlockedAdd(g.counts.later.x, 1, n); g.list[4 + s->tiles.x * s->tiles.y + n] = tile; }
        return;
    }
#endif
    // Beside what is seen; with STEPS again and again beside what that added, where triangles are small.
    [ForceUnroll] for (uint step = 0; step < STEPS; ++step) {
        GroupMemoryBarrierWithGroupSync();
        for (uint k = done + lane; k < seen && (step == 0 || crowded); k += 64) {
            const uint id = gNamed[k];
            const Chunk c = s->chunks[(id - 1) >> kChunkBits];
#ifdef RING
            [ForceUnroll] for (uint i = 0; i < 3; ++i) name(c.first + c.ring[3 * ((id - 1) & ((1u << kChunkBits) - 1)) + i] / 3);
#endif
            if (step > 0) continue;
            const uint n = id - c.first;
            if (n >= 1) name(id - 1);
            if (n >= 2) name(id - 2);
            if (n + 1 < c.count) name(id + 1);
            if (n + 2 < c.count) name(id + 2);
        }
        GroupMemoryBarrierWithGroupSync();
        done = seen, seen = min(gCount[0], kNamed);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint named = min(gCount[0], kNamed);
    if (lane == 0) {
        if (gCount[0] > kNamed) InterlockedAdd(g.counts.cut, 1);
        uint from;
        InterlockedAdd(g.counts.items, named, from);
        if (from + named > g.itemCapacity) from = ~0u;
        gFrom = from;
        uint n;
        InterlockedAdd(g.counts.pixels, countbits(g.open[tile].x) + countbits(g.open[tile].y), n);
#ifdef AFTER
        InterlockedMax(g.counts.areas.x, (n + countbits(g.open[tile].x) + countbits(g.open[tile].y) + 63) / 64);
#endif
        gPixels = n;
#ifdef FUSE
        gKept = 0;
#else
        Named t = { from, from == ~0u ? 0 : named, gCount[1], 0 };
        g.named[tile] = t;
#endif
    }
    GroupMemoryBarrierWithGroupSync();
#ifdef FUSE
    // Its sides at once, and only what touches an open pixel stays.
    for (uint k = lane; k < named && gFrom != ~0u; k += 64) {
        uint box;
        const Plane t = setUp(gNamed[k], corner, box);
        const uint2 touch = t.id != 0 ? touchOf(t, box, g.open[tile]) : 0;
        if (!any(touch)) continue;
        uint i;
        InterlockedAdd(gKept, 1, i);
        g.planes[gFrom + i] = t, g.touch[gFrom + i] = touch;
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) { Named t = { gFrom, gFrom == ~0u ? 0 : gKept, gCount[1], 0 }; g.named[tile] = t; }
#else
    for (uint k = lane; k < named && gFrom != ~0u; k += 64) { Item i = { gNamed[k], tile }; g.items[gFrom + k] = i; }
#endif
    const uint2 open = g.open[tile];
    if ((open[lane >> 5] >> (lane & 31) & 1) != 0)
        g.pixels[gPixels + countbits(open.x & (lane < 32 ? (1u << lane) - 1 : ~0u)) + (lane < 32 ? 0 : countbits(open.y & ((1u << (lane - 32)) - 1)))] = uint(p.x) | uint(p.y) << 16;
}
[shader("compute")]
[numthreads(1, 1, 1)]
void csArgs() { g.counts.items = min(g.counts.items, g.itemCapacity), g.counts.ordinary = g.counts.items, g.counts.setup = uint3((g.counts.items + 63) / 64, 1, 1), g.counts.areas = uint3((g.counts.pixels + 63) / 64, 1, 1), g.counts.dense = uint3(0, 1, 1); }
