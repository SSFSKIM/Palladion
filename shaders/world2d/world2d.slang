// engine.world2d: layers that all face the camera (world_lay.slang). What lays planes among them is another module, so that
// a scene without any has it neither to compile nor to read.
static const bool kHasPlanes = false;
#include "world_lay.slang"

#define LAY(NAME, TURNS, BLURS, SMEARS, SHARES) \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { layTile<TURNS, BLURS, SMEARS, false, SHARES>(group, lane); }

LAY(lay, false, false, false, false)
LAY(layTurned, true, false, false, false)
LAY(layBlurred, false, true, false, false)
LAY(layBlurredTurned, true, true, false, false)
LAY(laySmeared, false, false, true, false)
LAY(laySmearedTurned, true, false, true, false)
LAY(laySmearedBlurred, false, true, true, false)
LAY(laySmearedBlurredTurned, true, true, true, false)
LAY(layShared, false, false, true, true)
LAY(laySharedTurned, true, false, true, true)
LAY(laySharedBlurred, false, true, true, true)
LAY(laySharedBlurredTurned, true, true, true, true)
