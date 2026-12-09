// Battery pass for GPU time (K2): a render load of known, scalable size, in a module of its own so that a render
// pass with it shares no binding with timing.slang's compute load.
struct RenderLoadUniforms {
    uint4 n;  // x: iterations per fragment
};
struct RenderLoadParams {
    ConstantBuffer<RenderLoadUniforms> u;
};
ParameterBlock<RenderLoadParams> gRenderLoad;

// A triangle that covers the target.
[shader("vertex")]
float4 vsCover(uint vid : SV_VulkanVertexID) : SV_Position {
    const float2 p = float2(float((vid << 1) & 2), float(vid & 2));
    return float4(p * 2.0 - 1.0, 0.0, 1.0);
}

// Every fragment runs a dependent xorshift chain of n.x steps.
[shader("fragment")]
float4 fsLoad(float4 pos : SV_Position) : SV_Target0 {
    uint x = uint(pos.x) * 2654435761u + uint(pos.y);
    for (uint i = 0; i < gRenderLoad.u.n.x; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
    }
    return float4(float(x & 255u) / 255.0, 0.0, 0.0, 1.0);
}
