#pragma once
// How the places of a triangle lie in what opacity/kept.slang writes: `cells` along each of its two sides from the first corner,
// and each square of those cut in two, of which the half that lies in the triangle's other half has its square turned round.

// Of a draw; cpp/render/opacity/src/kept.cpp's.
struct KeptRow {
    uint at;         // its first place, from the product's beginning; with `cells` 0 what all of it takes
    uint cells;
    uint shift;      // so many of its triangles have one's places, in twos
    uint triangles;  // that have places
    uint copies;     // of its instances that have places of their own: the others have those of one of them
    uint rows;       // instances
    uint first[3];   // the first, in each of the structures that it can be met in
};
float2 middleOf(uint cell, uint cells) {
    const uint2 c = uint2(cell % cells, cell / cells);
    return c.x + c.y < cells ? (float2(c) + 1.0 / 3.0) / float(cells) : (float2(cells - 1u - c) + 2.0 / 3.0) / float(cells);
}
uint cellAt(float2 corner, uint cells) {
    const float2 v = saturate(corner) * float(cells);
    uint2 c = min(uint2(v), cells - 1u);
    if (c.x + c.y >= cells) c.y = cells - 1u - c.x;
    if (c.x + c.y + 1u < cells && dot(v - float2(c), float2(1.0)) > 1.0) c = cells - 1u - c;
    return c.y * cells + c.x;
}
