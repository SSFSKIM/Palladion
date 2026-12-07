// The smoke frame (ported from the S3 spike): multisampled colour, integer ids and reversed-Z depth from an
// instanced, indexed draw with a per-instance attribute; a custom resolve by per-sample loads with a filtered LUT and
// fragment atomics; a compute pass over the same targets.
#include "palladion/msaa.slang"
struct FrameUniforms { float4x4 viewProj; float4 tint; uint4 size; };
struct DrawRec { float4x4 model; float4 color; uint id; uint pad0; uint pad1; uint pad2; };

struct FrameParams {
    ConstantBuffer<FrameUniforms> u;
    StructuredBuffer<DrawRec> draws;
};
ParameterBlock<FrameParams> gFrame;

struct ResolveParams {
    Texture2DMS<float4> color;
    Texture2DMS<uint2> ids;
    Texture2DMS<float> depth;
    Texture2D<float4> lut;
    SamplerState lutSampler;
    RWStructuredBuffer<Atomic<uint>> histogram;
};
ParameterBlock<ResolveParams> gResolve;

struct VSIn {
    float3 pos : POSITION;
    float2 uv : TEXCOORD0;
    uint drawIdx : DRAWIDX;     // per-instance attribute: index into the draw table
};
struct VSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint drawIdx : DRAWIDX;
    nointerpolation uint mismatch : MISMATCH;
};

// SV_VulkanInstanceID / SV_VulkanVertexID are the raw indices (base included) on both targets (S3 4.3.3).
[shader("vertex")]
VSOut vsScene(VSIn i, uint iid : SV_VulkanInstanceID) {
    VSOut o;
    o.mismatch = iid != i.drawIdx ? 8u : 0u;
    DrawRec d = gFrame.draws[i.drawIdx];
    o.pos = mul(gFrame.u.viewProj, mul(d.model, float4(i.pos, 1.0)));
    o.uv = i.uv;
    o.drawIdx = i.drawIdx;
    return o;
}

struct SceneOut {
    float4 color : SV_Target0;
    uint2 ids : SV_Target1;
};

[shader("fragment")]
SceneOut fsScene(VSOut i, bool front : SV_IsFrontFace) {
    DrawRec d = gFrame.draws[i.drawIdx];
    SceneOut o;
    o.color = d.color * gFrame.u.tint;
    o.ids = uint2(d.id, (front ? 1u : 2u) | i.mismatch);
    return o;
}

// Fullscreen triangle from the vertex index.
struct FSQOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
[shader("vertex")]
FSQOut vsFullscreen(uint vid : SV_VulkanVertexID) {
    FSQOut o;
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    o.uv = float2(p.x, 1.0 - p.y);
    return o;
}

// Custom resolve: per-sample loads from the three multisampled targets, a filtered LUT sample,
// and an atomic histogram of the ids seen (fragment-stage storage writes).
[shader("fragment")]
float4 fsResolve(FSQOut i) : SV_Target0 {
    int2 p = int2(i.pos.xy);
    float4 sum = float4(0);
    float dsum = 0;
    for (int s = 0; s < 4; ++s) {
        sum += loadMS(gResolve.color, p, s);
        dsum += loadMS(gResolve.depth, p, s);
        uint2 id = loadMS(gResolve.ids, p, s);
        gResolve.histogram[min(id.x * 4 + id.y, 15u)].add(1);
    }
    float4 lut = gResolve.lut.Sample(gResolve.lutSampler, i.uv);
    return float4(sum.rgb * 0.25 + lut.rgb * 0.125, dsum * 0.25);
}

// Compute: add the per-pixel sample-0 id into the second half of the histogram buffer.
[shader("compute")]
[numthreads(8, 8, 1)]
void csCount(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gFrame.u.size.x || tid.y >= gFrame.u.size.y) return;
    uint2 id = loadMS(gResolve.ids, int2(tid.xy), 0);
    gResolve.histogram[16 + id.x].add(1);
}
