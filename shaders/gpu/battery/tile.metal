// tile.slang's entries that Slang cannot express: a fragment that reads the sample it draws into, and the tile kernel.
#include <metal_imageblocks>

struct TileVaryings {
    float3 world [[user(WORLDPOS)]];
    float3 normal [[user(NORMAL)]];
    uint value [[user(VALUE), flat]];
};
struct TileIn {
    uint4 a [[color(0), raster_order_group(0)]];
    uint4 b [[color(1), raster_order_group(0)]];
};
struct TileOut {
    uint4 a [[color(0)]];
    uint4 b [[color(1)]];
};
struct TileBlock {
    uint4 a [[color(0)]];
    uint4 b [[color(1)]];
};

// a = {fragments, mixes, 0, 0}, b = {values, 0, 0, fragments}: both targets are read and written.
fragment TileOut fsTileAdd(TileVaryings in [[stage_in]], TileIn at, TilePush_0 constant* gTile [[buffer(0)]]) {
    TileOut o;
    const uint one = uint(in.normal.z + in.world.z * 0.0f + 0.5f);
    o.a = uint4(at.a.x + one, tileMix_0(at.a.y, gTile->value_0), 0u, 0u);
    o.b = uint4(at.b.x + in.value, 0u, 0u, at.b.w + one);
    return o;
}

kernel void tkTileFold(imageblock<TileBlock, imageblock_layout_implicit> block,
                       ushort2 at [[thread_position_in_threadgroup]], uint2 p [[thread_position_in_grid]],
                       TilePush_0 constant* gTile [[buffer(0)]]) {
    if (p.x >= gTile->width_0 || p.y >= gTile->height_0) return;
    uint4 sum = uint4(0u);
    for (ushort s = 0; s < 4; ++s) {
        const TileBlock t = block.read(at, s, imageblock_data_rate::sample);
        sum += uint4(t.a.x, t.a.y, t.b.x, t.a.x == t.b.w ? 1u : 0u);
    }
    device uint* d = gTile->dst_0 + (p.y * gTile->width_0 + p.x) * 4u;
    d[0] = sum.x, d[1] = sum.y, d[2] = sum.z, d[3] = sum.w;
}
