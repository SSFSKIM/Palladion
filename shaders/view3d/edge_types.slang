// What the passes that clean a sharp picture's edges leave each other (cpp's edge_step.h says what they do and in which order).
#pragma once
#include "sample_layout.slang"

// Of the frame, after the step's records: cpp's abi::EdgeFrame. Then the meshes' rings, an EdgeRing each, and the tables of
// the look (finished.slang).
struct EdgeFrame {
    uint2* half;        // half planes over the 64 places, by the way they face and by how far the pixel's middle lies in
    float apart;        // from how much on the picture round a pixel differs visibly (OKLab times 100)
    uint look;
    uint triangles, pixels, shares;  // the pools' room
    uint counts;        // bytes from a view's report to its EdgeCounts
    float2 depth;       // Lit::depth's
    float pixel;        // SurfaceCamera::pixel, and
    float perspective;  // its
    uint tables;        // words from the end of this
    uint thin;          // 1: a pixel is opened too by what is narrower than it (edges_name.slang)
    uint pad[2];
};
// Where the triangles on the other sides of a triangle's three are.
struct EdgeRing {
    uint* sides;   // three for each, by number in the mesh: itself where a side is the surface's end. Null for a formula's surface,
    uint across;   // whose cells of two triangles lie in rows of so many,
    uint cells;    // so many in all
};
EdgeRing* ringsOf(EdgeFrame* f) { return (EdgeRing*)(f + 1); }

// Every list begins with the groups of the dispatch over it and how many it has: a pass writes the next one's while it
// reads its own, which have to be in different memory for that. Cleared to zero before.
struct EdgeList { uint groups[3], count; };
static const uint kEdgeRow = 256u;  // the groups of a dispatch lie in rows of so many: one row holds too few at 4K
// Lists `more` and makes the dispatch reach them, `per` to a group. Returns where they begin.
uint listed(EdgeList* list, uint more, uint per) {
    uint* at = (uint*)list;
    uint n;
    InterlockedAdd(at[3], more, n);
    const uint groups = (n + more + per - 1u) / per;
    InterlockedMax(at[0], min(groups, kEdgeRow));
    InterlockedMax(at[1], (groups + kEdgeRow - 1u) / kEdgeRow);
    InterlockedMax(at[2], 1u);
    return n;
}

// After a view's report, and read back with it: the crowded pixels, and how much of the pools was asked for. The tiles'
// ranges (finished.slang) follow, two words each.
struct EdgeCounts {
    EdgeList crowd;
    uint triangles, pixels, shares;
    uint cut;      // tiles that have more triangles in reach than they may name
    uint room[4];  // of the three
};
uint2* rangesOf(EdgeCounts* counts) { return (uint2*)(counts + 1); }

// The tiles that are looked at: after the list, a number each. Then the open ones, after a list of their own:
struct EdgeTile {
    uint tile, pad;
    uint2 open;    // its pixels to be cleaned, row after row
};
// The pixels to be cleaned, after their list and this:
struct EdgeNamed { uint triangles, cut, pad[2]; };
struct EdgePixel {
    uint at;       // x | y << 16
    uint first;    // its tile's triangles in the pool
    uint count;    // how many, and:
    uint pad;
};
static const uint kEdgeSky = 1u << 31u;  // a sample round it sees nothing opaque
static const uint kEdgeCut = 1u << 30u;  // its tile has more triangles in reach than it may name
uint countOf(EdgePixel t) { return t.count & 0xffffu; }
// And of each its surfaces, after this: a word that says where they begin and in the upper four bits how many, 0 to leave the
// pixel as it is. Then the crowded pixels' numbers, and then the surfaces.
struct EdgeParts { uint shares, pad[3]; };
struct EdgeShare {
    uint triangle;
    uint normal;   // 0: the triangle's own; else in 16 and 16 bits
    uint2 places;
};
// A triangle over its tile: a side is a function of (x, y, 1), in pixels from the tile's corner, not below zero inside,
// and `z` the raster's depth.
struct EdgePlane {
    float3 a;
    uint id;
    float3 b;
    uint draw;
    float3 c;
    uint flat;   // its own normal in 28 bits, on the side that its corners wind for: a tube's far wall faces the other way
    float3 z;
    uint flags;  // kPlane...
};
uint* partsOf(EdgeParts* p) { return (uint*)(p + 1); }
uint* crowdedOf(EdgeParts* p, uint room) { return partsOf(p) + room; }
EdgeShare* sharesOf(EdgeParts* p, uint room) { return (EdgeShare*)(partsOf(p) + (2u * room + 3u) / 4u * 4u); }
static const uint kPlaneLeaves = 1u;  // an image cuts holes into it, or it is a card's: a pixel with it stays as it is

uint count2(uint2 m) { return countbits(m.x) + countbits(m.y); }
bool has2(uint2 m, uint k) { return (m[k >> 5u] >> (k & 31u) & 1u) != 0u; }
uint rank2(uint2 m, uint k) { return k < 32u ? countbits(m.x & ((1u << k) - 1u)) : countbits(m.x) + countbits(m.y & ((1u << (k - 32u)) - 1u)); }
// The places nearest to each sample: a quarter of the pixel, sixteen of them.
static const uint2 kQuarters[4] = {uint2(kPlaceQuarter0), uint2(kPlaceQuarter1), uint2(kPlaceQuarter2), uint2(kPlaceQuarter3)};
// And the place where the raster has that sample.
uint sampleAt(uint s) { return 8u + 16u * s; }
float2 placeAt(uint k) { return float2(kG2SampleX[k], kG2SampleY[k]) / 128.0; }
float2 middleOf(uint2 mask) {
    float2 sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.x >> k & 1u) != 0u ? float2(kG2SampleX[k], kG2SampleY[k]) : 0.0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.y >> k & 1u) != 0u ? float2(kG2SampleX[k + 32u], kG2SampleY[k + 32u]) : 0.0;
    return sum / (128.0 * float(max(count2(mask), 1u)));
}
