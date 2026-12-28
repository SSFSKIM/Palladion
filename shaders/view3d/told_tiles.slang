// For engine.shutter.need (view3d/shutter.h): the tiles of a view where told.slang says that the shaders' answers change count as
// changing, beside those that moved.slang found.
#include "half16.slang"
#include "distinct.slang"
struct Marks {
    uint* told;
    List* own;    // moved.slang's
    uint tiles, layers;
};
[[vk::push_constant]] ConstantBuffer<Marks> g;
[shader("compute")]
[numthreads(64, 1, 1)]
void csToldTiles(uint at : SV_DispatchThreadID) {
    if (at >= g.tiles || g.told[at] == 0u) return;
    g.own[at].n |= kChanging;
    if (g.layers == 2u) g.own[2u * g.tiles + at].n |= kChanging;
}
