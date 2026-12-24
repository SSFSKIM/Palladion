// Which pixels of a view are cleaned: those that differ visibly from one of the eight round them, by the colours that a viewer
// sees. First each tile's range of them (finished.slang), so that only tiles which differ from what is round them are looked
// at.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "edges.slang"
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"

bool has(int2 p) { return all(p >= int2(g.from)) && all(p < int2(g.to)); }

groupshared uint groupMost[6];
[shader("compute")]
[numthreads(8, 8, 1)]
void csRange(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane < 6u) groupMost[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint3 most = 0u, least = 0u;
    if (has(int2(t.xy))) {
        const uint3 v = shownSteps(shownLab(loadFinished(g.ow, g.s, int2(t.xy)), g.frame->look));
        most = v, least = kShownMost - v;
    }
    most = WaveActiveMax(most), least = WaveActiveMax(least);
    if (WaveIsFirstLane()) [ForceUnroll] for (uint c = 0; c < 3; ++c) InterlockedMax(groupMost[c], most[c]), InterlockedMax(groupMost[3u + c], least[c]);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) g.ranges[gid.y * tilesOf().x + gid.x] = uint2(packShown(uint3(groupMost[0], groupMost[1], groupMost[2])), packShown(uint3(groupMost[3], groupMost[4], groupMost[5])));
}

// A thread for each tile: a kernel that looks at its pixels too would read these nine in every thread.
[shader("compute")]
[numthreads(64, 1, 1)]
void csNear(uint3 t : SV_DispatchThreadID) {
    const int2 tiles = int2(tilesOf());
    if (t.x >= uint(tiles.x * tiles.y)) return;
    const int2 tile = int2(t.x % uint(tiles.x), t.x / uint(tiles.x));
    const int2 first = int2(g.from) / 8, last = int2(g.to - 1u) / 8;
    if (any(tile < first) || any(tile > last)) return;
    uint2 all9 = 0u;
    [ForceUnroll] for (int k = 0; k < 9; ++k) {
        const int2 q = clamp(tile + int2(k % 3, k / 3) - 1, first, last);
        all9 = joinRanges(all9, g.ranges[q.x + q.y * tiles.x]);
    }
    if (rangeApart(all9) > g.frame->apart) lookedAt()[listed(g.tiles, 1u, 1u)] = t.x;
}

groupshared uint groupShown[100];  // the tile's pixels and those round them
groupshared uint groupOpen[2];
[shader("compute")]
[numthreads(64, 1, 1)]
void csApart(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = gid.y * kEdgeRow + gid.x;
    const bool some = n < g.tiles->count;
    const uint tile = some ? lookedAt()[n] : 0u;
    const int2 corner = cornerOf(tile);
    if (some)
        for (uint i = lane; i < 100u; i += 64u) {
            const int2 p = clamp(corner + int2(i % 10u, i / 10u) - 1, int2(g.from), int2(g.to) - 1);
            groupShown[i] = packShown(shownSteps(shownLab(loadFinished(g.ow, g.s, p), g.frame->look)));
        }
    if (lane < 2u) groupOpen[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 at = uint2(lane & 7u, lane >> 3u);
    if (some && has(corner + int2(at))) {
        uint3 lo = kShownMost, hi = 0u;
        [ForceUnroll] for (uint k = 0; k < 9; ++k) {
            const uint3 v = unpackShown(groupShown[at.x + k % 3u + 10u * (at.y + k / 3u)]);
            lo = min(lo, v), hi = max(hi, v);
        }
        if (length((float3(hi) - float3(lo)) * kShownStep) > g.frame->apart) InterlockedOr(groupOpen[lane >> 5u], 1u << (lane & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u || !some) return;
    const uint2 open = uint2(groupOpen[0], groupOpen[1]);
    if (all(open == 0u)) return;
    openTiles()[listed(g.open, 1u, 1u)] = {tile, 0u, open};
}
