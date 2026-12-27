// engine.world2d: layers that all face the camera (world_lay.slang). What lays planes among them is another module, so that
// a scene without any has it neither to compile nor to read.
static const bool kHasPlanes = false;
#include "world_lay.slang"

#define LAY(NAME, TURNS, BLURS, SMEARS)         \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { layTile<TURNS, BLURS, SMEARS, false, false>(group, lane); }

LAY(lay, false, false, false)
LAY(layTurned, true, false, false)
LAY(layBlurred, false, true, false)
LAY(layBlurredTurned, true, true, false)
LAY(laySmeared, false, false, true)
LAY(laySmearedTurned, true, false, true)
LAY(laySmearedBlurred, false, true, true)
LAY(laySmearedBlurredTurned, true, true, true)
