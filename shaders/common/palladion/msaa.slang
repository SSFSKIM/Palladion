// Multisampled reads and per-sample depth in the forms that agree between the Metal and Vulkan targets.
// Include as "palladion/msaa.slang" (shaders/common is on every module's include path).
#pragma once

// Per-sample loads. Slang's Metal target emits Texture2DMS.Load as `read(int2, uint)`, which the Metal compiler rejects,
// and GetDimensions as `get_width(0)` (S3 Metal rule 1, re-checked with Slang 2026.23.1): these emit the unsigned form
// on Metal and plain Load elsewhere; sizes come from uniforms.
float4 loadMS(Texture2DMS<float4> t, int2 p, int s) {
    __target_switch {
    case metal: __intrinsic_asm "$0.read(uint2($1), uint($2))";
    default: return t.Load(p, s);
    }
}
uint2 loadMS(Texture2DMS<uint2> t, int2 p, int s) {
    __target_switch {
    case metal: __intrinsic_asm "$0.read(uint2($1), uint($2)).xy";
    default: return t.Load(p, s);
    }
}
uint loadMS(Texture2DMS<uint> t, int2 p, int s) {
    __target_switch {
    case metal: __intrinsic_asm "$0.read(uint2($1), uint($2)).x";
    default: return t.Load(p, s);
    }
}
float loadMS(Texture2DMS<float> t, int2 p, int s) {
    __target_switch {
    case metal: __intrinsic_asm "$0.read(uint2($1), uint($2)).x";
    default: return t.Load(p, s);
    }
}

// The standard 4x sample locations (Vulkan specification, "Standard Sample Locations"), which every device the renderer
// runs on uses, Metal's default 4x positions included (S3 capability manifests).
static const float2 kSamplePos4[4] = { float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875) };

// Per-sample depth computed by the shader (S3 rule 4.3.1). Under sample-rate shading SV_Position.z is not the sample's
// depth on any device the RHI battery ran on: Metal and KosmicKrisp give the pixel centre's, and NVIDIA's Vulkan
// driver gives neither the sample's nor, for most samples, the centre's (S3 had expected the sample's on Vulkan). A
// varying without `sample` may also be evaluated anywhere in the pixel. So the clip-space position travels as an
// ordinary varying; the fragment derives from that one varying where it was evaluated and the depth there, and
// evaluates the depth plane at the sample it needs.
struct DepthPlane {
    float3 at;     // xy: framebuffer position the varying was evaluated at; z: depth there
    float2 slope;  // depth per pixel in x and y
};
// Call before any discard or non-uniform branch (it takes derivatives). viewport: the framebuffer size in pixels.
DepthPlane depthPlane(float4 clip, float2 viewport) {
    float3 ndc = clip.xyz / clip.w;
    DepthPlane p;
    p.at = float3((ndc.x * 0.5 + 0.5) * viewport.x, (0.5 - ndc.y * 0.5) * viewport.y, ndc.z);
    p.slope = float2(ddx(ndc.z), ddy(ndc.z));
    return p;
}
float depthAt(DepthPlane p, float2 pos) { return p.at.z + p.slope.x * (pos.x - p.at.x) + p.slope.y * (pos.y - p.at.y); }
// The canonical form: the plane re-based to the pixel centre, then evaluated at standard 4x sample s.
float sampleDepth4(DepthPlane p, int2 pixel, int s) {
    float centre = depthAt(p, float2(pixel) + 0.5);
    return saturate(centre + p.slope.x * (kSamplePos4[s].x - 0.5) + p.slope.y * (kSamplePos4[s].y - 0.5));
}

// The first covered sample of a fragment. On Apple GPUs a fragment function under multisampling that performs a
// device-memory atomic runs the rest of the function once per covered sample (S3 F3); a function with side effects
// after an atomic returns unless `sampleIndex == firstCoveredSample(coverage)` (SV_SampleIndex, SV_Coverage). Metal
// only: on Vulkan an SV_SampleIndex input makes the whole shader sample-rate with one coverage bit per invocation, so
// on an Apple GPU under Vulkan (KosmicKrisp) no form runs the side effects once per fragment.
uint firstCoveredSample(uint coverage) { return firstbitlow(coverage); }
