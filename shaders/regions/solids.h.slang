// What engine.solids.tiles and engine.solids give their readers (cpp's view3d/solids.h).
#pragma once
static const uint kSolidTile = 16u;  // px of the picture
// What is solid in a tile over the whole shutter: one over the distance along the view, the least and the most, no closer together than the truth; the
// least is 0 where at some pixel and moment there may be nothing. Whether something is there that is seen through. And how much the planes there lean: by
// what share of itself such a nearness changes for a pixel to the side, at the most.
struct SolidTile { float least, most; uint veiled; float lean; };
// What a reader asks of a tile, for each of its pixels.
static const uint ASKS_SOLID = 1u;  // the solid thing at eight moments, in the middle of each quarter's halves
static const uint ASKS_VEIL = 2u;   // and in the middle of each quarter that of the nearest thing that is seen through, with what of the light comes through all there is
// The pixels of the tiles that somebody asked for lie one tile after another, each row by row; a tile's word has what was asked for, and from bit 2 on one more than its
// place among them.
static const uint kSolidPixels = kSolidTile * kSolidTile;
bool hasSolids(uint asked) { return asked >> 2u != 0u; }
uint solidPlace(uint asked, uint2 pixel) { return ((asked >> 2u) - 1u) * kSolidPixels + pixel.y % kSolidTile * kSolidTile + pixel.x % kSolidTile; }
// Of a pixel, in the shutter's eighths: how near the thing is that one of its places sees then, one over the distance that the thing's own plane has in the middle of the
// pixel, 0 where nothing is. And which way that plane leans, two halves: by what share of itself the nearness changes for a pixel to the right and for one down.
struct SolidPixel { float4 near[2]; uint4 lean[2]; };
// In its quarters, two halves each: how near the nearest transparent thing is, and what comes through all there is.
struct VeilPixel { uint4 of; };
