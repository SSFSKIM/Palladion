// What the passes that find a sharp picture's edges share (cpp's edge_step.h says what they do and in which order).
//
// A tile of 8 x 8 pixels in which some are to be cleaned, an open one, gathers the triangles that its samples and those one
// pixel round it see, with their neighbours in the mesh. Each open pixel then finds which of them is nearest at each of 64
// places, and gets the light of each surface by the number of places it has.
//
// The includer has scene_types.slang and shade.slang, with SHADED a Shaded*.
#pragma once
#include "edge_types.slang"
struct Edges {
    Shaded* shaded;
    EdgeFrame* frame;
    EdgeCounts* counts;
    EdgeList* tiles;
    EdgeList* open;
    EdgeList* pixels;
    uint* triangles;      // which open pixels each touches, two words, then the EdgePlanes
    EdgeParts* parts;
    uint2* ranges;        // of what each tile shows (finished.slang)
    uint2 from, to;       // the pixels that the view has
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2DMS<uint>> ids;
};
[[vk::push_constant]] ConstantBuffer<Edges> g;

uint2 tilesOf() { return (g.shaded->step[0].size.xy + 7u) / 8u; }
uint* lookedAt() { return (uint*)(g.tiles + 1); }
EdgeTile* openTiles() { return (EdgeTile*)(g.open + 1); }
EdgeNamed* named() { return (EdgeNamed*)(g.pixels + 1); }
EdgePixel* openPixels() { return (EdgePixel*)(named() + 1); }
uint2* touches() { return (uint2*)g.triangles; }
EdgePlane* planes() { return (EdgePlane*)(touches() + (g.frame->triangles + 1u) / 2u * 2u); }
int2 cornerOf(uint tile) { const uint across = tilesOf().x; return int2(tile % across, tile / across) * 8; }

// The triangles that a pixel's samples see; 0 for one that sees nothing opaque.
#ifdef VIEW_LIT
#include "lamps_of.slang"
void seenAt(int2 p, out uint id[4]) {
    const Surfaces surfaces = litOf(g.shaded)->surfaces;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = 0u;
    const uint count = surfaceCount(surfaces, p);
    for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(surfaces, p, k);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((f.samples >> s & 1u) != 0u) id[s] = f.triangle;
    }
}
#else
#include "surfaces.slang"
void seenAt(int2 p, out uint id[4]) { [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(g.ids, p, int(s)); }
#endif

// A corner about a pixel's upper left corner, in pixels times w, so that a small or thin triangle keeps its sides.
float3 aboutPixel(float4 q, int2 p) {
    const float2 px = 2.0 / pictureSize();
    return float3((q.xy - (float2(p) * px * float2(1.0, -1.0) + float2(-1.0, 1.0)) * q.w) * float2(1.0, -1.0) / px, q.w);
}
