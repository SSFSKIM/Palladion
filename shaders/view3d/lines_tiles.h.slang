// What cpp's lines_tiles.cpp makes of a frame's lines (lines_tiles.slang) and lays by tiles (lines_lay.slang).
#pragma once
#include "lines.h.slang"
static const uint kSide = 16u;  // px, of a tile of the picture

// What of a piece a pixel asks, for a time in which it goes straight on: four words at a time. All of it goes on evenly from the shutter's opening
// to its close, where a part of the piece's way would lie if that went on so.
struct LineQuick {
    float4 opens;   // the line at the opening: its normal, how far off that lies; and how far from a pixel's middle it does anything
    float4 shuts;   // at the close; and the half width at the first end
    float4 a, b;    // when a joint passes: dot(xy, x) - z; and how near the first end is, and the second (QUICK_PARALLEL: how far)
    float4 on;      // which share of the piece is beside a pixel: dot(xy, x) - z; and QUICK_…
    uint4 color;    // two for each end: light times opacity, and the opacity, as halves
    float4 more;    // how much farther away it is at the close; 1 over the focal length; how much wider it is at the second end; the share of the shutter it is seen for
    float3 box;     // the pixel's square seen along it (Box)
    uint bend;      // QUICK_BENDS: two halves, by how much its way at either end goes to the side: at t it is t (1 - t) of that beside the straight one
    float4 ends;    // where its line begins along it at the opening and at the close; how long that is then
    float2 during;  // from when to when it is there
    uint first;     // where the records of its other times begin
    uint part;      // two halves: which part of the way between its two rows the piece is
};
static const uint QUICK_FAST = 1u;       // it crosses the pixel in less than a quarter of the shutter
static const uint QUICK_ENDS = 2u;       // the pixels beside it may see an end of its line
static const uint QUICK_HIDES = 4u;      // it covers what lies behind it
static const uint QUICK_UNTIL_A = 8u, QUICK_FROM_B = 16u;  // it is the pixel's until the joint passes, or from then on
static const uint QUICK_COMES = 32u;     // `during` is not all of the shutter
static const uint QUICK_ROUND = 64u;     // an end of it is so wide and so slow that it is seen as round
static const uint QUICK_POINT = 128u;    // it is shorter than a pixel
static const uint QUICK_PARALLEL = 256u; // lines of sight are parallel
static const uint QUICK_COLOR = 512u;    // its colour between its ends is none that lies evenly between theirs
static const uint QUICK_BENDS = 1024u;   // it goes to the side by a bend
static const uint QUICK_CAP = 11u, QUICK_CAP2 = 13u;  // the bits from here on: how either end is cut

// An entry of a tile's list: the piece, by its place in the order in which they are laid; which of its times (2 bits); whether something solid may
// hide it there; and a bit for each 8 by 4 pixels of the tile that it can touch.
static const uint ENTRY_PIECE = (1u << 20u) - 1u, ENTRY_TIME = 20u, ENTRY_HIDDEN = 1u << 22u, ENTRY_BLOCKS = 24u;
struct LineLists { uint entries, times, entriesRoom, timesRoom; };  // how many there are, and how many have room
// A tile is asked for what stands in it, for each pixel and moment (regions/solids.slang).
static const uint ASKS_SOLID = 1u, ASKS_VEIL = 2u;
// What is solid in a tile of the picture over the whole shutter: one over the distance, the least and the most, 0 where at some pixel or moment
// there is nothing; and whether something is there that is seen through.
struct SolidTile { float least, most; uint veiled, pad; };

uint2 tilesOf(uint2 size) { return (size + kSide - 1u) / kSide; }
// A tile's list: bases[tile / 256] and ends[tile] as csScan and csFill leave them.
uint2 listOf(uint* ends, uint* bases, uint room, uint tile) {
    const uint base = bases[tile / 256u];
    return min(base + uint2(tile % 256u != 0u ? ends[tile - 1u] : 0u, ends[tile]), room);
}
