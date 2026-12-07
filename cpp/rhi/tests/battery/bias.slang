// Battery passes for depth bias (K2.c).
// Depth bias: a flat quad at one depth, coloured per draw.
struct BiasUniforms {
    float4 color;
    float4 rect;  // x0, y0, x1, y1 in clip space
    float4 depth; // x: z; y: z slope along x (per clip unit)
};
struct BiasParams {
    ConstantBuffer<BiasUniforms> u;
};
ParameterBlock<BiasParams> gBias;

// Six vertices: two triangles.
[shader("vertex")]
float4 vsQuad(uint vid : SV_VulkanVertexID) : SV_Position {
    const uint corners[6] = {0, 1, 2, 2, 1, 3};
    uint k = corners[vid];
    float2 c = float2(k & 1 ? gBias.u.rect.z : gBias.u.rect.x, k & 2 ? gBias.u.rect.w : gBias.u.rect.y);
    return float4(c, gBias.u.depth.x + gBias.u.depth.y * c.x, 1.0);
}
[shader("fragment")]
float4 fsFlat() : SV_Target0 { return gBias.u.color; }
