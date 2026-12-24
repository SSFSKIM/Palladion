// The pixels whose edges are cleaned: those with several surfaces, the eight round each, and with DIFFER those with another
// surface to one side. A thread for each tile, from the
// bits that find1.slang (QUICK) wrote.
#include "scene.slang"
struct Push { Scene* scene; uint2* open; uint* list; uint2* several; };  // list: as open.slang's
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> tags;
uint rowOf(int2 tile, int y) {  // ten bits: a row with a pixel of the tile on each side
    tile.y += y < 0 ? -1 : y > 7 ? 1 : 0, y &= 7;
    if (tile.y < 0 || tile.y >= int(g.scene->tiles.y)) return 0;
    uint2* at = g.several + tile.y * g.scene->tiles.x;
    const uint shift = (y & 3) * 8, word = y >> 2;
    uint row = (at[tile.x][word] >> shift & 255) << 1;
    if (tile.x > 0) row |= at[tile.x - 1][word] >> shift >> 7 & 1;
    if (tile.x + 1 < int(g.scene->tiles.x)) row |= (at[tile.x + 1][word] >> shift & 1) << 9;
    return row;
}
uint2 spread(uint at) {
    const uint2 tiles = g.scene->tiles;
    const int2 tile = int2(at % tiles.x, at / tiles.x);
    uint2 open = 0;
    uint a = rowOf(tile, -1), b = rowOf(tile, 0);
    [ForceUnroll] for (int y = 0; y < 8; ++y) {
        const uint c = rowOf(tile, y + 1), any = a | b | c;
        open[y >> 2] |= ((any | any << 1 | any >> 1) >> 1 & 255) << ((y & 3) * 8);
        a = b, b = c;
    }
#ifdef DIFFER
    open |= g.several[at + tiles.x * tiles.y];
    // Across the tile's own border.
    const int2 corner = tile * 8, last = int2(g.scene->size) - 1;
    [ForceUnroll] for (int k = 0; k < 32; ++k) {
        const int side = k >> 3, i = k & 7;
        const int2 q = side == 0 ? int2(0, i) : side == 1 ? int2(7, i) : side == 2 ? int2(i, 0) : int2(i, 7), o = q + (side == 0 ? int2(-1, 0) : side == 1 ? int2(1, 0) : side == 2 ? int2(0, -1) : int2(0, 1));
        const uint a = tags[min(corner + q, last)], b = tags[clamp(corner + o, 0, last)];
        if (differ(a, b)) open[q.y >> 2] |= 1u << ((q.y & 3) * 8 + q.x);
    }
#endif
    g.open[at] = open;
    return open;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSpread(uint3 at : SV_DispatchThreadID) {
    const uint2 tiles = g.scene->tiles;
    const uint2 open = at.x < tiles.x * tiles.y ? spread(at.x) : 0;
    const uint all = WaveActiveCountBits(any(open)), before = WavePrefixCountBits(any(open));
    uint n = 0;
    if (WaveIsFirstLane() && all != 0) InterlockedAdd(g.list[0], all, n);
    n = WaveReadLaneFirst(n) + before;
    if (any(open)) g.list[4 + n] = at.x;
}
