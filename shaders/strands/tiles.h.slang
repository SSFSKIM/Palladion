// What engine.strands.tiles makes of a frame's strands and engine.strands.drawn lays (cpp's strands.h): which pieces come into which tile of the picture, all
// tiles' one after another, the nearest first in each.
#pragma once
#include "frame.h.slang"
static const uint kStrandTile = 8u;  // px
struct StrandsTiles {
    uint pairs, room;                // how many there are, and how many have room
    uint across, deep;               // tiles in a row; how many bits of a key say how near
    uint groups[3], pad;             // of kBlock pairs, for the order's passes
};
struct StrandPair { uint key, piece; };  // the tile above, how far away it is there below; and its first point
uint2 strandTiles(uint2 size) { return (size + kStrandTile - 1u) / kStrandTile; }
