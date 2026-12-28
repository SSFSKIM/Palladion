// What the passes that clean a sharp picture's edges leave each other (cpp's edge_step.h says what they do and in which order).
#pragma once
#include "sample_layout.slang"

// Of the frame, after the step's records: cpp's abi::EdgeFrame. Then the meshes' rings, an EdgeRing each, and the tables of
// the look (finished.slang).
struct EdgeFrame {
    uint2* half;        // half planes over the 64 places, by the way they face and by how far the pixel's middle lies in
    float apart;        // from how much on what a pixel's samples show differs visibly (OKLab times 100)
    uint look;
    uint pixels;        // the lists' room
    uint together;      // words from the end of this to the EdgeTogethers
    uint tables;        // words from the end of this
    uint shades;        // whether a surface that no sample sees may be shaded as shade.slang does
    float2 depth;       // Lit::depth's
    float pixel;        // SurfaceCamera::pixel, and
    float perspective;  // its
    float exposure;     // the finish's, by which the look sees the light (graph::look_param)
    float peak;         // the brightest that the display shows, in multiples of white
    uint bare;          // the view leaves the air out: where C would be is how near its things are (resolve_pixel.slang)
    uint width;         // of the view, px
    float2 disc;        // of a view that a lens looks through: a thing's disc in px is disc.x depth + disc.y. Else 0 and 0
    bool lens() { return disc.x != 0.0; }
};
// Where the triangles on the other sides of a triangle's three are.
struct EdgeRing {
    uint* sides;   // three for each, by number in the mesh; or kRingEnd and which of the mesh's ends it is. Null for a formula's surface,
    uint across;   // whose cells of two triangles lie in rows of so many,
    uint cells;    // so many in all, twice, and one more where the domain runs backwards (the triangles' corners the other way round).
                   // Of a mesh: with which others it stands, and one, or 0; and which of those it is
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

// After a view's report, and read back with it.
struct EdgeCounts {
    uint asked;    // the longest list of pixels,
    uint room;     // where there is room for so many;
    uint pad[6];
};

// For each tile of the view which of its pixels, row after row, have samples that differ visibly, two words. Then the open
// tiles, after their list:
struct EdgeTile {
    uint tile, pad;
    uint2 open;    // its pixels that may have to be cleaned
};
// The pixels that get a record (regions/area_record.slang), after their list:
struct EdgeKept {
    uint at;    // x | y << 16
    uint base;  // of the record, in words; ~0: the pool refused it
};
EdgeKept* keptOf(EdgeList* list) { return (EdgeKept*)(list + 1); }
// Their surfaces that none of their samples sees, and those that are narrower than a pixel in a view that a lens looks through, after their list:
struct EdgeBorrow {
    uint2 places;  // of the pixel
    uint at;
    uint id;       // the triangle that has most of it, 0 for what lies behind all,
    float3 z;      // its depth, a function of (x, y, 1) from the pixel's corner,
    uint draw;
    uint way;      // and its normal in 28 bits
    uint base;
    uint k;        // which of the pixel's, three bits; from kBorrowSeen on which of its samples see it, a bit each; and whether it is shaded anew
    uint own;      // the nearest of the pixel's own samples that sees it, or else another surface of the draw, and one, or 0
};
EdgeBorrow* borrowsOf(EdgeList* list) { return (EdgeBorrow*)(list + 1); }
static const uint kBorrowK = 7u, kBorrowSeen = 4u, kBorrowAnew = 1u << 8u;
// Those that are shaded anew (edges_shade.slang), after their list:
struct EdgeAnew {
    uint borrow;  // which of the borrows
    uint whose;   // the sample that tells what arrives there: how far its pixel lies aside and two more, three bits each; and which it is
    int2 aside() { return int2(whose & 7u, whose >> 3u & 7u) - 2; }
    uint sample() { return whose >> 6u; }
};
EdgeAnew anewBy(uint borrow, int2 aside, uint sample) { const uint2 q = uint2(aside + 2); const EdgeAnew it = { borrow, q.x | q.y << 3u | sample << 6u }; return it; }
EdgeAnew* anewOf(EdgeList* list) { return (EdgeAnew*)(list + 1); }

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
