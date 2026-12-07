// Per-step 3D resolve (root I4): turns the multisampled (S3_SAMPLES) 3D pass into its resolved (O3, W3, S3), and keeps
// the unresolved samples of every pixel whose samples differ in a compact store.
//
// Per sample s:  o_s, a_s = accumulated display-referred layers (premultiplied colour, coverage)
//                L_s      = scene-referred radiance: accumulated scene layers over the opaque/background radiance
// Per pixel:     O3 = mean(o_s), W3 = mean(1 - a_s), S3 = mean((1 - a_s) * L_s)
#pragma once
#include "scene.slang"

struct Resolve3DParams {
    Texture2DMS<float4> opaque;         // RGBA16F: opaque + background radiance
    Texture2DMS<float4> accScene;       // RGBA16F: translucent scene-referred layers, premultiplied, front to back
    Texture2DMS<float4> accDisplay;     // RGBA16F: display-referred layers, premultiplied
    Texture2DMS<uint2> opaqueEntity;    // RG16Uint
    Texture2DMS<uint2> frontKey;        // RG16Uint: draw id of the frontmost translucent layer, 0xFFFF if none
    Texture2DMS<float> opaqueDepth;
    RWStructuredBuffer<Atomic<uint>> edgeCounter;   // [0] = pixels stored so far
    RWStructuredBuffer<uint> edgeSamples;           // 4 * S3_SAMPLES words per stored pixel: per sample (o.rg, o.b|a, L.rg, L.b)
};
ParameterBlock<Resolve3DParams> gRes;

struct ResolveOut {
    float4 ow : SV_Target0;        // RGBA16F: O3.rgb, W3
    float4 s : SV_Target1;         // RGBA16F: S3.rgb
    uint edge : SV_Target2;        // R32Uint: 0 = samples equal; otherwise 1 + index into edgeSamples
    uint entity : SV_Target3;      // R32Uint: entity id at sample 0
    float depth : SV_Target4;      // R32Float: opaque depth at sample 0
};

uint packHalf2(float a, float b) { return f32tof16(a) | (f32tof16(b) << 16); }

[shader("fragment")]
ResolveOut fsResolve3D(FSQOut i) {
    int2 p = int2(i.pos.xy);
    float4 o[S3_SAMPLES];
    float3 L[S3_SAMPLES];
    float4 sumO = float4(0);
    float3 sumS = float3(0);
    bool differ = false;
    for (int s = 0; s < S3_SAMPLES; ++s) {
        float4 d = loadMS(gRes.accDisplay, p, s);
        float4 a = loadMS(gRes.accScene, p, s);
        float3 op = loadMS(gRes.opaque, p, s).rgb;
        o[s] = d;
        L[s] = a.rgb + (1.0 - a.a) * op;
        sumO += float4(d.rgb, 1.0 - d.a);
        sumS += (1.0 - d.a) * L[s];
        if (s > 0 && (any(o[s] != o[0]) || any(L[s] != L[0]))) differ = true;
    }
    ResolveOut r;
    r.ow = sumO * S3_INV_SAMPLES;
    r.s = float4(sumS * S3_INV_SAMPLES, 1.0);
    r.edge = 0;
    if (differ) {
        uint idx = gRes.edgeCounter[0].add(1);
        if (idx < gScene.step.limits.y) {
            for (int s = 0; s < S3_SAMPLES; ++s) {
                uint b = idx * (4 * S3_SAMPLES) + uint(s) * 4;
                gRes.edgeSamples[b + 0] = packHalf2(o[s].r, o[s].g);
                gRes.edgeSamples[b + 1] = packHalf2(o[s].b, o[s].a);
                gRes.edgeSamples[b + 2] = packHalf2(L[s].r, L[s].g);
                gRes.edgeSamples[b + 3] = packHalf2(L[s].b, 0.0);
            }
            r.edge = idx + 1;
        }
    }
    uint fk = loadMS(gRes.frontKey, p, 0).x;
    uint2 oe = loadMS(gRes.opaqueEntity, p, 0);
    r.entity = fk != 0xFFFFu ? gScene.draws[fk].meta.z : (oe.x | (oe.y << 16));
    r.depth = loadMS(gRes.opaqueDepth, p, 0);
    return r;
}
