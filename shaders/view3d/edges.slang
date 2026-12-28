// What the passes that find a sharp picture's edges share (cpp's edge_step.h says what they do and in which order).
//
// The includer has scene_types.slang and shade.slang, with SHADED a Shaded*. Which triangles a view's samples see comes from its raster, or
// with EDGES_SEEN from its surfaces, which are kept from frame to frame (surfaces.slang, and view3d/surfaces.h's kNamedForm).
#pragma once
#include "edge_types.slang"
#ifdef EDGES_SEEN
struct Edges {  // cpp's abi::EdgesSeen; of csLend abi::EdgesLend
    Shaded* shaded;
    EdgeFrame* frame;
    uint4* rest;  // Surfaces', as the handles below
    EdgeList* read;
#ifdef EDGES_LENDS
    EdgeCounts* counts;
#else
    EdgeList* write;
    EdgeList* kept;
    EdgeList* borrows;
    EdgeCounts* counts;
    BumpCounter* report;
#endif
    uint from, to;
#ifdef EDGES_LENDS
    uint2 films;
#endif
    uint* store;
#ifdef EDGES_LENDS
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
#endif
    DescriptorHandle<Texture2D<uint2>> seenK;
    DescriptorHandle<Texture2D<uint2>> seenS;
    DescriptorHandle<Texture2D<uint>> seenMore;
};
#else
struct Edges {
    Shaded* shaded;
    EdgeFrame* frame;
    uint2* tiles;         // of each its pixels whose samples differ
    EdgeList* read;       // the list that a pass goes over: open tiles, pixels, crowded ones; to csApartLeft the pixels that the resolve left (left_over.slang)
    EdgeList* write;      // and the one that it makes
    EdgeList* kept;       // the pixels that get a record,
    EdgeList* borrows;    // and their surfaces that none of their samples sees
    EdgeCounts* counts;   // read back with the view's report
    BumpCounter* report;  // of the records (tier1_list.slang)
    uint from, to;        // the pixels that the view has: x, and y in the high half
    uint2 films;          // the films' texture (see_through.slang), or all ones
    uint* store;          // the samples of the pixels that have a record: sixteen words from 16 (edge - 1) on
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2DMS<uint>> ids;
};
#endif
[[vk::push_constant]] ConstantBuffer<Edges> g;

uint2 tilesOf() { return (g.shaded->step[0].size.xy + 7u) / 8u; }
uint* pixelsOf(EdgeList* list) { return (uint*)(list + 1); }  // x | y << 16
int2 cornerOf(uint tile) { const uint across = tilesOf().x; return int2(tile % across, tile / across) * 8; }
#include "surfaces.slang"  // octahedral
int2 inView(int2 q) { return clamp(q, int2(g.from & 0xffffu, g.from >> 16u), int2(g.to & 0xffffu, g.to >> 16u) - 1); }
bool has(int2 p) { return all(p >= int2(g.from & 0xffffu, g.from >> 16u)) && all(p < int2(g.to & 0xffffu, g.to >> 16u)); }

static const float kKey = 0.97;   // triangles of one draw whose planes' normals agree so far, and whose depths agree, are one surface
static const float kReach = 1.5;  // to so many pixels' sides
// Of a pixel's side at this depth of the raster, how much depth the raster has.
float sideOf(float z) { return g.frame->perspective != 0.0 ? g.frame->pixel * max(z - g.frame->depth.x, 0.0) : g.frame->pixel * abs(g.frame->depth.y); }

// Where the raster's four samples lie: the standard places.
static const float2 kEdgeSamples[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };
// Of a pixel's samples and the nearest ones round it, which pixel each is of and which sample.
static const int3 kNear[16] = { int3(0, 0, 0), int3(0, 0, 1), int3(0, 0, 2), int3(0, 0, 3), int3(-1, 0, 1), int3(-1, 0, 3), int3(1, 0, 0), int3(1, 0, 2),
                                int3(0, -1, 2), int3(0, -1, 3), int3(0, 1, 0), int3(0, 1, 1), int3(-1, -1, 3), int3(1, -1, 2), int3(-1, 1, 1), int3(1, 1, 0) };
// The triangles that the samples of some pixels see, four for each; 0 for one that sees nothing opaque. What a thread can wait for together it
// asks for together.
void seenAt<let N : uint>(int2 at[N], out uint id[4 * N]) {
#ifdef EDGES_SEEN
    uint n[N], from[N];
    uint2 first[N];
    [ForceUnroll] for (uint q = 0; q < N; ++q) n[q] = g.seenK.Load(int3(at[q], 0)).y >> 28, first[q] = g.seenS.Load(int3(at[q], 0)), from[q] = g.seenMore.Load(int3(at[q], 0));
    [ForceUnroll] for (uint q = 0; q < N; ++q) {
        // One surface's samples have one triangle here, and those of several each their own.
        uint4 its = n[q] == 0u ? uint4(0u) : select((first[q].x >> uint4(22u, 23u, 24u, 25u) & 1u) != 0u, first[q].y, 0u);
        if (n[q] > 1u) its = g.rest[from[q] + n[q] - 1u];
        [ForceUnroll] for (uint s = 0; s < 4; ++s) id[4u * q + s] = its[s];
    }
#else
    [ForceUnroll] for (uint i = 0; i < 4 * N; ++i) id[i] = loadMS(g.ids, at[i / 4u], int(i % 4u));
#endif
}
uint seenBy(int2 p, uint s) {
#ifdef EDGES_SEEN
    const int2 at[1] = { p };
    uint id[4];
    seenAt<1>(at, id);
    return id[s];
#else
    return loadMS(g.ids, p, int(s));
#endif
}
// Those that a pixel's samples see and the nearest ones round it, in kNear's order.
void seenNear(int2 p, out uint id[16]) {
#ifdef EDGES_SEEN
    int2 at[9];
    [ForceUnroll] for (int q = 0; q < 9; ++q) at[q] = inView(p + int2(q % 3 - 1, q / 3 - 1));
    uint all[36];
    seenAt<9>(at, all);
    [ForceUnroll] for (uint k = 0; k < 16; ++k) id[k] = all[4 * (3 * (kNear[k].y + 1) + kNear[k].x + 1) + kNear[k].z];
#else
    [ForceUnroll] for (uint k = 0; k < 16; ++k) id[k] = loadMS(g.ids, inView(p + kNear[k].xy), kNear[k].z);
#endif
}
#if !defined(EDGES_SEEN) || defined(EDGES_LENDS)
// The four words that a sample has stored: in the pixel's record, and in the pixel itself.
uint4 recordWords(uint edge, uint s) { return *(uint4*)(g.store + 16u * (edge - 1u) + 4u * s); }
uint4 storedWords(int2 p, uint s) {
    const uint edge = g.edge.Load(int3(p, 0));
    if (edge != 0u) return recordWords(edge, s);
    return wordsOfPixel(g.ow.Load(int3(p, 0)), g.s.Load(int3(p, 0)));
}
#endif
