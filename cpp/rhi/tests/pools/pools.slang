// The frames of the autorelease-pool test (pools_test.cpp): a compute step that accumulates an uploaded value into a
// storage buffer, and a fullscreen draw that reads it.
struct StepUniforms { uint4 add; };
struct StepParams {
    ConstantBuffer<StepUniforms> u;
    RWStructuredBuffer<uint> data;
};
ParameterBlock<StepParams> gStep;

struct ShadeParams {
    StructuredBuffer<uint> data;
};
ParameterBlock<ShadeParams> gShade;

[shader("compute")]
[numthreads(64, 1, 1)]
void csStep(uint3 t : SV_DispatchThreadID) { gStep.data[t.x] = gStep.data[t.x] + gStep.u.add.x + t.x; }

struct FSQOut { float4 pos : SV_Position; };
[shader("vertex")]
FSQOut vsFullscreen(uint vid : SV_VulkanVertexID) {
    FSQOut o;
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    return o;
}
[shader("fragment")]
float4 fsShade(FSQOut i) : SV_Target0 {
    uint v = gShade.data[uint(i.pos.x) % 64u];
    return float4(float(v & 255u) / 255.0, float((v >> 8) & 255u) / 255.0, 0.0, 1.0);
}
