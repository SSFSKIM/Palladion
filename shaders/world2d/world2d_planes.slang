// engine.world2d.planes: layers in the world and planes among them (world_lay.slang, world_planes.slang).
static const bool kHasPlanes = true;
#include "world_lay.slang"

[shader("compute")]
[numthreads(64, 1, 1)]
void findPlanes(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint at = 64u * (group.y * g.columns + group.x) + lane;
    if (at >= g.count * g.planes) return;
    const uint tile = g.begin + at / g.planes, p = at % g.planes;
    planeWords(tile)[p] = foundPlane(p, uint2(tile % across(), tile / across()));
    if (p == 0u) meets()[MEET_TILES + allTiles() + tile] = 0u;  // as none has been marked
    if (p == 0u && tile == 0u) meets()[0] = kMeetColumns, meets()[1] = 0u, meets()[2] = 1u, meets()[MEET_COUNT] = 0u;
}

#define LAY(NAME, TURNS, BLURS, SMEARS, MEETS)  \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { layTile<TURNS, BLURS, SMEARS, true, MEETS>(group, lane); }

LAY(layPlanes, false, false, false, false)
LAY(layTurnedPlanes, true, false, false, false)
LAY(layBlurredPlanes, false, true, false, false)
LAY(layBlurredTurnedPlanes, true, true, false, false)
LAY(laySmearedPlanes, false, false, true, false)
LAY(laySmearedTurnedPlanes, true, false, true, false)
LAY(laySmearedBlurredPlanes, false, true, true, false)
LAY(laySmearedBlurredTurnedPlanes, true, true, true, false)
LAY(meetPlanes, false, false, false, true)
LAY(meetTurnedPlanes, true, false, false, true)
LAY(meetBlurredPlanes, false, true, false, true)
LAY(meetBlurredTurnedPlanes, true, true, false, true)
LAY(meetSmearedPlanes, false, false, true, true)
LAY(meetSmearedTurnedPlanes, true, false, true, true)
LAY(meetSmearedBlurredPlanes, false, true, true, true)
LAY(meetSmearedBlurredTurnedPlanes, true, true, true, true)
