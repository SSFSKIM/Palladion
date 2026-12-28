// For engine.shutter.need (view3d/shutter.h): the tiles of a view where told.slang says that the shaders' answers change, there or in the
// pixels that border on them, count as changing, beside those that moved.slang found.
#include "half16.slang"
#include "distinct.slang"
#include "told_bits.slang"
struct Marks {
    uint* told;
    List* own;    // moved.slang's
    uint2 tiles;
    uint layers, unused;
};
[[vk::push_constant]] ConstantBuffer<Marks> g;
uint toldAt(int2 tile) { return all(tile >= 0) && all(tile < int2(g.tiles)) ? g.told[uint(tile.y) * g.tiles.x + uint(tile.x)] : 0u; }
[shader("compute")]
[numthreads(8, 8, 1)]
void csToldTiles(uint2 tile : SV_DispatchThreadID) {
    if (any(tile >= g.tiles)) return;
    const int2 t = int2(tile);
    const uint beside = (toldAt(t - int2(1, 0)) & kBesideRight) | (toldAt(t + int2(1, 0)) & kBesideLeft) | (toldAt(t - int2(0, 1)) & kBesideDown) | (toldAt(t + int2(0, 1)) & kBesideUp);
    if (toldAt(t) == 0u && beside == 0u) return;
    const uint at = tile.y * g.tiles.x + tile.x;
    g.own[at].n |= kChanging;
    if (g.layers == 2u) g.own[2u * g.tiles.x * g.tiles.y + at].n |= kChanging;
}
