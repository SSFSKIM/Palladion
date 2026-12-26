// engine.light_kept's product as its readers have it (cpp/render/kept: kept.h says what is in it).
#pragma once

// A section of `asked`: which places are left to be asked of one node's lamps, or of the light from all round.
struct Asked {
    uint* at;
    uint2 size;   // of the view, its margin with it
    uint bits;    // words a tile: kBitsOfLamps, kBitsOfRound
    uint2 tiles() { return (size + 7u) / 8u; }
    uint wordOf(uint2 tile) { return kAskedHead + bits * (tile.y * tiles().x + tile.x); }
    // Of a pixel, a bit for each lamp of the node, or bit 0.
    uint here(uint2 p) {
        const uint bit = (p.x & 7u) + 8u * (p.y & 7u), w = wordOf(p / 8u) + (bit >> 5), by = bit & 31u;
        uint o = 0u;
        for (uint k = 0; 2u * k < bits; ++k) o |= (at[w + 2u * k] >> by & 1u) << k;
        return o;
    }
    bool any(uint2 tile) {
        uint o = 0u;
        const uint w = wordOf(tile);
        for (uint k = 0; k < bits; ++k) o |= at[w + k];
        return o != 0u;
    }
    uint count() { return at[kAskedCount]; }
    uint list() { return kAskedHead + bits * tiles().x * tiles().y; }  // where the tiles that have any begin
    uint2 tile(uint n) {
        const uint w = at[list() + n];
        return uint2(w & 0xffffu, w >> 16);
    }
};
static const uint kAskedHead = 8u, kAskedOne = 4u, kAskedCount = 7u, kBitsOfLamps = 6u, kBitsOfRound = 2u;
