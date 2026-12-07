// Tier-1 prototype: scene parameter block (group 0), the one vertex shader every geometry pass uses,
// and the forward shading function shared by every transparency technique.
#pragma once
#include "common.slang"
#include "slug.slang"

struct StepUniforms {
    float4x4 viewProj;
    float4 cameraPos;     // xyz
    float4 lightDir;      // xyz = unit vector towards the light, w = exposure
    float4 background;    // scene-linear background radiance (rgb)
    uint4 size;           // x = width, y = height, w = number of shutter steps
    uint4 limits;         // x = A-buffer node capacity, y = unresolved-sample store capacity in pixels
    float4 misc;          // x = 1 / number of shutter steps, y = overlay pixel scale (height / 1080)
};

// The transparency key of a fragment is (depth, draw id, sub-id): nearer first, then the higher draw id, then the
// higher sub-id (later-submitted content paints over earlier content at the same depth). The sub-id orders
// primitive groups inside one draw that may coincide in depth, such as the overlapping boxes of neighbouring
// glyphs in one text run; it is the high half of the vertex's aux word.
uint subIdOf(uint aux) { return aux >> 16; }

// Draw kinds and flags mirror w3d_format.h.
static const uint kKindLit = 0;
static const uint kKindText = 1;
static const uint kFlagTranslucent = 1;
static const uint kFlagDisplayReferred = 2;
static const uint kFlagUnlit = 4;

struct DrawRec {
    float4x4 model;
    float4 baseColor;      // straight linear RGB + alpha
    float4 emissiveRough;  // rgb = emissive radiance, a = roughness
    uint4 meta;            // x = kind, y = flags, z = entity id, w = unused
    float4 pad;
};

struct SceneParams {
    ConstantBuffer<StepUniforms> step;
    StructuredBuffer<DrawRec> draws;
    StructuredBuffer<GlyphRec> glyphs;
    Texture2D<float4> slugCurves;
    Texture2D<uint2> slugBands;
};
ParameterBlock<SceneParams> gScene;

struct VSIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float2 uv : TEXCOORD0;
    uint aux : AUX;
};
struct VSOut {
    float4 pos : SV_Position;
    float4 clip : CLIPPOS;          // the same clip-space position as an ordinary varying (see DepthPlane)
    float3 worldPos : WORLDPOS;
    float3 nrm : NORMAL;
    float2 uv : TEXCOORD0;
    nointerpolation uint drawIdx : DRAWIDX;
    nointerpolation uint aux : AUX;
};

// The draw index is the instance index (firstInstance = draw index, one instance per draw).
// Every geometry pass of every technique uses this one entry point, so a draw's clip-space positions,
// and with them its per-sample depths, are the same bits in every pass.
[shader("vertex")]
VSOut vsMesh(VSIn i, uint drawIdx : SV_VulkanInstanceID) {
    VSOut o;
    DrawRec d = gScene.draws[drawIdx];
    float4 wp = mul(d.model, float4(i.pos, 1.0));
    o.pos = mul(gScene.step.viewProj, wp);
    o.clip = o.pos;
    o.worldPos = wp.xyz;
    o.nrm = mul(d.model, float4(i.nrm, 0.0)).xyz;
    o.uv = i.uv;
    o.drawIdx = drawIdx;
    o.aux = i.aux;
    return o;
}

// Per-sample depth of a fragment, computed by the shader.
//
// SV_Position cannot be used for it: under sample-rate shading Vulkan gives the position of the sample, Metal the
// pixel centre (xy and z), and a non-`sample` varying may be evaluated at either. So the clip-space position is
// interpolated as an ordinary varying and the fragment derives, from that one varying, where it was evaluated
// (xy) and the depth there (z); the depth plane through that point gives the depth at any sample position. The
// result does not depend on where the implementation chose to evaluate the varying, and it is the same value in
// every pass that runs the same shader on the same triangle, which is what the peeling key needs.
// Every technique orders fragments by this depth and tests it against the opaque depth buffer.
//
// Sample count: a compile-time constant, S3_SAMPLES (4 unless the shader variant is built with -DS3_SAMPLES=8; see
// tools/build_shaders.py --samples). kSamplePos is the standard sample-location table of the Vulkan specification
// (chapter "Rasterization", section "Multisampling", table "Standard Sample Locations"), which a device follows when it
// reports standardSampleLocations; Metal's default 4x positions are the same (capability manifest).
#ifndef S3_SAMPLES
#define S3_SAMPLES 4
#endif
#if S3_SAMPLES == 8
#define S3_INV_SAMPLES 0.125
static const float2 kSamplePos[8] = { float2(0.5625, 0.3125), float2(0.4375, 0.6875), float2(0.8125, 0.5625), float2(0.3125, 0.1875),
                                      float2(0.1875, 0.8125), float2(0.0625, 0.4375), float2(0.6875, 0.9375), float2(0.9375, 0.0625) };
