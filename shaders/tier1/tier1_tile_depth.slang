// The tile variant's depth into Y10 (tier1.h): the tile pass resolves its memoryless 4x depth to sample
// 0 into a single-sample depth texture, and this copies a band's rows of it into Y10's R32Float depth,
// which the abuf_px_cs resolve writes from the same sample of its stored depth.
#include "tier1_scene.slang"

struct TileDepthParams {
    Texture2D<float> resolved;  // Depth32Float, sample 0 of the pass's depth
    WTexture2D<float> outDepth;
};
ParameterBlock<TileDepthParams> gDepth;

[shader("compute")]
[numthreads(8, 8, 1)]
void csTileDepth(uint3 t : SV_DispatchThreadID) {
    int2 p = int2(t.x, t.y + gScene.step.band.x);
    if (t.x >= gScene.step.size.x || uint(p.y) >= gScene.step.band.z) return;
    uint bounds = gScene.step.band.w;
    if (t.x < (bounds & 65535u) || t.x >= (bounds >> 16)) return;
    gDepth.outDepth.Store(p, gDepth.resolved.Load(int3(p, 0)));
}
