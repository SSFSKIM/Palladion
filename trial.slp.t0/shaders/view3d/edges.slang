// What the passes that find a sharp picture's edges share (cpp's edge_step.h says what they do and in which order).
//
// The includer has scene_types.slang and shade.slang, with SHADED a Shaded*.
#pragma once
#include "edge_types.slang"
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
    uint2 films;          // the films' texture (see_through.slang), or all ones; to csApartLens the depth of the view's samples
    uint* store;          // the samples of the pixels that have a record: sixteen words from 16 (edge - 1) on
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2DMS<uint>> ids;
};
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
// The triangles that a pixel's samples see; 0 for one that sees nothing opaque.
void seenAt(int2 p, out uint id[4]) { [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(g.ids, p, int(s)); }
// The four words that a sample has stored: in the pixel's record, and in the pixel itself.
uint4 recordWords(uint edge, uint s) { return *(uint4*)(g.store + 16u * (edge - 1u) + 4u * s); }
uint4 storedWords(int2 p, uint s) {
    const uint edge = g.edge.Load(int3(p, 0));
    if (edge != 0u) return recordWords(edge, s);
    const float4 light = g.s.Load(int3(p, 0));
    uint4 words = wordsOfPixel(g.ow.Load(int3(p, 0)), light);
    if (g.frame->bare != 0u) words.w |= packHalf2(0.0, light.w);  // its things are as near
    return words;
}
