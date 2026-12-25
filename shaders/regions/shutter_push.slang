// What shutter.slang's kernels and shutter_tiles.slang's have in common of their nodes' values (shutter_step.h).
#pragma once
#include "distinct.slang"

static const uint kTile = 16u;
struct Params {
    uint2 size, tiles;  // of a view, its margin included
    float apart, tolerance;
    uint most, least;
    uint views, flags;  // LAYERED, FOLLOWS
    uint fits;    // of the motions that reach a tile: at most kGiven, fewer in a test
    uint margin;  // px on each side, in whole tiles
    float close;  // px between a view's instants where they are few
    float far;    // what makes a kept depth (view3d/draw_code.slang) of the first view one over the distance, times something
    float range[2];   // with given views: draw_code.slang's, of each
    float4 depth;     // and what makes its raster's depth of a distance (view3d::raster_depth)
    float4 time[2];   // each view's instant, and from where to where it is looked up: of the shutter's 0 to 1
};
static const uint LAYERED = 1u;  // the views have a transparent layer
// The empty background, one colour wherever it is read, goes along with whatever else a tile has: where one view is all there
// is, the tiles of a thing that moves in front of it need no search then.
static const uint FOLLOWS = 2u;
// The camera's lens is open (view3d/lens.h), and sees past an edge without anything moving.
static const uint LENS_OPEN = 4u;
// An overlay of one step (overlay_record.slang), or nulls.
struct OverlayRef { uint4* pixels; uint4* tiles; };
