#ifdef VIEW_CODED_OPAQUE
#include "draw_code.slang"
#endif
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
    DescriptorHandle<Texture2DMS<float>> opaqueDepth;
#ifdef VIEW_CODED_OPAQUE
    DescriptorHandle<Texture2DMS<float4>> opaqueDraw;  // the raster's colour, whose alpha says it (draw_code.slang)
#else
    DescriptorHandle<Texture2DMS<uint>> opaqueDraw;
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

// The opaque surface's draw at a sample, and one more; 0 where there is none.
uint opaqueDrawAt(int2 p, int s) {
#ifdef VIEW_CODED_OPAQUE
    const float code = loadMS(gScene.opaqueDraw, p, s).w;
    return code != 0.0 ? drawOf(code) + 1u : 0u;
#else
    return loadMS(gScene.opaqueDraw, p, s);
#endif
}

// A null link is zero. Node 1 occupies words [0,8) in the pool.
uint takeNode() {
    uint base = bumpTakeGuarded(gScene.counter, 8u);
    return bumpRefused(base) ? 0u : base / 8u + 1u;
}
