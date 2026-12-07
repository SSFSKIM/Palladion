// Battery passes for the portability rules of rhi.h (S3 section 4.3 and F3), each with its control: the portable form
// must give the closed-form result on every backend; the control records what the non-portable form does there.
#include "palladion/msaa.slang"

struct PortUniforms {
    float4 viewport;  // xy: framebuffer size in pixels
    float4 plane;     // depth = x + y * ndc.x + z * ndc.y
};
struct PortParams {
    ConstantBuffer<PortUniforms> u;
    RWStructuredBuffer<Atomic<uint>> counters;
};
ParameterBlock<PortParams> gPort;

struct GatherParams {
    Texture2DMS<float> planeDepth;
    Texture2DMS<float> positionDepth;
    RWStructuredBuffer<float> samples;  // per pixel: 4 plane depths, then 4 SV_Position depths
};
ParameterBlock<GatherParams> gGather;

// A full-screen triangle whose depth is the plane given in the uniforms (w = 1: depth is linear in the framebuffer).
struct PlaneOut {
    float4 pos : SV_Position;
    float4 clip : CLIPPOS;
};
[shader("vertex")]
PlaneOut vsPlane(uint vid : SV_VulkanVertexID) {
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u)) * 2.0 - 1.0;
    PlaneOut o;
    o.pos = float4(p, gPort.u.plane.x + gPort.u.plane.y * p.x + gPort.u.plane.z * p.y, 1.0);
    o.clip = o.pos;
    return o;
}

// Sample-rate shading: per-sample depth from the depth plane (the rule) and from SV_Position.z (the control).
struct DepthOut {
    float plane : SV_Target0;
    float position : SV_Target1;
};
[shader("fragment")]
DepthOut fsDepth(PlaneOut i, uint s : SV_SampleIndex) {
    DepthPlane p = depthPlane(i.clip, gPort.u.viewport.xy);
    DepthOut o;
    o.plane = sampleDepth4(p, int2(i.pos.xy), int(s));
    o.position = i.pos.z;
    return o;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 t : SV_DispatchThreadID) {
    uint2 size = uint2(gPort.u.viewport.xy);
    if (t.x >= size.x || t.y >= size.y) return;
    uint base = (t.y * size.x + t.x) * 8;
    for (int s = 0; s < 4; ++s) {
        gGather.samples[base + s] = loadMS(gGather.planeDepth, int2(t.xy), s);
        gGather.samples[base + 4 + s] = loadMS(gGather.positionDepth, int2(t.xy), s);
    }
}

// Side effects after a device-memory atomic under 4x multisampling. counters[1] counts the code after the atomic.
// The control: no gate.
[shader("fragment")]
float4 fsAtomic(float4 pos : SV_Position) : SV_Target0 {
    gPort.counters[0].add(1);
    gPort.counters[1].add(1);
    return float4(0);
}
// The rule on Apple GPUs: the code after the atomic runs for the first covered sample only.
[shader("fragment")]
float4 fsAtomicGated(float4 pos : SV_Position, uint s : SV_SampleIndex, uint coverage : SV_Coverage) : SV_Target0 {
    if (s != firstCoveredSample(coverage)) return float4(0);
    gPort.counters[0].add(1);
    gPort.counters[1].add(1);
    return float4(0);
}

// Storage writes in a fragment that is dropped for odd columns. The rule: leave by `return`.
[shader("fragment")]
float4 fsReturn(float4 pos : SV_Position) : SV_Target0 {
    if ((uint(pos.x) & 1u) != 0) return float4(0);
    gPort.counters[2].add(1);
    return float4(0);
}
// The control: `discard`, then the write.
[shader("fragment")]
float4 fsDiscard(float4 pos : SV_Position) : SV_Target0 {
    if ((uint(pos.x) & 1u) != 0) discard;
    gPort.counters[3].add(1);
    return float4(0);
}

// A triangle inside the viewport: a full-screen one is split by the clipper on some GPUs, which gives the pixels on
// the split two fragments. No standard sample position lies on its edges at 32x32.
[shader("vertex")]
float4 vsTriangle(uint vid : SV_VulkanVertexID) : SV_Position {
    float2 p = vid == 0 ? float2(-0.83, -0.71) : vid == 1 ? float2(0.77, -0.29) : float2(-0.13, 0.91);
    return float4(p, 0.5, 1.0);
}

[shader("vertex")]
float4 vsFullscreen(uint vid : SV_VulkanVertexID) : SV_Position {
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    return float4(p * 2.0 - 1.0, 0.5, 1.0);
}
