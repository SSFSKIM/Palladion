// tile.slang's entries that Slang cannot express: a fragment that reads the sample it draws into, and the tile kernel.
#include <metal_imageblocks>

struct TileVaryings {
    float4 clip [[user(CLIPPOS)]];
    float3 world [[user(WORLDPOS)]];
    float3 normal [[user(NORMAL)]];
    uint value [[user(VALUE), flat]];
    uint triangle [[user(TRIANGLE), flat]];
};
struct TileWideVaryings {
    float3 world [[user(WORLDPOS)]];
    float3 normal [[user(NORMAL)]];
    uint value [[user(VALUE), flat]];
    float4 a [[user(WIDEA), flat]];
    float4 b [[user(WIDEB), flat]];
    float4 c [[user(WIDEC), flat]];
    float4 d [[user(WIDED), flat]];
    float4 e [[user(WIDEE), flat]];
    float4 f [[user(WIDEF), flat]];
    float4 g [[user(WIDEG), flat]];
    float4 h [[user(WIDEH), flat]];
    float4 i [[user(WIDEI), flat]];
    float4 j [[user(WIDEJ), flat]];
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

// a = {fragments, mixes, 0, 0}, b = {values, 0, 0, fragments}: both targets are read and written. `all` is the sum of what
// the vertex handed on, which never is the figure it is compared with, so all of it is read.
static inline TileOut tileMixed(TileIn at, uint value, float all, uint2 p, uint s, TilePush_0 constant* gTile) {
    TileOut o;
    const uint one = all == 1e30f ? 2u : 1u;
    o.a = uint4(at.a.x + one, tileMix_0(at.a.y, gTile->value_0), 0u, 0u);
    o.b = uint4(at.b.x + value, 0u, 0u, at.b.w + one);
    if (gTile->notes_0) gTile->notes_0[noteAt(gTile, value & 3u, p, s)] = value;
    return o;
}
fragment TileOut fsTileAdd(TileVaryings in [[stage_in]], TileIn at, float4 p [[position]], uint s [[sample_id]],
                           TilePush_0 constant* gTile [[buffer(0)]]) {
    const float all = dot(in.clip, float4(1.0f)) + dot(in.world + in.normal, float3(1.0f)) + float(in.triangle);
    return tileMixed(at, in.value, all, uint2(p.xy), s, gTile);
}
fragment TileOut fsTileAddWide(TileWideVaryings in [[stage_in]], TileIn at, float4 p [[position]], uint s [[sample_id]],
                               TilePush_0 constant* gTile [[buffer(0)]]) {
    const float4 wide = in.a + in.b * 2.0f + in.c * 3.0f + in.d * 4.0f + in.e * 5.0f + in.f * 6.0f + in.g * 7.0f + in.h * 8.0f +
                        in.i * 9.0f + in.j * 10.0f;
    return tileMixed(at, in.value, dot(wide, float4(1.0f)) + dot(in.world + in.normal, float3(1.0f)), uint2(p.xy), s, gTile);
}

static void tileFolded(imageblock<TileBlock, imageblock_layout_implicit> block, ushort2 at, uint2 p, TilePush_0 constant* gTile) {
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
kernel void tkTileFold(imageblock<TileBlock, imageblock_layout_implicit> block,
                       ushort2 at [[thread_position_in_threadgroup]], uint2 p [[thread_position_in_grid]],
                       TilePush_0 constant* gTile [[buffer(0)]]) {
    tileFolded(block, at, p, gTile);
}
// The same with a thread for every two by two pixels (TilePipelineDesc::each).
kernel void tkTileFours(imageblock<TileBlock, imageblock_layout_implicit> block,
                        ushort2 at [[thread_position_in_threadgroup]], uint2 square [[thread_position_in_grid]],
                        TilePush_0 constant* gTile [[buffer(0)]]) {
    for (ushort k = 0; k < 4; ++k) {
        const ushort2 in_square = ushort2(k & 1, k >> 1);
        tileFolded(block, at * ushort(2) + in_square, square * 2u + uint2(in_square), gTile);
    }
}