#elif S3_SAMPLES == 4
#define S3_INV_SAMPLES 0.25
static const float2 kSamplePos[4] = { float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875) };
#else
#error "S3_SAMPLES must be 4 or 8"
#endif

struct DepthPlane {
    float3 at;      // xy = framebuffer position the varying was evaluated at, z = depth there
    float2 slope;   // depth per pixel in x and y
};
// Call before any discard or non-uniform branch (it takes derivatives).
DepthPlane depthPlane(float4 clip) {
    float3 ndc = clip.xyz / clip.w;
    DepthPlane p;
    p.at = float3((ndc.x * 0.5 + 0.5) * float(gScene.step.size.x), (0.5 - ndc.y * 0.5) * float(gScene.step.size.y), ndc.z);
    p.slope = float2(ddx(ndc.z), ddy(ndc.z));
    return p;
}
float depthAt(DepthPlane p, float2 pos) { return p.at.z + p.slope.x * (pos.x - p.at.x) + p.slope.y * (pos.y - p.at.y); }
// One canonical form, used by every technique: the plane re-based to the pixel centre, then evaluated at the
// sample. The per-pixel A-buffer stores (centre depth, slope) and evaluates the same second step in its resolve.
float planeSample(float centreDepth, float2 slope, int s) {
    return saturate(centreDepth + slope.x * (kSamplePos[s].x - 0.5) + slope.y * (kSamplePos[s].y - 0.5));
}
float sampleDepth(DepthPlane p, int2 pixel, int s) { return planeSample(depthAt(p, float2(pixel) + 0.5), p.slope, s); }

// Fullscreen triangle.
struct FSQOut { float4 pos : SV_Position; };
[shader("vertex")]
FSQOut vsFsq(uint vid : SV_VulkanVertexID) {
    FSQOut o;
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    return o;
}

float ggxD(float nh, float a) {
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (3.14159265 * d * d);
}
float smithV(float nv, float nl, float a) {
    float a2 = a * a;
    float gv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-5);
}

// One layer's contribution, premultiplied, in its radiometric domain. Exactly one of the two is nonzero.
struct Shaded {
    float4 scene;     // scene-linear radiance * alpha, alpha
    float4 display;   // display-linear colour * alpha, alpha
};

// The stage-input struct is copied into this plain one before it is passed to a function: Slang 2026.17's WGSL
// target re-emits the struct type for the callee with @interpolate(flat) but without @location, which Tint rejects.
struct Surface {
    float4 clip;
    float3 worldPos;
    float3 nrm;
    float2 uv;
    uint drawIdx;
    uint aux;
};
Surface makeSurface(float4 clip, float3 worldPos, float3 nrm, float2 uv, uint drawIdx, uint aux) {
    Surface s;
    s.clip = clip;
    s.worldPos = worldPos;
    s.nrm = nrm;
    s.uv = uv;
    s.drawIdx = drawIdx;
    s.aux = aux;
    return s;
}
#define surfaceOf(v) makeSurface((v).clip, (v).worldPos, (v).nrm, (v).uv, (v).drawIdx, (v).aux)

// emsPerPixel = fwidth(i.uv), taken by the caller before any non-uniform control flow.
Shaded shadeFragment(Surface i, bool frontFacing, float2 emsPerPixel) {
    DrawRec d = gScene.draws[i.drawIdx];
    float alpha = d.baseColor.a;
    float3 rgb;
    if (d.meta.x == kKindText) {
        alpha *= slugRender(gScene.slugCurves, gScene.slugBands, i.uv, emsPerPixel, gScene.glyphs[i.aux & 0xFFFFu]);
        rgb = d.baseColor.rgb;
    } else if ((d.meta.y & kFlagUnlit) != 0) {
        rgb = d.baseColor.rgb;
    } else {
        float3 n = normalize(i.nrm);
        if (!frontFacing) n = -n;
        float3 v = normalize(gScene.step.cameraPos.xyz - i.worldPos);
        float3 l = gScene.step.lightDir.xyz;
        float3 h = normalize(v + l);
        float nl = saturate(dot(n, l));
        float nv = max(dot(n, v), 1e-4);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float a = max(d.emissiveRough.a * d.emissiveRough.a, 0.002);
        float f = 0.04 + 0.96 * pow(1.0 - vh, 5.0);
        float spec = ggxD(nh, a) * smithV(nv, nl, a) * f;
        const float3 sun = float3(3.0, 2.9, 2.7);
        float3 sky = lerp(float3(0.10, 0.09, 0.08), float3(0.35, 0.45, 0.60), n.z * 0.5 + 0.5);
        rgb = d.baseColor.rgb * (sun * nl * (1.0 - f) / 3.14159265 + sky) + sun * spec * nl;
    }
    Shaded s;
    s.scene = float4(0);
    s.display = float4(0);
    if ((d.meta.y & kFlagDisplayReferred) != 0) {
        s.display = float4(rgb * alpha, alpha);
    } else {
        s.scene = float4((rgb + d.emissiveRough.rgb) * alpha, alpha);
    }
    return s;
}
