// Per-step Screen composite over the output of S1's Tier-0 resolve (s1_resolve_*.slang, out_format 1): per pixel
// three words, the premultiplied sRGB-encoded colour as four halves and the layer's alpha at the four standard
// 4x sample positions as four unorm8. Arithmetic: screen_core.slang.
// s3-samples: 4 (S1's output carries the overlay alpha at the four 4x positions only; not built for other counts)
#include "screen_core.slang"

struct ScreenS1Params {
    Texture2D<float4> resolvedOW;
    Texture2D<float4> resolvedS;
    Texture2D<uint> edgeIndex;
    StructuredBuffer<uint> edgeSamples;
    StructuredBuffer<uint> overlay;       // S1 resolve output of the root target, 3 words per pixel
    RWStructuredBuffer<float4> accumOW;
    RWStructuredBuffer<float4> accumS;
};
ParameterBlock<ScreenS1Params> gScrS1;

[shader("compute")]
[numthreads(8, 8, 1)]
void csScreenCompositeS1(uint3 tid : SV_DispatchThreadID) {
    uint w = gScene.step.size.x;
    if (tid.x >= w || tid.y >= gScene.step.size.y) return;
    int3 p = int3(tid.xy, 0);
    uint cell = tid.y * w + tid.x;
    uint c0 = gScrS1.overlay[cell * 3], c1 = gScrS1.overlay[cell * 3 + 1], b4 = gScrS1.overlay[cell * 3 + 2];
    float4 ov = float4(f16tof32(c0 & 0xFFFFu), f16tof32(c0 >> 16), f16tof32(c1 & 0xFFFFu), f16tof32(c1 >> 16));
    float4 bv = float4(float(b4 & 255u), float((b4 >> 8) & 255u), float((b4 >> 16) & 255u), float(b4 >> 24)) / 255.0;
    float b[4] = { bv.x, bv.y, bv.z, bv.w };
    float4 ow;
    float3 S;
    compositePixel(ov, b, gScrS1.edgeIndex.Load(p), gScrS1.resolvedOW.Load(p), gScrS1.resolvedS.Load(p).rgb, gScrS1.edgeSamples, ow, S);
    gScrS1.accumOW[cell] += ow;
    gScrS1.accumS[cell] += float4(S, 1.0);
}
