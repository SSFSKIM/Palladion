// Which of a view's places are left to be asked of the light that comes to them (engine.arrived_kept's `asked`): by tiles of 8 x 8 places
// two words, bit x + 8 y of the place in the tile, and in a third how many of them there are; after them the tiles that have any, column | row << 16.
#pragma once

static const uint kArrivedHead = 8u, kArrivedOne = 4u, kArrivedCount = 7u, kArrivedTile = 3u;
struct ArrivedAsked {
    uint* at;
    uint2 tiles;  // of the view
    bool here(uint2 place) {
        const uint bit = (place.x & 7u) + 8u * (place.y & 7u);
        return (at[kArrivedHead + kArrivedTile * (place.y / 8u * tiles.x + place.x / 8u) + (bit >> 5)] >> (bit & 31u) & 1u) != 0u;
    }
    uint2 tile(uint n) {
        const uint w = at[kArrivedHead + kArrivedTile * tiles.x * tiles.y + n];
        return uint2(w & 0xffffu, w >> 16);
    }
};
