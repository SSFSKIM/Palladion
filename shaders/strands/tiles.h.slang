// What engine.strands.tiles makes of a frame's strands and engine.strands.drawn lays (cpp's strands.h): which pieces come into which tile of the picture, all
// tiles' one after another, the nearest first in each.
#pragma once
#include "frame.h.slang"
static const uint kStrandTile = 8u;  // px
struct StrandsTiles {
    uint pairs, room;                // how many there are, and how many have room
    uint across, deep;               // tiles in a row; how many bits of a key say how near
    uint groups[3];                  // of kBlock pairs, for the order's passes
    uint wide;                       // of the pieces that lie over many tiles how many, 16 at a time
};
struct StrandPair { uint key, piece; };  // the tile above, how far away it is there below; and its first point
// The ranges, one for each tile, end with how many tiles have any, as a dispatch's arguments, and then with those.
static const uint kSomeWords = 4u;
uint2 strandTiles(uint2 size) { return (size + kStrandTile - 1u) / kStrandTile; }
uint* someTiles(uint2* ranges, uint2 size) {
    const uint2 all = strandTiles(size);
    return (uint*)(ranges + all.x * all.y);
}
