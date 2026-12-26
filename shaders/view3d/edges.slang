// What the passes that find a sharp picture's edges share (cpp's edge_step.h says what they do and in which order).
//
// A tile of 8 x 8 pixels in which some are to be cleaned, an open one, gathers the triangles that its samples and those one
// pixel round it see, with their neighbours in the mesh. Each open pixel then finds which of them is nearest at each of 64
// places, and of whom each surface has its light.
//
// The includer has scene_types.slang and shade.slang, with SHADED a Shaded*.
#pragma once
#include "edge_types.slang"
struct Edges {
    Shaded* shaded;
    EdgeFrame* frame;
    uint2* tiles;         // of each its pixels whose samples differ
    EdgeList* open;
    EdgeList* many;       // those of them with many triangles
    EdgeList* pixels;
    uint* triangles;      // of each tile the EdgePlanes, and then which of them touch each pixel
    EdgeParts* parts;
    uint from, to;        // the pixels that the view has: x, and y in the high half
    uint2 films;          // the films' texture (see_through.slang), or all ones
    uint* store;          // the samples of the pixels that have a record: sixteen words from 16 (edge - 1) on
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2DMS<uint>> ids;
    DescriptorHandle<Texture2DMS<float>> depth;
};
[[vk::push_constant]] ConstantBuffer<Edges> g;

uint2 tilesOf() { return (g.shaded->step[0].size.xy + 7u) / 8u; }
EdgeTile* openTiles() { return (EdgeTile*)(g.open + 1); }
EdgeNamed* named() { return (EdgeNamed*)(g.pixels + 1); }
EdgePixel* openPixels() { return (EdgePixel*)(named() + 1); }
EdgePlane* planes() { return (EdgePlane*)g.triangles; }
static const uint kTouches = 16u;  // in the place of a plane
int2 cornerOf(uint tile) { const uint across = tilesOf().x; return int2(tile % across, tile / across) * 8; }
#include "surfaces.slang"  // octahedral
bool has(int2 p) { return all(p >= int2(g.from & 0xffffu, g.from >> 16u)) && all(p < int2(g.to & 0xffffu, g.to >> 16u)); }

static const float kKey = 0.97;   // triangles of one draw whose planes' normals agree so far, and whose depths agree, are one surface
static const float kReach = 1.5;  // to so many pixels' sides
// Of a pixel's side at this depth of the raster, how much depth the raster has.
float sideOf(float z) { return g.frame->perspective != 0.0 ? g.frame->pixel * max(z - g.frame->depth.x, 0.0) : g.frame->pixel * abs(g.frame->depth.y); }

// Where the raster's four samples lie: the standard places.
static const float2 kEdgeSamples[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };
// The triangles that a pixel's samples see; 0 for one that sees nothing opaque.
void seenAt(int2 p, out uint id[4]) { [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(g.ids, p, int(s)); }
// The four words that a sample has stored: in the pixel's record, and in the pixel itself.
uint4 recordWords(uint edge, uint s) { return *(uint4*)(g.store + 16u * (edge - 1u) + 4u * s); }
uint4 storedWords(int2 p, uint s) {
    const uint edge = g.edge.Load(int3(p, 0));
    if (edge != 0u) return recordWords(edge, s);
    return wordsOfPixel(g.ow.Load(int3(p, 0)), g.s.Load(int3(p, 0)));
}
