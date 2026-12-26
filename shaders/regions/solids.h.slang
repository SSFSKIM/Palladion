// What engine.solids.tiles and engine.solids give their readers (cpp's view3d/solids.h).
#pragma once
static const uint kSolidTile = 16u;  // px of the picture
// What is solid in a tile over the whole shutter: one over the distance along the view, the least and the most, no closer together than the truth; the
// least is 0 where at some pixel and moment there may be nothing. And whether something is there that is seen through.
struct SolidTile { float least, most; uint veiled, pad; };
// What a reader asks of a tile, for each of its pixels.
static const uint ASKS_SOLID = 1u;  // one over the distance of the solid thing at eight moments, in the middle of each quarter's halves
static const uint ASKS_VEIL = 2u;   // and in the middle of each quarter that of the nearest thing that is seen through, with what of the light comes through all there is
