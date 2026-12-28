// What the kernels of engine.strands.body have among themselves (cpp's body.cpp).
#pragma once
#include "body.slang"

struct Ask {
    float3 base; float width;            // the colour that the rows' colours multiply, as it was stated; what their widths multiply
    float roughness, specular, tilt;
    uint colored;                        // whether the rows' colours are encoded
    uint strands, each;
    uint room, entries;                  // how many active cells there is room for, and how many entries of the bins
};
// The rows' columns, none where there is no such; a row's place and colour are three numbers, and so is the way out of the ground.
struct Rows {
    float* places;
    [MayBeNull] float* shown;
    [MayBeNull] float* widths;
    [MayBeNull] float* colors;
    [MayBeNull] float* ground;
};
bool numbers(float3 x) { return all((asuint(x) & 0x7f800000u) != 0x7f800000u); }
float3 threeOf(float* of, uint row) { return float3(of[3u * row], of[3u * row + 1u], of[3u * row + 2u]); }
float widthOf(Rows r, Ask* ask, uint row) {
    const float w = ask->width * (r.widths != nullptr ? r.widths[row] : 1.0);
    return numbers(w) ? max(w, 0.0) : 0.0;
}
bool placed(Rows r, uint row, out float3 p) {
    p = threeOf(r.places, row);
    if (r.shown != nullptr) {
        const float s = r.shown[row];
        if (!numbers(s) || s == 0.0) return false;
    }
    return numbers(p);
}

// What was counted: how much was needed of what there is room for, and how many cells of each level are asked, none if something had no room.
struct Counts {
    uint active, entries;                // needed
    uint cells[kLevels];
    uint room, entriesRoom;              // what there was
    uint wide;                           // of the pieces that come into many bins about how many, 16 at a time
};

// A piece of a strand in a bin's list: its ends in the bins' cube, 21 bits a side, the row that it begins with, and how thick it is at most (as a power of two).
struct Filed { uint a, b, c, d, e; };
