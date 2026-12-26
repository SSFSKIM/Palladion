// The brightest light of each 8 x 8 tile of a stored view (cpp/graph's forms.h, y10.v3): a word a tile, row after row, where the
// view's store begins, before its records. Whoever looks for what is brighter than a level reads one word there in place of 64 pixels.
//
// A word is a float, 0 before the view's first pixel, and never below what any pixel of its tile can show, whatever overlay weighs
// the pixel's places. Whoever writes a pixel raises it.
//
// Include as "palladion/tile_light.slang". It has no push block and no module state.
#pragma once
#include "palladion/look_most.slang"

static const uint LIGHT_TILE = 8u;  // forms.h's kLightTile
uint lightTile(uint2 p, uint width) { return p.y / LIGHT_TILE * ((width + LIGHT_TILE - 1u) / LIGHT_TILE) + p.x / LIGHT_TILE; }
// The records that the words take the place of: a pixel's number of its record begins after them.
uint lightRecords(uint2 size) {
    const uint2 tiles = (size + LIGHT_TILE - 1u) / LIGHT_TILE;
    return (tiles.x * tiles.y + 15u) / 16u;
}

// The most that light can come to on a screen, `shown` without a look and `lit` through any; and a little, for the halves that hold it.
float brightOf(float3 shown, float3 lit) { return 1.01 * (max(max(shown.x, shown.y), shown.z) + LOOK_MOST * max(max(lit.x, lit.y), lit.z)); }

// The threads of a group all find the word as it was, so those that run together and are of one tile write once between them.
void raiseLight(uint* store, uint2 p, uint width, float bright) {
    const uint at = lightTile(p, width);
    if (!(bright > asfloat(store[at]))) return;
    const uint2 ends = WaveActiveMax(uint2(at, ~at));
    if (ends.x == ~ends.y) {
        const float most = WaveActiveMax(bright);
        if (WaveIsFirstLane()) InterlockedMax(store[at], asuint(most));
    } else InterlockedMax(store[at], asuint(bright));
}
