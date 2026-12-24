#include "shade.slang"
// A draw command is of the triangles of a range of chunks (shade.slang), with those that the last chunk of each draw
// lacks: rasterCorner finds a vertex's place from its number. One of cards has the three Slug arrays, and its glyphs' own
// index. The meshes' addresses are the pass's own table, by Chunk::mesh.
struct Raster {
    StepUniforms* step;
    DrawRec* draws;
    Chunk* chunks;
    MeshWords* meshes;
    uint first;  // one less than the number of the command's first triangle; of cards, the first vertex
    uint bits;
    CardGlyph* glyphs;
    float4* curves;
    uint* words;
    Atomic<uint>* heads;
    BumpCounter* counter;
    uint* nodes;
    Shaded* shaded;  // of a build whose fragments light what is transparent (lit_through.slang)
#if defined(VIEW_UNDER) && defined(VIEW_IDS)
    DescriptorHandle<Texture2D<uint2>> nearest;   // in y, one more than each pixel's nearest draw, which is left out; 0: none
#elif defined(VIEW_UNDER)
    DescriptorHandle<Texture2D<float2>> nearest;  // in y, the code of each pixel's nearest draw (draw_code.slang), which is left out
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
    uint draw, triangle;
    float* at;  // a position and a normal; none where the chunk has no such triangle
};
RasterCorner rasterCorner(uint vid) {
    RasterCorner o;
    o.triangle = gScene.first + vid / 3u;
    const Chunk chunk = gScene.chunks[o.triangle >> gScene.bits];
    const uint k = o.triangle & ((1u << gScene.bits) - 1u);
    o.draw = chunk.draw;
    o.at = nullptr;
    if (k < chunk.triangles) {
        uint* mesh = gScene.meshes[chunk.mesh].words;
        o.at = (float*)(mesh + chunk.vertices + 6u * mesh[chunk.indices + 3u * k + vid % 3u]);
    }
    return o;
}
static const float4 kNowhere = float4(2.0, 2.0, 2.0, 1.0);  // outside every view, for all three corners

// N2 rasterizes both faces. Keep the same front face when the model mirrors.
// In the A-buffer pass this test runs after depthPlane's derivatives, before allocation.
static const uint kFlagDoubleSided = 512u;
bool culled(uint draw, bool front) {
    const uint4 meta = gScene.draws[draw].meta;
    return (meta.x & kFlagDoubleSided) == 0u && front == (meta.y != 0u);
}

// A null link is zero. Node 1 occupies words [0,8) in the pool.
uint takeNode() {
    uint base = bumpTakeGuarded(gScene.counter, 8u);
    return bumpRefused(base) ? 0u : base / 8u + 1u;
}
