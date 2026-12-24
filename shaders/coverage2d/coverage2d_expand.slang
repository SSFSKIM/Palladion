// Test-only: a composite that keeps every step, one after another: each
// pixel's record as a reader of the overlay finds it, and the tiles' records.
import palladion.gpu.push;
#include "overlay_record.slang"

struct Expand {
    uint4* pixels;
    [MayBeNull] uint4* tiles;  // null: motion.overlay.v1
    uint4* kept;
    uint4* records;
    uint width;
    uint height;
    uint step;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Expand> gExpand;

[shader("compute")]
[numthreads(16, 16, 1)]
void coverage_expand(uint3 id : SV_DispatchThreadID) {
    const uint2 xy = id.xy;
    if (xy.x >= gExpand.width || xy.y >= gExpand.height) return;
    gExpand.kept[(gExpand.step * gExpand.height + xy.y) * gExpand.width + xy.x] = overlayRecord(gExpand.pixels, gExpand.tiles, xy, gExpand.width);
    if (gExpand.tiles == nullptr || any(xy % OVERLAY_TILE != 0u)) return;
    const uint2 size = (uint2(gExpand.width, gExpand.height) + OVERLAY_TILE - 1u) / OVERLAY_TILE;
    const uint tile = xy.y / OVERLAY_TILE * size.x + xy.x / OVERLAY_TILE;
    gExpand.records[gExpand.step * size.x * size.y + tile] = gExpand.tiles[tile];
}
