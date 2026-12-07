// Per-step Screen composite and shutter accumulation (root I4, "Correlated resolve inside a pixel" and
// "across the shutter"): the arithmetic shared by the two entry points (screen.slang: the stand-in overlay
// rendered by this spike; screen_s1.slang: the output of S1's Tier-0 resolve).
//
// Overlay: colour o and alpha a from its full 2D coverage; b_s = its alpha at the position of 3D sample s.
// Resolved pixel (3D samples equal):  O = o + (1-a) O3,  W = (1-a) W3,  S = (1-a) S3
// Unresolved pixel: q_s = (1-b_s) / sum(1-b_s)  (1/S3_SAMPLES each when the sum is 0)
//                   O = o + (1-a) sum q_s o_s,  W = (1-a) sum q_s (1-a_s),  S = (1-a) sum q_s (1-a_s) L_s
// Accumulated over shutter steps k: sumO += O, sumW += W, sumS += S.
#pragma once
#include "scene.slang"

float3 srgbDecode(float3 c) { return lerp(c / 12.92, pow((c + 0.055) / 1.055, float3(2.4)), float3(c > float3(0.04045))); }

// One unresolved 3D sample: display-referred colour and coverage (o, a) and scene-referred radiance L.
struct Sample3D { float4 o; float3 L; };

Sample3D loadEdgeSample(StructuredBuffer<uint> edgeSamples, uint e, int s) {
    uint b = (e - 1) * (4 * S3_SAMPLES) + uint(s) * 4;
    uint w0 = edgeSamples[b], w1 = edgeSamples[b + 1], w2 = edgeSamples[b + 2], w3 = edgeSamples[b + 3];
    Sample3D r;
    r.o = float4(f16tof32(w0 & 0xFFFFu), f16tof32(w0 >> 16), f16tof32(w1 & 0xFFFFu), f16tof32(w1 >> 16));
    r.L = float3(f16tof32(w2 & 0xFFFFu), f16tof32(w2 >> 16), f16tof32(w3 & 0xFFFFu));
    return r;
}

// ov = the flattened overlay's premultiplied sRGB-encoded colour and alpha (full 2D coverage); b = its alpha at
// the S3_SAMPLES 3D sample positions; e = the pixel's entry in the unresolved-sample store (0 = samples equal).
// Returns the step's (O.rgb, W) and S.
void compositePixel(float4 ov, float b[S3_SAMPLES], uint e, float4 resolvedOW, float3 resolvedS, StructuredBuffer<uint> edgeSamples, out float4 outOW, out float3 outS) {
    float a = ov.a;
    float3 o = a > 0.0 ? a * srgbDecode(saturate(ov.rgb / a)) : float3(0);   // decoded to display-linear before it meets the scene
    float3 O, S;
    float W;
    if (e == 0) {
        O = resolvedOW.rgb;
        W = resolvedOW.a;
        S = resolvedS;
    } else {
        float q[S3_SAMPLES];
        for (int s = 0; s < S3_SAMPLES; ++s) q[s] = 1.0 - b[s];
        float qsum = q[0];
        for (int s = 1; s < S3_SAMPLES; ++s) qsum += q[s];
        O = float3(0);
        S = float3(0);
        W = 0.0;
        for (int s = 0; s < S3_SAMPLES; ++s) {
            float qs = qsum > 0.0 ? q[s] / qsum : S3_INV_SAMPLES;
            Sample3D t = loadEdgeSample(edgeSamples, e, s);
            O += qs * t.o.rgb;
            W += qs * (1.0 - t.o.a);
            S += qs * (1.0 - t.o.a) * t.L;
        }
    }
    outOW = float4(o + (1.0 - a) * O, (1.0 - a) * W);
    outS = (1.0 - a) * S;
}
