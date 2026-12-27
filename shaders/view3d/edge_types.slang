// What the passes that clean a sharp picture's edges leave each other (cpp's edge_step.h says what they do and in which order).
#pragma once
#include "sample_layout.slang"

// Of the frame, after the step's records: cpp's abi::EdgeFrame. Then the meshes' rings, an EdgeRing each, and the tables of
// the look (finished.slang).
struct EdgeFrame {
    uint2* half;        // half planes over the 64 places, by the way they face and by how far the pixel's middle lies in
    float apart;        // from how much on what a pixel's samples show differs visibly (OKLab times 100)
    uint look;
    uint triangles, pixels;  // the pools' room
    uint together;      // words from the end of this to the EdgeTogethers
    uint tables;        // words from the end of this
    float2 depth;       // Lit::depth's
    float pixel;        // SurfaceCamera::pixel, and
    float perspective;  // its
    uint shades;        // whether a surface that no sample sees may be shaded as shade.slang does
    float exposure;     // the finish's, by which the look sees the light (graph::look_param)
    float peak;         // the brightest that the display shows, in multiples of white
    uint pad;
};
// Where the triangles on the other sides of a triangle's three are.
struct EdgeRing {
    uint* sides;   // three for each, by number in the mesh; or kRingEnd and which of the mesh's ends it is. Null for a formula's surface,
    uint across;   // whose cells of two triangles lie in rows of so many,
    uint cells;    // so many in all. Of a mesh: with which others it stands, and one, or 0; and which of those it is
};
static const uint kRingEnd = 1u << 31u;
EdgeRing* ringsOf(EdgeFrame* f) { return (EdgeRing*)(f + 1); }
// Meshes that stand in one place, in which one that ends may go on in another (cpp's mesh_seams).
struct EdgeTogether {
    uint* seams;  // for each of them where its ends begin; and of each end two: the mesh across it, or kRingEnd, and the triangle
    uint first;   // words from the end of EdgeFrame to the frame's number of each one's first triangle
    uint pad;
};
// The triangle across an end; `id`, its own, where there is none.
uint acrossEnd(EdgeFrame* f, EdgeRing ring, uint end, uint id) {
    if (ring.across == 0u) return id;
    uint* words = (uint*)(f + 1);
    const EdgeTogether t = ((EdgeTogether*)(words + f->together))[ring.across - 1u];
    const uint from = t.seams[ring.cells];
    if (from == 0u) return id;
    uint* at = t.seams + from + 2u * end;
    const uint2 to = uint2(at[0], at[1]);
    if (to.x == kRingEnd) return id;
    const uint its = words[t.first + to.x];
    return its == 0u ? id : its + to.y;  // it has no numbers
}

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

// After a view's report, and read back with it: how much of the pools was asked for.
struct EdgeCounts {
    uint2 asked;  // of triangles and pixels
    uint2 room;   // of the two
    uint cut;     // tiles that have more triangles in reach than they may name
    uint pad[3];
};

// For each tile of the view which of its pixels, row after row, have samples that differ visibly, two words. Then the open
// tiles, after their list:
struct EdgeTile {
    uint tile, pad;
    uint2 open;    // its pixels that may have to be cleaned
};
// The pixels that are cleaned, after their list and this:
struct EdgeNamed { uint triangles, cut, pad[2]; };
struct EdgeCleaned {
    uint at;       // x | y << 16
    uint edge;     // what the view's textures are to hold of it: where its record is,
    uint2 ow, s;   // and its mean light, in halves
    uint2 pad;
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
static const uint kPlaneOpen = 2u;    // the one across its side c is not named; twice this: a; four times: b
static const uint kPlaneLast = 16u;   // there is none across its side c, where the mesh ends; and twice and four times this
static const uint kPlaneLeaves = 1u;  // an image cuts holes into it, or it is a card's: a pixel with it stays as it is

// The four words of each sample of a pixel that has no record of them: O.r O.g, O.b W, S.r S.g, S.b C (place_picture.slang).
uint4 wordsOfPixel(float4 ow, float4 s) { return uint4(packHalf2(ow.r, ow.g), packHalf2(ow.b, ow.w), packHalf2(s.r, s.g), packHalf2(s.b, max(-s.a, 0.0))); }

uint count2(uint2 m) { return countbits(m.x) + countbits(m.y); }
bool has2(uint2 m, uint k) { return (m[k >> 5u] >> (k & 31u) & 1u) != 0u; }
uint rank2(uint2 m, uint k) { return k < 32u ? countbits(m.x & ((1u << k) - 1u)) : countbits(m.x) + countbits(m.y & ((1u << (k - 32u)) - 1u)); }
// The places nearest to each sample: a quarter of the pixel, sixteen of them.
static const uint2 kQuarters[4] = {uint2(kPlaceQuarter0), uint2(kPlaceQuarter1), uint2(kPlaceQuarter2), uint2(kPlaceQuarter3)};
// And the place where the raster has that sample.
uint sampleAt(uint s) { return 8u + 16u * s; }
float2 placeAt(uint k) { return float2(kG2SampleX[k], kG2SampleY[k]) / 128.0; }
float2 middleOf(uint2 mask) {
    uint2 sum = 0u;  // by the bits of their positions, of which there are 128 in a pixel
    [ForceUnroll] for (uint b = 2; b < 7; ++b) sum += uint2(count2(mask & kPlaceX[b]), count2(mask & kPlaceY[b])) << b;
    return float2(sum) / (128.0 * float(max(count2(mask), 1u))) + 1.0 / 64.0;
}
// The sample nearest to these places.
uint nearestTo(uint2 places) {
    const float2 middle = middleOf(places);
    uint to = 0u;
    float best = 1e9;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float far = distance(placeAt(sampleAt(s)), middle);
        if (far < best) best = far, to = s;
    }
    return to;
}
