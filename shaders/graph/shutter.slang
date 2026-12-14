// Graph-check's analytic display-linear fixture, with dyadic coverage, opacity and shutter weights.
struct ShutterPush {
    uint2 extent;
    uint step;
    uint count;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<ShutterPush> g;

float2 coverStep(uint2 xy, uint step) {
    // A red vertical edge sweeping right and a blue horizontal edge sweeping up.
    const float2 edge = float2(24.25, 96.75) + float(step) * float2(9, -7);
    return saturate(edge - float2(xy));
}

float2 coverage(uint2 xy) { return coverStep(xy, g.step); }

float4 over(float2 area) {
    const float red = area.x * 0.75;
    const float blue = area.y * 0.5;
    const float3 back = float3(red, 1 - red, 0);
    return float4(float3(0, 0, blue) + (1 - blue) * back, 1);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCoverage(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= g.extent)) return;
    g.output[t.xy] = float4(coverage(t.xy), 0, 0);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csOver(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= g.extent)) return;
    g.output[t.xy] = over(g.input.Load(int3(int2(t.xy), 0)).xy);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csResolve(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= g.extent)) return;
    const float weight = float(2 * g.step + 1) / float(g.count * g.count);
    float4 sum = weight * g.input.Load(int3(int2(t.xy), 0));
    if (g.step != 0) sum += g.output[t.xy];
    g.output[t.xy] = sum;
}

// A one-element exposure has unit weight: keep the coverage and the composite in registers.
[shader("compute")]
[numthreads(8, 8, 1)]
void csSingleton(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= g.extent)) return;
    g.output[t.xy] = over(coverage(t.xy));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csLocal(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= g.extent)) return;
    float4 sum = 0;
    // count passed as step on the synthetic direct source
    for (uint i = 0; i < g.step; ++i) {
        sum += (float(2*i+1) / float(g.step*g.step)) * over(coverStep(t.xy, i));
    }
    g.output[t.xy] = sum;
}
