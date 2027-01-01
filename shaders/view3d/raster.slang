import palladion.gpu.push;
#include "shade.slang"
// A draw command is of the triangles of a range of chunks (shade.slang), with those that the last chunk of each draw
// lacks: rasterCorner finds a vertex's place from its number. One of cards has the three Slug arrays, and its glyphs' own
// index. The meshes' addresses are the pass's own table, by Chunk::mesh.
#ifdef VIEW_PLAIN
#include "sun_map.slang"
#endif
struct Raster {
    StepUniforms* step;
    DrawRec* draws;
    Run* runs;
    Chunk* chunks;  // by a triangle's number: the surfaces', or for a command of copies theirs
    Mesh* meshes;
    uint first;  // one less than the number of the command's first triangle; of cards, the first vertex
    uint bits;
    CardGlyph* glyphs;
    float4* curves;
#ifdef VIEW_PLAIN
    [MayBeNull] uint* words;  // plain_draw.slang's inItsWay
#else
    uint* words;
#endif
    Atomic<uint>* heads;
    BumpCounter* counter;
    uint* nodes;
#ifdef VIEW_PLAIN
    [MayBeNull] SunMap* sun;  // null where nothing casts
#else
    Shaded* shaded;  // of a build whose fragments light what is transparent (lit_through.slang)
#endif
    [MayBeNull] Chunk* others;  // of the two that `chunks` may be, the other; null where nothing is copied
#if defined(VIEW_UNDER) && defined(VIEW_IDS)
    DescriptorHandle<Texture2D<uint2>> nearest;   // in y, one more than each pixel's nearest draw, which is left out; 0: none
#elif defined(VIEW_UNDER)
    DescriptorHandle<Texture2D<float2>> nearest;  // in y, the code of each pixel's nearest draw (draw_code.slang), which is left out
#elif defined(VIEW_PLAIN)
    DescriptorHandle<Texture2D<float>> sunDepth;
#else
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;
#endif
#ifdef VIEW_GLASS
    DescriptorHandle<Texture2DMS<float4>> opaqueDraw;  // the coded colour (draw_code.slang)
#else
    DescriptorHandle<Texture2DMS<uint>> opaqueDraw;  // VIEW_IDS: the triangles' numbers
#endif
};
[[vk::push_constant]] ConstantBuffer<Raster> gScene;
#define gBuild gScene
#define gCard gScene

struct RasterCorner {
    Chunk chunk;
    uint triangle;
    float* at;  // a position and a normal; none where the chunk has no such triangle
    Placed placed() { return placeOf(gScene.runs, chunk.places, chunk.place, gScene.step); }
};
RasterCorner rasterCorner(uint vid) {
    RasterCorner o;
    o.triangle = gScene.first + vid / 3u;
    const Chunk chunk = o.chunk = gScene.chunks[o.triangle >> gScene.bits];
    const uint k = o.triangle & ((1u << gScene.bits) - 1u);
    o.at = nullptr;
    if (k < chunk.triangles) {
        const Mesh mesh = gScene.meshes[chunk.mesh];
        o.at = (float*)(mesh.vertices + chunk.points + 6u * mesh.indices[chunk.indices + 3u * k + vid % 3u]);
    }
    return o;
}
static const float4 kNowhere = float4(2.0, 2.0, 2.0, 1.0);  // outside every view, for all three corners

// N2 rasterizes both faces. Keep the same front face when the model mirrors.
// In the A-buffer pass this test runs after depthPlane's derivatives, before allocation.
// Of a draw's faces, whether its front ones are left out, 1, or its back ones, 2; 0 where both are drawn.
uint culledFaces(Chunk c, Placed place) { return (c.places & kFlagDoubleSided) != 0u ? 0u : place.mirrored ? 1u : 2u; }

// The draw of a number that the opaque raster holds, as shade.slang's drawOf says it: a card's picture and a copy have one too.
uint drawn(uint id) {
    const uint k = (id - 1u) >> gScene.bits, count = gScene.step->chunks, copied = gScene.step->copied;
    if (k >= count && k < copied) return ((Chunk*)((uint*)gScene.draws + gScene.step->more))[k - count].draw;
    const bool copies = gScene.first >> gScene.bits >= copied;  // the command is of them
    return (copies == (k >= copied) ? gScene.chunks : gScene.others)[k].draw;
}

// A null link is zero. Node 1 occupies words [0,8) in the pool.
uint takeNode() {
    uint base = bumpTakeGuarded(gScene.counter, 8u);
    return bumpRefused(base) ? 0u : base / 8u + 1u;
}
