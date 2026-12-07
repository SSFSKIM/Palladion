// Battery passes for the interface's basic paths: a storage-texture write, a storage-buffer write, a long-running
// dispatch (to see that submission does not block), and a vertex-coloured triangle for the API resolve.
struct ComputeUniforms {
    uint4 size;  // x, y: image size; z: an addend; w: spin iterations
};
struct ComputeParams {
    ConstantBuffer<ComputeUniforms> u;
    RWTexture2D<float4> image;
    RWStructuredBuffer<uint> values;
};
ParameterBlock<ComputeParams> gCompute;

// Exact 8-bit codes: channel values are k / 255.
[shader("compute")]
[numthreads(8, 8, 1)]
void csGradient(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCompute.u.size.x || t.y >= gCompute.u.size.y) return;
    gCompute.image[t.xy] = float4(float(t.x) / 255.0, float(t.y) / 255.0, float((t.x + t.y) & 255u) / 255.0, 1.0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSquares(uint3 t : SV_DispatchThreadID) {
    gCompute.values[t.x] = t.x * t.x + gCompute.u.size.z;
}

// One thread, a dependent chain of size.w steps: long enough that it is still running when submit returns.
[shader("compute")]
[numthreads(1, 1, 1)]
void csSpin(uint3 t : SV_DispatchThreadID) {
    uint acc = gCompute.u.size.z;
    for (uint i = 0; i < gCompute.u.size.w; ++i) acc = acc * 1664525u + 1013904223u;
    gCompute.values[0] = acc;
}

struct VIn {
    float2 pos : POSITION;
    float4 color : COLOR;
};
struct VOut {
    float4 pos : SV_Position;
    float4 color : COLOR;
};
[shader("vertex")]
VOut vsColor(VIn i) {
    VOut o;
    o.pos = float4(i.pos, 0.5, 1.0);
    o.color = i.color;
    return o;
}
[shader("fragment")]
float4 fsColor(VOut i) : SV_Target0 { return i.color; }
