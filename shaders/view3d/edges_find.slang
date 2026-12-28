// Of the pixels in the open tiles (edges_pick.slang) those whose samples and the nearest round them see more than one triangle: a tile's lie
// together in the list.
//
// A thing narrower than the samples lie apart goes through some pixels that no sample near sees it in. So every sample up to two pixels on is
// looked at, and the nearest that sees another draw is told with the pixel: from its triangle edges_pixel.slang goes on.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "edges.slang"

groupshared uint groupMore[2], groupFrom;
static const uint kEach = 32u;  // csEach's threads
static const int kRound = 2, kWide = 8 + 2 * kRound;  // a tile with the pixels round it
groupshared uint4 groupSeen[kWide * kWide];
groupshared uint4 groupDraws[kWide * kWide];  // whose those are, and one; 0 of what sees nothing opaque
uint cellOf(int2 q) { return uint((q.y + kRound) * kWide + q.x + kRound); }  // from the tile's corner

// The nearest sample's triangle, as seen from the pixel's middle, of a draw that none of its own and the nearest round it see, or 0.
uint farther(int2 at) {
    uint draws[16];
    [ForceUnroll] for (uint k = 0; k < 16; ++k) draws[k] = groupDraws[cellOf(at + kNear[k].xy)][kNear[k].z];
    // Mostly they are of two draws at the most.
    uint2 its = draws[0];
    bool more = false;
    [ForceUnroll] for (uint k = 1; k < 16; ++k)
        if (draws[k] != its.x) {
            if (its.y == its.x) its.y = draws[k];
            else more = more || draws[k] != its.y;
        }
    uint to = 0u;
    float least = 1e9;
    [loop] for (int c = 0; c < 25; ++c) {
        const int2 d = int2(c % 5, c / 5) - 2;
        const uint cell = cellOf(at + d);
        const uint4 those = groupDraws[cell];
        if (all(those == its.x || those == its.y || those == 0u)) continue;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const uint one = those[s];
            if (one == 0u || one == its.x || one == its.y) continue;
            bool known = false;
            if (more) [ForceUnroll] for (uint k = 1; k < 16; ++k) known = known || draws[k] == one;
            const float2 way = float2(d) + kEdgeSamples[s] - 0.5;
            const float far = dot(way, way);
            if (!known && far < least) least = far, to = groupSeen[cell][s];
        }
    }
    return to;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csPick(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    EdgeTile tile = {};
    if (entry < g.read->count) tile = ((EdgeTile*)(g.read + 1))[entry];
    const int2 corner = cornerOf(tile.tile), in = int2(lane & 7u, lane >> 3u), p = corner + in;
    if (lane < 2u) groupMore[lane] = 0u;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const uint cell = lane + 64u * k;
        if (cell >= uint(kWide * kWide)) break;
        const int2 q = corner + int2(cell % uint(kWide), cell / uint(kWide)) - kRound, at[1] = { inView(q) };
        uint id[4];
        seenAt<1>(at, id);
        const uint4 its = has(q) ? uint4(id[0], id[1], id[2], id[3]) : uint4(~0u);
        groupSeen[cell] = its;
        uint4 draws = 0u;
        if (its.x != ~0u) [ForceUnroll] for (uint s = 0; s < 4; ++s) draws[s] = its[s] == 0u ? 0u : s > 0u && its[s] == its[s - 1u] ? draws[s - 1u] : drawOf(g.shaded, its[s]) + 1u;
        groupDraws[cell] = draws;
    }
    GroupMemoryBarrierWithGroupSync();
    uint far = 0u;
    if (has2(tile.open, lane) && has(p)) {
        uint id[16];
        [ForceUnroll] for (uint k = 0; k < 16; ++k) id[k] = groupSeen[cellOf(in + kNear[k].xy)][kNear[k].z];
        bool more = false;
        [ForceUnroll] for (uint k = 1; k < 16; ++k) more = more || (id[k] != id[0] && id[k] != ~0u);
        far = farther(in);
        if (more || far != 0u) InterlockedOr(groupMore[lane >> 5u], 1u << (lane & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 more = uint2(groupMore[0], groupMore[1]);
    if (all(more == 0u)) return;
    if (lane == 0u) groupFrom = listed(g.write, count2(more), kEach);
    GroupMemoryBarrierWithGroupSync();
    const uint to = groupFrom + rank2(more, lane), room = g.frame->pixels;
    if (has2(more, lane) && to < room) pixelsOf(g.write)[to] = uint(p.x) | uint(p.y) << 16u, fartherOf(g.write, room)[to] = far;
}
