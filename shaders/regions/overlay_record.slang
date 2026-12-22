// An overlay's record at a pixel (cpp/render/regions/.../composite.h): `pixels` row after row under motion.overlay.v1,
// where `tiles` is null, and under motion.overlay.v2 what the pixel's tile says.
static const uint OVERLAY_TILE = 16u, OVERLAY_STORED = 0xffffffffu;

uint4 overlayRecord(uint4* pixels, uint4* tiles, uint2 xy, uint width) {
    if (tiles == nullptr) return pixels[xy.y * width + xy.x];
    const uint2 tile = xy / OVERLAY_TILE, at = xy % OVERLAY_TILE;
    const uint4 all = tiles[tile.y * ((width + OVERLAY_TILE - 1u) / OVERLAY_TILE) + tile.x];
    if (all.x != OVERLAY_STORED) return all;
    return pixels[all.y + at.y * OVERLAY_TILE + at.x];
}
