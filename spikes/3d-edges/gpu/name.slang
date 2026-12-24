#include "clip_common.slang"
static const uint kHash = 1024, kNamed = 896;
groupshared uint gHash[kHash];
groupshared uint gNamed[kNamed];
groupshared uint gCount[2];  // named, whether a sample sees the background
groupshared uint gFrom;
void name(uint id) {
    uint h = id * 2654435761u >> 22;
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
void namePixel(int2 p) {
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
    const uint tile = g.list[4 + gid.x];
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
    const uint seen = min(gCount[0], kNamed);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = lane; k < seen; k += 64) {
        const uint id = gNamed[k];
        const Chunk c = s->chunks[(id - 1) >> kChunkBits];
        const uint n = id - c.first;
#ifdef RING
        [ForceUnroll] for (uint i = 0; i < 3; ++i) name(c.first + c.ring[3 * ((id - 1) & ((1u << kChunkBits) - 1)) + i] / 3);
#endif
        if (n >= 1) name(id - 1);
        if (n >= 2) name(id - 2);
        if (n + 1 < c.count) name(id + 1);
        if (n + 2 < c.count) name(id + 2);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint named = min(gCount[0], kNamed);
    if (lane == 0) {
        if (gCount[0] > kNamed) InterlockedAdd(g.counts.cut, 1);
        uint from;
        InterlockedAdd(g.counts.items, named, from);
        if (from + named > g.itemCapacity) from = ~0u;
        gFrom = from;
        Named t = { from, named, gCount[1], 0 };
        g.named[tile] = t;
    }
    GroupMemoryBarrierWithGroupSync();
    if (gFrom == ~0u) return;
    for (uint k = lane; k < named; k += 64) { Item i = { gNamed[k], tile }; g.items[gFrom + k] = i; }
    if ((g.open[tile][lane >> 5] >> (lane & 31) & 1) != 0) {
        uint n;
        InterlockedAdd(g.counts.pixels, 1, n);
        g.pixels[n] = uint(p.x) | uint(p.y) << 16;
    }
}
[shader("compute")]
[numthreads(1, 1, 1)]
void csArgs() { g.counts.setup = uint3((g.counts.items + 63) / 64, 1, 1), g.counts.areas = uint3((g.counts.pixels + 63) / 64, 1, 1), g.counts.dense = uint3(0, 1, 1); }
