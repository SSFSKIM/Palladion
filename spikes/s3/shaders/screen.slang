// Per-step Screen composite and shutter accumulation (root I4, "Correlated resolve inside a pixel" and
// "across the shutter"), as a compute pass over the resolved 3D buffers and the flattened Screen overlay.
//
// Overlay: colour o and alpha a from its full 2D coverage; b_s = its alpha at the position of 3D sample s.
// Resolved pixel (3D samples equal):  O = o + (1-a) O3,  W = (1-a) W3,  S = (1-a) S3
// Unresolved pixel: q_s = (1-b_s) / sum(1-b_s)  (1/4 each when the sum is 0)
//                   O = o + (1-a) sum q_s o_s,  W = (1-a) sum q_s (1-a_s),  S = (1-a) sum q_s (1-a_s) L_s
// Accumulated over shutter steps k: sumO += O, sumW += W, sumS += S.
#include "scene.slang"

struct ScreenParams {
    Texture2D<float4> resolvedOW;
    Texture2D<float4> resolvedS;
    Texture2D<uint> edgeIndex;
    StructuredBuffer<uint> edgeSamples;
    Texture2D<float4> overlay;            // RGBA16F: premultiplied sRGB-encoded overlay colour, alpha
    Texture2DMS<float4> overlaySamples;   // R8Unorm 4x: overlay alpha at each 3D sample position
    RWStructuredBuffer<float4> accumOW;   // per pixel: sum O.rgb, sum W
    RWStructuredBuffer<float4> accumS;    // per pixel: sum S.rgb, steps accumulated
};
ParameterBlock<ScreenParams> gScr;

float3 srgbDecode(float3 c) { return lerp(c / 12.92, pow((c + 0.055) / 1.055, float3(2.4)), float3(c > float3(0.04045))); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csScreenComposite(uint3 tid : SV_DispatchThreadID) {
    uint w = gScene.step.size.x;
    if (tid.x >= w || tid.y >= gScene.step.size.y) return;
    int3 p = int3(tid.xy, 0);
    // The flattened overlay is decoded to display-linear before it meets the scene.
    float4 ov = gScr.overlay.Load(p);
    float a = ov.a;
    float3 o = a > 0.0 ? a * srgbDecode(saturate(ov.rgb / a)) : float3(0);

    float3 O, S;
    float W;
    uint e = gScr.edgeIndex.Load(p);
    if (e == 0) {
        float4 ow = gScr.resolvedOW.Load(p);
        O = ow.rgb;
        W = ow.a;
        S = gScr.resolvedS.Load(p).rgb;
    } else {
        float q[4];
        float qsum = 0.0;
        for (int s = 0; s < 4; ++s) {
            q[s] = 1.0 - loadMS(gScr.overlaySamples, p.xy, s).x;
            qsum += q[s];
        }
        O = float3(0);
        S = float3(0);
        W = 0.0;
        for (int s = 0; s < 4; ++s) {
            float qs = qsum > 0.0 ? q[s] / qsum : 0.25;
            uint b = (e - 1) * 16 + uint(s) * 4;
            uint w0 = gScr.edgeSamples[b], w1 = gScr.edgeSamples[b + 1], w2 = gScr.edgeSamples[b + 2], w3 = gScr.edgeSamples[b + 3];
            float3 os = float3(f16tof32(w0 & 0xFFFFu), f16tof32(w0 >> 16), f16tof32(w1 & 0xFFFFu));
            float as = f16tof32(w1 >> 16);
            float3 Ls = float3(f16tof32(w2 & 0xFFFFu), f16tof32(w2 >> 16), f16tof32(w3 & 0xFFFFu));
            O += qs * os;
            W += qs * (1.0 - as);
            S += qs * (1.0 - as) * Ls;
        }
    }
    O = o + (1.0 - a) * O;
    W = (1.0 - a) * W;
    S = (1.0 - a) * S;
    uint cell = tid.y * w + tid.x;
    gScr.accumOW[cell] += float4(O, W);
    gScr.accumS[cell] += float4(S, 1.0);
}
