// The triangles that an open tile's pixels may show: those that its samples and the pixels' round it see, the two before and
// the two after each in the mesh, and those across their sides, which close the cracks that samples leave. Then their sides
// over the tile, once for all of its pixels.
//
// Whatever the threads do first, a tile names the same triangles and keeps them in the order of their numbers, so that the
// picture is the same.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "edges.slang"
#include "edges_plane.slang"

// The most that a tile names. Those that its samples see are at most 400, and are always named. What lies across their
// sides is named a step at a time: the whole of a step, or nothing of it.
static const uint kMost = 512u;
static const uint kTable = 1024u;
static const uint kSteps = 3u, kSmall = 24u;  // with so many seen, triangles are small, and what is missed is steps away
groupshared uint groupTable[kTable];  // by a triangle's number, each once
groupshared uint groupNamed[kMost];
groupshared uint groupCount, groupKept, groupFirst, groupPixels, groupSkyRound[2];
groupshared uint groupSky[10];   // the tile's pixels and those round them, whether a sample sees nothing: ten bits a row
groupshared uint groupOpen[2];
groupshared uint2 groupTouch[kMost];
groupshared uint groupWay[kMost];  // its own normal in 28 bits, and:
static const uint kDrawn = 1u << 28u, kNarrow = 1u << 29u;  // from this side; across, less than a pixel
groupshared uint groupKeep[kMost / 32u];

