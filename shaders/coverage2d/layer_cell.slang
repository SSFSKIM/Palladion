// A cell of a kept layer's tile (layer_layout.h), as layer_read.cpp's LayerCell.
#pragma once
bool layerFine(uint word) { return (word & 7u) >= uint(LAYER_FULL); }  // it has a value a cell
uint2 layerPairs(uint c) { return uint2(c & 0x00FF00FFu, (c >> 8) & 0x00FF00FFu); }  // r and b, g and a
// The value `at` fifteenths of the way from one to the other, a byte a channel, in 64ths.
uint2 layerBetween(uint from, uint to, uint at) {
    const uint w = (at * 273u + 32u) >> 6;
    return (((64u - w) * layerPairs(from) + w * layerPairs(to) + 0x00200020u) >> 6) & 0x00FF00FFu;
}
// Of one that is fine (LAYER_FULL with LAYER_CELLS_PLAIN alone), whose cells begin at `cells`; `col` and `row` count from the first of the border.
uint2 layerCellPairs(uint word, uint* cells, uint col, uint row) {
#ifdef LAYER_CELLS_PLAIN
    if ((word & 7u) == uint(LAYER_FULL)) return layerPairs(cells[row * uint(LAYER_PITCH) + col]);
#endif
    const uint4 block = ((uint4*)cells)[(row >> 2) * uint(LAYER_BLOCKS) + (col >> 2)];
    const uint k = 4u * (row & 3u) + (col & 3u);
    // No branch: a pixel's 48 cells each with some took the driver minutes to compile.
    const bool own = block.x < block.y;
    const uint cell = cells[own ? block.y + k : 0u], at = ((k < 8u ? block.z : block.w) >> (4u * (k & 7u))) & 15u;
    return select(own, layerPairs(cell), layerBetween(block.x, block.y, at));
}
uint layerCell(uint word, uint* cells, uint col, uint row) {
    const uint2 two = layerCellPairs(word, cells, col, row);
    return two.x | (two.y << 8);
}
