// A cell of a kept layer's tile (layer_layout.h), as layer_read.cpp's LayerCell.
#pragma once
bool layerFine(uint word) { return (word & 7u) >= uint(LAYER_FULL); }  // it has a value a cell
uint2 layerPairs(uint c) { return uint2(c & 0x00FF00FFu, (c >> 8) & 0x00FF00FFu); }  // r and b, g and a
// The value `w` sixteenths of the way from one to the other, a byte a channel.
uint2 layerBetween(uint from, uint to, uint w) {
    return (((16u - w) * layerPairs(from) + w * layerPairs(to) + 0x00080008u) >> 4) & 0x00FF00FFu;
}
// Of one that is fine, whose cells begin at `cells`; `col` and `row` count from the first of the border.
uint2 layerCellPairs(uint word, uint* cells, uint col, uint row) {
    if ((word & 7u) == uint(LAYER_FULL)) return layerPairs(cells[row * uint(LAYER_PITCH) + col]);
    const uint4 block = ((uint4*)cells)[(row >> 2) * uint(LAYER_BLOCKS) + (col >> 2)];
    const uint k = 4u * (row & 3u) + (col & 3u);
    if (block.x < block.y) return layerPairs(cells[block.y + k]);
    const uint at = ((k < 8u ? block.z : block.w) >> (4u * (k & 7u))) & 15u;
    return layerBetween(block.x, block.y, at + (at >> 3));
}
uint layerCell(uint word, uint* cells, uint col, uint row) {
    const uint2 two = layerCellPairs(word, cells, col, row);
    return two.x | (two.y << 8);
}
