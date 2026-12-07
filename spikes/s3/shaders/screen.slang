// Per-step Screen composite over the stand-in overlay this spike renders (overlay.slang): a compute pass over
// the resolved 3D buffers, the unresolved-sample store and the flattened overlay. Arithmetic: screen_core.slang.
#include "screen_core.slang"

struct ScreenParams {
    Texture2D<float4> resolvedOW;
    Texture2D<float4> resolvedS;
    Texture2D<uint> edgeIndex;
    StructuredBuffer<uint> edgeSamples;
    Texture2D<float4> overlay;            // RGBA16F: premultiplied sRGB-encoded overlay colour, alpha
    Texture2DMS<float4> overlaySamples;   // R8Unorm, S3_SAMPLES: overlay alpha at each 3D sample position
    RWStructuredBuffer<float4> accumOW;   // per pixel: sum O.rgb, sum W
    RWStructuredBuffer<float4> accumS;    // per pixel: sum S.rgb, steps accumulated
};
ParameterBlock<ScreenParams> gScr;

[shader("compute")]
[numthreads(8, 8, 1)]
void csScreenComposite(uint3 tid : SV_DispatchThreadID) {
    uint w = gScene.step.size.x;
    if (tid.x >= w || tid.y >= gScene.step.size.y) return;
    int3 p = int3(tid.xy, 0);
    float b[S3_SAMPLES];
    for (int s = 0; s < S3_SAMPLES; ++s) b[s] = loadMS(gScr.overlaySamples, p.xy, s).x;
    float4 ow;
    float3 S;
    compositePixel(gScr.overlay.Load(p), b, gScr.edgeIndex.Load(p), gScr.resolvedOW.Load(p), gScr.resolvedS.Load(p).rgb, gScr.edgeSamples, ow, S);
    uint cell = tid.y * w + tid.x;
    gScr.accumOW[cell] += ow;
    gScr.accumS[cell] += float4(S, 1.0);
}
