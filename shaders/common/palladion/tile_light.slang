// The brightest light of each 8 x 8 tile of a stored view (cpp/graph's forms.h, y10.v3): a word a tile, row after row, where the
// view's store begins, before its records. Whoever looks for what is brighter than a level reads one word there in place of 64 pixels.
//
// A word is a float, 0 before the view's first pixel, and what it says (lightUnder) is never below what any pixel of its tile can show,
// whatever overlay weighs the pixel's places. Whoever writes a pixel raises it.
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

// Up to here a word doesn't tell: one of 0 says no more. Most of most pictures is under it, and what is under it writes nothing.
static const float LIGHT_FLOOR = 0.5;

// The most that light can come to on a screen, `shown` without a look and `lit` through any; and a little, for the halves that hold it.
float brightOf(float3 shown, float3 lit) { return 1.01 * (max(max(shown.x, shown.y), shown.z) + lookMost(lit)); }

// Each pixel by itself: one write for all of a tile's threads that run together took longer than their own (study 10, section 10).
void raiseLight(uint* store, uint2 p, uint width, float bright) {
    if (bright > LIGHT_FLOOR) InterlockedMax(store[lightTile(p, width)], asuint(bright));
}
// Of a tile's word: what no pixel of it is above, its light times `exposure`. A look makes more of dim light than of bright, up to
// lookMost's half, so a word that was made of the light before it was dimmed says too little by as much.
float lightUnder(uint word, float exposure) { return max(asfloat(word), LIGHT_FLOOR) * exposure * (exposure < 1.0 ? 1.0 + LOOK_DIM : 1.0); }
