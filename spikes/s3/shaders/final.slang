// Final resolve across the shutter (root I4):
//   W_bg = mean_k(W_k),  L_uncovered = sum_k S_k / sum_k W_k  (0 when the denominator is 0)
//   final = mean_k(O_k) + W_bg * TM(L_uncovered)
// then one sRGB encode to 8 bits. TM is a stand-in view transform (per-channel extended Reinhard with white
// point 4, so TM(4) = 1 exactly); the real one belongs to C4.
#include "scene.slang"

struct FinalParams {
    StructuredBuffer<float4> accumOW;
    StructuredBuffer<float4> accumS;
};
ParameterBlock<FinalParams> gFin;

float3 toneMap(float3 x) { return saturate(x * (1.0 + x / 16.0) / (1.0 + x)); }
float3 srgbEncode(float3 c) { return lerp(c * 12.92, 1.055 * pow(c, float3(1.0 / 2.4)) - 0.055, float3(c > float3(0.0031308))); }

[shader("fragment")]
float4 fsFinal(FSQOut i) : SV_Target0 {
    uint cell = uint(i.pos.y) * gScene.step.size.x + uint(i.pos.x);
    float4 ow = gFin.accumOW[cell];
    float3 sumS = gFin.accumS[cell].rgb;
    float inv = gScene.step.misc.x;                       // 1 / shutter steps
    float3 lunc = ow.a > 0.0 ? sumS / ow.a : float3(0);
    float3 lin = ow.rgb * inv + (ow.a * inv) * toneMap(lunc * gScene.step.lightDir.w);
    return float4(srgbEncode(saturate(lin)), 1.0);
}
