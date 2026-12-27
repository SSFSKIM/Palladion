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
    if (at == 0u && tile == 0u) clearAsked();
}

#define LAY(NAME, TURNS, BLURS, SMEARS)         \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { layTile<TURNS, BLURS, SMEARS, true>(group, lane); }

LAY(layPlanes, false, false, false)
LAY(layTurnedPlanes, true, false, false)
LAY(layBlurredPlanes, false, true, false)
LAY(layBlurredTurnedPlanes, true, true, false)
LAY(laySmearedPlanes, false, false, true)
LAY(laySmearedTurnedPlanes, true, false, true)
LAY(laySmearedBlurredPlanes, false, true, true)
LAY(laySmearedBlurredTurnedPlanes, true, true, true)