void name(uint id) {
    if (groupCount > kMost) return;  // the step is left out whatever comes
    uint h = id * 2654435761u >> 22u;
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        uint was = groupTable[h];
        if (was == id) return;
        if (was != 0u) continue;
        InterlockedCompareExchange(groupTable[h], 0u, id, was);
        if (was == id) return;
        if (was != 0u) continue;
        uint n;
        InterlockedAdd(groupCount, 1u, n);
        if (n < kMost) groupNamed[n] = id;
        return;
    }
}
// Of a pixel about the tile's corner, if an open one is beside it, or one may be opened by what is thin.
void namePixel(int2 corner, int2 q, uint2 open) {
    bool near = (g.frame->thin & 1u) != 0u;
    [ForceUnroll] for (int k = 0; k < 9; ++k) {
        const int2 o = q + int2(k % 3, k / 3) - 1;
        if (all(o >= 0) && all(o < 8)) near = near || has2(open, uint(o.x + 8 * o.y));
    }
    const int2 p = corner + q;
    if (!near || any(p < int2(g.from)) || any(p >= int2(g.to))) return;
    uint id[4], last = 0u;
    seenAt(p, id);
    bool sky = false;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        if (id[s] == 0u) sky = true;
        else if (id[s] != last) name(id[s]), last = id[s];
    }
    if (sky) InterlockedOr(groupSky[q.y + 1], 1u << uint(q.x + 1));
}
uint rankOf(uint k) {
    uint n = countbits(groupKeep[k >> 5u] & ((1u << (k & 31u)) - 1u));
    for (uint w = 0; w < k >> 5u; ++w) n += countbits(groupKeep[w]);
    return n;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csName(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    const bool some = entry < g.open->count;
    EdgeTile tile = {};
    if (some) tile = openTiles()[entry];
    const int2 corner = cornerOf(tile.tile);
    [ForceUnroll] for (uint k = 0; k < kTable / 64u; ++k) groupTable[lane * (kTable / 64u) + k] = 0u;
    if (lane < 10u) groupSky[lane] = 0u;
    if (lane < 2u) groupOpen[lane] = tile.open[lane];
    if (lane < kMost / 32u) groupKeep[lane] = 0u;
    if (lane == 0u) groupCount = 0u, groupKept = 0u, groupFirst = 0u, groupPixels = 0u, groupSkyRound[0] = 0u, groupSkyRound[1] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (some) {
        namePixel(corner, int2(lane & 7u, lane >> 3u), tile.open);
        const int k = int(lane);
        if (k < 36) namePixel(corner, k < 10 ? int2(k - 1, -1) : k < 20 ? int2(k - 11, 8) : k < 28 ? int2(-1, k - 20) : int2(8, k - 28), tile.open);
    }
    GroupMemoryBarrierWithGroupSync();
    uint done = 0u, seen = groupCount;  // at most 400
    GroupMemoryBarrierWithGroupSync();  // before any names more
    const bool small = seen >= kSmall;
    bool cut = false;
    [ForceUnroll] for (uint step = 0; step < kSteps; ++step) {
        for (uint k = done + lane; k < seen; k += 64u) {
            const uint id = groupNamed[k];
            const Numbered n = numbered(id);
            if (!hasSides(n.chunk)) continue;
            const uint3 three = beside(id, n);
            name(three.x), name(three.y), name(three.z);
            if (step > 0u) continue;
            const uint within = (id - 1u) & ((1u << g.shaded->bits) - 1u);  // of its chunk, at whose ends the draw may end
            if (within >= 1u) name(id - 1u);
            if (within >= 2u) name(id - 2u);
            if (within + 1u < n.chunk.triangles) name(id + 1u);
            if (within + 2u < n.chunk.triangles) name(id + 2u);
        }
        GroupMemoryBarrierWithGroupSync();
        const uint now = groupCount;
        cut = cut || now > kMost;
        const uint next = now > kMost ? seen : now;
        done = small ? seen : next, seen = next;
        if (cut) done = seen;
        GroupMemoryBarrierWithGroupSync();
    }

    // In the order of their numbers.
    uint size = 64u;
    while (size < seen) size *= 2u;
    for (uint k = lane; k < size; k += 64u) if (k >= seen) groupNamed[k] = ~0u;
    for (uint whole = 2u; whole <= size; whole *= 2u)
        for (uint apart = whole / 2u; apart != 0u; apart /= 2u) {
            GroupMemoryBarrierWithGroupSync();
            for (uint k = lane; k < size / 2u; k += 64u) {
                const uint i = k / apart * 2u * apart + k % apart, j = apart == whole / 2u ? i ^ (whole - 1u) : i + apart;
                const uint a = groupNamed[i], b = groupNamed[j];
                if (a > b) groupNamed[i] = b, groupNamed[j] = a;
            }
        }
    GroupMemoryBarrierWithGroupSync();

    for (uint k = lane; k < seen; k += 64u) {
        const SetUp t = setUp(groupNamed[k], corner);
        groupTouch[k] = t.touch;
        groupWay[k] = t.plane.id != 0u ? octahedral(t.way, 14) | kDrawn | (t.narrow < 1.0 ? kNarrow : 0u) : 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    // What is narrower than a pixel can lie between all the samples of it and of those round it. Where it is a thing's
    // outline, or a bend in it, each pixel that it touches is opened.
    if ((g.frame->thin & 1u) != 0u)
        for (uint k = lane; k < seen; k += 64u) {
            const uint2 touch = groupTouch[k];
            if (all(touch == 0u) || (groupWay[k] & kNarrow) == 0u) continue;
            const uint id = groupNamed[k];
            const uint3 three = beside(id, numbered(id));
            const float3 way = fromOctahedral(groupWay[k], 14);
            bool ends = false;
            [ForceUnroll] for (uint i = 0; i < 3; ++i) {
                if (three[i] == id) { ends = true; continue; }
                uint low = 0u, high = seen;
                [ForceUnroll] for (uint s = 0; s < 10; ++s) {
                    const uint middle = (low + high) / 2u;
                    if (low < high) { if (groupNamed[middle] < three[i]) low = middle + 1u; else high = middle; }
                }
                if (low < seen && groupNamed[low] == three[i])
                    ends = ends || (groupWay[low] & kDrawn) == 0u || dot(fromOctahedral(groupWay[low], 14), way) < 0.9;
            }
            if (ends) InterlockedOr(groupOpen[0], touch.x), InterlockedOr(groupOpen[1], touch.y);
        }
    GroupMemoryBarrierWithGroupSync();

    const uint2 open = uint2(groupOpen[0], groupOpen[1]);
    for (uint k = lane; k < seen; k += 64u)
        if (any((groupTouch[k] & open) != 0u)) InterlockedOr(groupKeep[k >> 5u], 1u << (k & 31u)), InterlockedAdd(groupKept, 1u);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u && some) {
        uint first;
        InterlockedAdd(named()->triangles, groupKept, first);
        if (first + groupKept > g.frame->triangles) first = ~0u;  // the frame is drawn again with room for them
        groupFirst = first;
        groupPixels = listed(g.pixels, count2(open), 64u);
        if (cut) InterlockedAdd(named()->cut, 1u);
        // Round which of its pixels a sample sees nothing opaque.
        [ForceUnroll] for (uint y = 0; y < 8; ++y) {
            const uint row = groupSky[y] | groupSky[y + 1u] | groupSky[y + 2u];
            groupSkyRound[y >> 2u] |= ((row | row >> 1u | row >> 2u) & 255u) << (8u * (y & 3u));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (!some) return;
    if (has2(open, lane)) {
        const uint n = groupPixels + rank2(open, lane);
        if (n < g.frame->pixels) {
            const int2 p = corner + int2(lane & 7u, lane >> 3u);
            const bool sky = (groupSkyRound[lane >> 5u] >> (lane & 31u) & 1u) != 0u;
            openPixels()[n] = {uint(p.x) | uint(p.y) << 16u, groupFirst, (groupFirst == ~0u ? 0u : groupKept) | (sky ? kEdgeSky : 0u) | (cut ? kEdgeCut : 0u), 0u};
        }
    }
    if (groupFirst == ~0u) return;
    for (uint k = lane; k < seen; k += 64u) {
        if ((groupKeep[k >> 5u] >> (k & 31u) & 1u) == 0u) continue;
        const uint n = groupFirst + rankOf(k);
        touches()[n] = groupTouch[k] & open;
        planes()[n] = setUp(groupNamed[k], corner).plane;
    }
}
