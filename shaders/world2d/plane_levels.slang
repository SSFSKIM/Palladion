// Where the cells of a plane's picture lie (world_layout.h, PLANE_MOST_LEVELS): of one with so many tiles, level `k`, by its
// place after the tiles' words, in cells.
#pragma once
uint2 levelSize(uint2 tiles, uint k) { return (16u * tiles) >> k; }
uint levelFirst(uint2 tiles, uint k) {
    uint at = 0u;
    for (uint i = 0u; i < k; ++i) {
        const uint2 size = levelSize(tiles, i);
        at += size.x * size.y;
    }
    return at;
}
uint2* planeCells(uint* plane, uint2 tiles) { return (uint2*)(plane + ((tiles.x * tiles.y + 3u) & ~3u)); }
