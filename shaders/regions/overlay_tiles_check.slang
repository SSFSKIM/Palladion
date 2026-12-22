// Test only: motion.overlay.v2 of an overlay given pixel by pixel. A tile whose pixels are all equal is written as its
// value alone; the others are stored from the last place to the first. What the form leaves undefined holds a value
// that no test overlay has, so that a reader which takes it shows a wrong pixel.
#include "overlay_record.slang"

interface IInk {
    uint4 at(uint2 xy);
}

void writeOverlayTile<I : IInk>(I ink, uint2 extent, uint2 tile, uint4* pixels, uint4* tiles) {
    static const uint area = OVERLAY_TILE * OVERLAY_TILE;
    const uint2 grid = (extent + OVERLAY_TILE - 1u) / OVERLAY_TILE;
    if (any(tile >= grid)) return;
    const uint index = tile.y * grid.x + tile.x, first = (grid.x * grid.y - 1u - index) * area;
    const uint2 corner = tile * OVERLAY_TILE;
    const uint4 one = ink.at(corner);
    bool flat = true;
    for (uint k = 0; k < area; ++k) {
        const uint2 p = corner + uint2(k % OVERLAY_TILE, k / OVERLAY_TILE);
        if (all(p < extent) && any(ink.at(p) != one)) flat = false;
    }
    for (uint k = 0; k < area; ++k) {
        const uint2 p = corner + uint2(k % OVERLAY_TILE, k / OVERLAY_TILE);
        pixels[first + k] = !flat && all(p < extent) ? ink.at(p) : uint4(0x42004200u, 0x38004200u, 0x38003800u, 0x38003800u);
    }
    tiles[index] = flat ? one : uint4(OVERLAY_STORED, first, 0u, 0u);
}
