// Of the pixels in the open tiles (edges_pick.slang) those whose samples and the nearest round them see more than one triangle: a tile's lie
// together in the list.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "edges.slang"

groupshared uint groupMore[2], groupFrom;
static const uint kEach = 32u;  // csEach's threads
#ifdef EDGES_SEEN
static const uint kWide = 10u;  // a tile with the pixels round it
groupshared uint4 groupSeen[kWide * kWide];
#endif
[shader("compute")]
[numthreads(64, 1, 1)]
void csPick(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    EdgeTile tile = {};
    if (entry < g.read->count) tile = ((EdgeTile*)(g.read + 1))[entry];
    const int2 corner = cornerOf(tile.tile), p = corner + int2(lane & 7u, lane >> 3u);
    if (lane < 2u) groupMore[lane] = 0u;
#ifdef EDGES_SEEN
    const int2 cell = int2(lane % kWide, lane / kWide), at[2] = { corner + cell - 1, corner + int2((lane + 64u) % kWide, (lane + 64u) / kWide) - 1 };
    const uint many = lane + 64u < kWide * kWide ? 2u : 1u;
    [ForceUnroll] for (uint k = 0; k < 2; ++k) {
        if (k >= many) break;
        const int2 q[1] = { inView(at[k]) };
        uint id[4];
        seenAt<1>(q, id);
        groupSeen[lane + 64u * k] = has(at[k]) ? uint4(id[0], id[1], id[2], id[3]) : uint4(~0u);
    }
#endif
    GroupMemoryBarrierWithGroupSync();
    if (has2(tile.open, lane) && has(p)) {
        uint id[16];
#ifdef EDGES_SEEN
        [ForceUnroll] for (uint k = 0; k < 16; ++k) id[k] = groupSeen[kWide * ((lane >> 3u) + 1u) + (lane & 7u) + 1u + uint(kNear[k].y * int(kWide) + kNear[k].x)][kNear[k].z];
#else
        [ForceUnroll] for (uint k = 0; k < 16; ++k) id[k] = has(p + kNear[k].xy) ? loadMS(g.ids, p + kNear[k].xy, kNear[k].z) : ~0u;
#endif
        bool more = false;
        [ForceUnroll] for (uint k = 1; k < 16; ++k) more = more || (id[k] != id[0] && id[k] != ~0u);
        if (more) InterlockedOr(groupMore[lane >> 5u], 1u << (lane & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 more = uint2(groupMore[0], groupMore[1]);
    if (all(more == 0u)) return;
    if (lane == 0u) groupFrom = listed(g.write, count2(more), kEach);
    GroupMemoryBarrierWithGroupSync();
    const uint to = groupFrom + rank2(more, lane);
    if (has2(more, lane) && to < g.frame->pixels) pixelsOf(g.write)[to] = uint(p.x) | uint(p.y) << 16u;
}
