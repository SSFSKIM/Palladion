#include "shade.slang"
// Addresses of geometry are pinned per recording. A mesh command uses vertices/indices;
// a card command uses the three Slug arrays. Draw and glyph indices stay frame-global.
struct Raster {
    StepUniforms* step;
    DrawRec* draws;
    float* vertices;
    uint* indices;
    uint draw;
    uint doubleSided;
    CardGlyph* glyphs;
    float4* curves;
    uint* words;
    Atomic<uint>* heads;
    BumpCounter* counter;
    uint* nodes;
    Shaded* shaded;  // the build's, under VIEW_IDS
    uint firstId;    // ids.slang's: of the draw's first triangle
    uint pad;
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

// N2 rasterizes both faces. Keep the same front face when the model mirrors.
// In the A-buffer pass this test runs after depthPlane's derivatives, before allocation.
bool culled(uint draw, bool front) {
    return !gScene.doubleSided && front == (gScene.draws[draw].meta.y != 0u);
}

// A null link is zero. Node 1 occupies words [0,8) in the pool.
uint takeNode() {
    uint base = bumpTakeGuarded(gScene.counter, 8u);
    return bumpRefused(base) ? 0u : base / 8u + 1u;
}
