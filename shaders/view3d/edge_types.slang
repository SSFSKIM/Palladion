// What the passes that clean a sharp picture's edges leave each other (cpp's edge_step.h says what they do and in which order).
#pragma once
#include "sample_layout.slang"
#include "edge_surfaces.slang"

// Of the frame, after the step's records: cpp's abi::EdgeFrame. Then the meshes' rings, an EdgeRing each, and the tables of
// the look (finished.slang).
struct EdgeFrame {
    uint2* half;        // half planes over the 64 places, by the way they face and by how far the pixel's middle lies in
    float apart;        // from how much on what a pixel's samples show differs visibly (OKLab times 100)
    uint look;
    uint triangles, pixels, shares;  // the pools' room
    uint tables;        // words from the end of this
    float2 depth;       // Lit::depth's
    float pixel;        // SurfaceCamera::pixel, and
    float perspective;  // its
    uint shades;        // whether a surface that no sample sees may be shaded as shade.slang does
    float exposure;     // the finish's, by which the look sees the light (graph::look_param)
    float peak;         // the brightest that the display shows, in multiples of white
    uint pad;
    float2 disc;        // of a view that a lens looks through: a thing's disc in px is disc.x depth + disc.y. Else 0 and 0
    // Its cleaned pixels' records go on with their surfaces then (EdgeSurface), and it asks each for its light, not for its picture.
    bool lens() { return disc.x != 0.0; }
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

// After a view's report, and read back with it: how much of the pools was asked for.
struct EdgeCounts {
    uint asked[3];  // of triangles, pixels and shares
    uint cut;       // tiles that have more triangles in reach than they may name
    uint room[4];   // of the three
};

// For each tile of the view which of its pixels, row after row, have samples that differ visibly, two words. Then the open
// tiles, after their list:
struct EdgeTile {
    uint tile, pad;
    uint2 open;    // its pixels that may have to be cleaned
};
// The pixels to be cleaned, after their list and this:
struct EdgeNamed { uint triangles, cut, pad[2]; };
struct EdgePixel {
    uint at;       // x | y << 16
    uint first;    // the triangles that touch it, a number each in the pool of EdgePlanes: words of that pool too
    uint count;    // how many, and:
    uint pad;
};
static const uint kEdgeSky = 1u << 31u;  // a sample round it sees nothing opaque
uint countOf(EdgePixel t) { return t.count & 0xffffu; }
// And of each its surfaces, after this: a word that says where they begin and in the upper four bits how many, 0 to leave the
// pixel as it is. Then the surfaces.
struct EdgeParts { uint shares, pad[3]; };
struct EdgeShare {
    uint2 places;
    uint of;      // `by`: which of the pixel's own samples see it: what they show is its light. 0: none does, or it is shaded anew, and four words
    float depth;  // of light, as a sample stores them, lie after all of the pixel's shares, `lent` by four on. And its draw, one more; 0: the background
    uint by() { return of & 15u; }
    uint lent() { return of >> 4u & 15u; }
    uint draw() { return of >> 8u; }
};
EdgeShare shareOf(uint2 places, uint by, uint lent, uint draw, float depth) { return { places, by | lent << 4u | draw << 8u, depth }; }
// The surfaces that edges_shade.slang shades anew, after their list.
struct EdgeAnew {
    uint pixel;  // of the pixels to be cleaned; and from bit 24 on whose arrivals it has, as they are: of the pixel so many to the right and
    uint share;  // down, two less, three bits each, and its sample. Which of all shares it is
    uint light;  // and where its four words of light are among them, which are that sample's until then
    uint id;     // the triangle that has most of it
};
static const uint kEdgeAnewPixels = 1u << 24u;
EdgeAnew* anewOf(EdgeList* list) { return (EdgeAnew*)(list + 1); }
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
EdgeShare* sharesOf(EdgeParts* p, uint room) { return (EdgeShare*)(partsOf(p) + (room + 3u) / 4u * 4u); }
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
