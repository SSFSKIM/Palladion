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

static inline uint noteAt(TilePush_0 constant* gTile, uint layer, uint2 p, uint s) {
    return ((layer * gTile->height_0 + p.y) * gTile->width_0 + p.x) * 4u + s;
}

// a = {fragments, mixes, 0, 0}, b = {values, 0, 0, fragments}: both targets are read and written.
fragment TileOut fsTileAdd(TileVaryings in [[stage_in]], TileIn at, float4 p [[position]], uint s [[sample_id]],
                           TilePush_0 constant* gTile [[buffer(0)]]) {
    TileOut o;
    const uint one = uint(in.normal.z + in.world.z * 0.0f + 0.5f);
    o.a = uint4(at.a.x + one, tileMix_0(at.a.y, gTile->value_0), 0u, 0u);
    o.b = uint4(at.b.x + in.value, 0u, 0u, at.b.w + one);
    if (gTile->notes_0) gTile->notes_0[noteAt(gTile, in.value & 3u, uint2(p.xy), s)] = in.value;
    return o;
}

kernel void tkTileFold(imageblock<TileBlock, imageblock_layout_implicit> block,
                       ushort2 at [[thread_position_in_threadgroup]], uint2 p [[thread_position_in_grid]],
                       TilePush_0 constant* gTile [[buffer(0)]]) {
    if (p.x >= gTile->width_0 || p.y >= gTile->height_0) return;
    uint4 sum = uint4(0u);
    for (ushort s = 0; s < 4; ++s) {
        const TileBlock t = block.read(at, s, imageblock_data_rate::sample);
        bool whole = t.a.x == t.b.w;
        // With notes, the sample was drawn over once with a value 4n + 1 and then with one of 4n + 3 alone.
        if (gTile->notes_0) {
            const uint one = gTile->notes_0[noteAt(gTile, 1u, p, s)];
            whole = whole && t.b.x == one + (t.a.x > 1u ? (t.a.x - 1u) * gTile->notes_0[noteAt(gTile, 3u, p, s)] : 0u);
        }
        sum += uint4(t.a.x, t.a.y, t.b.x, whole ? 1u : 0u);
    }
    device uint* d = gTile->dst_0 + (p.y * gTile->width_0 + p.x) * 4u;
    d[0] = sum.x, d[1] = sum.y, d[2] = sum.z, d[3] = sum.w;
}
