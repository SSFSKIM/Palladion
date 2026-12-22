// An overlay's record at a pixel (cpp/render/regions/.../composite.h): `pixels` row after row under motion.overlay.v1,
// where `tiles` is null, and under motion.overlay.v2 what the pixel's tile says.
static const uint OVERLAY_TILE = 16u, OVERLAY_STORED = 0xffffffffu;

// Of motion.overlay.v2: what the pixel's tile says.
uint4 overlayTile(uint4* tiles, uint2 xy, uint width) {
    const uint2 tile = xy / OVERLAY_TILE;
    return tiles[tile.y * ((width + OVERLAY_TILE - 1u) / OVERLAY_TILE) + tile.x];
}

// One exit: the read is inlined for every texel that a kernel composes, and an early return becomes a loop in each.
uint4 overlayRecord(uint4* pixels, uint4* tiles, uint2 xy, uint width) {
    uint4 record = uint4(0u);
    uint at = xy.y * width + xy.x;
    bool stored = true;
    if (tiles != nullptr) {
        const uint2 inside = xy % OVERLAY_TILE;
        record = overlayTile(tiles, xy, width);
        stored = record.x == OVERLAY_STORED;
        at = record.y + inside.y * OVERLAY_TILE + inside.x;
    }
    if (stored) record = pixels[at];
    return record;
}
