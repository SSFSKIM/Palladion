// engine.world2d.planes: the pixels that ask their looks (world_lay.slang, "What asks for its looks"), which are few. First a lane
// each, then a group each. g.begin: which part of them. A module of its own for what its lanes share, which is little, so that a
// Mac runs many groups at once.
static const bool kHasPlanes = true;
#define WORLD_LAYS_NOTHING
#include "world_lay.slang"

namespace few_things {
static const uint kMost = kFewItems;
#include "world_looks.slang"
}
namespace many_things {
static const uint kMost = kItems;
#include "world_looks.slang"
}

[shader("compute")] [numthreads(64, 1, 1)]
void askLooksOf(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { askTheirLooks(g.begin * g.part + 64u * group.x + lane); }
[shader("compute")] [numthreads(64, 1, 1)]
void looksAll(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { few_things::layByLooks<LOOKS_ALL>(group, lane); }
[shader("compute")] [numthreads(16, 1, 1)]
void looksFew(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { many_things::layByLooks<LOOKS_FEW>(group, lane); }
[shader("compute")] [numthreads(64, 1, 1)]
void looksMany(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { many_things::layByLooks<LOOKS_MANY>(group, lane); }
