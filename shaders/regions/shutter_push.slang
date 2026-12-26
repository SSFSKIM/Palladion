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
    // One look at the mean of a pixel's light is its picture where that light lies no farther apart than this (alike.slang), and wherever
    // what is seen goes `slow` px or more while the shutter is open: schema::MovingPlaces, 0 for none.
    float apartOnScreen, slow;
    // TRIAL: the limits that were plain px: enoughIn's three, and how far a read may go between two instants
    float holds, alike, farthest, farWay;
    float fine;  // px: how fine a place is looked at along its way
    float unused;
};
static const uint LAYERED = 1u;  // the views have a transparent layer
// The empty background, one colour wherever it is read, goes along with whatever else a tile has: where one view is all there
// is, the tiles of a thing that moves in front of it need no search then.
static const uint FOLLOWS = 2u;
static const uint SHOW = 4u;  // TRIAL: the picture says what drew each pixel
// An overlay of one step (overlay_record.slang), or nulls.
struct OverlayRef { uint4* pixels; uint4* tiles; };
