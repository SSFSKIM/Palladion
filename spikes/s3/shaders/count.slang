// Reduces the per-sample translucent layer count (R8Unorm, S3_SAMPLES) to its maximum over the frame.
#include "scene.slang"

struct CountParams {
    Texture2DMS<float4> counts;
    RWStructuredBuffer<Atomic<uint>> result;   // [0] = max layers over all samples
};
ParameterBlock<CountParams> gCount;

[shader("compute")]
[numthreads(8, 8, 1)]
void csMaxCount(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gScene.step.size.x || tid.y >= gScene.step.size.y) return;
    uint m = 0;
    for (int s = 0; s < S3_SAMPLES; ++s) m = max(m, uint(loadMS(gCount.counts, int2(tid.xy), s).x * 255.0 + 0.5));
    if (m > 0) gCount.result[0].max(m);
}
