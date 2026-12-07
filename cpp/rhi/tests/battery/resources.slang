// Battery passes for texture views, mip chains, 2D arrays, cubes, comparison samplers and resource tables (K2.c).
// Every result is an exact code: texel fetches, nearest filtering, and integer box filters.

// Mip k from mip k - 1 through two views of one texture: a 2x2 box filter rounded in integers.
struct DownParams {
    Texture2D<float4> src;
    RWTexture2D<float4> dst;
};
ParameterBlock<DownParams> gDown;

[shader("compute")]
[numthreads(8, 8, 1)]
void csDownsample(uint3 t : SV_DispatchThreadID) {
    uint w, h;
    gDown.dst.GetDimensions(w, h);
    if (t.x >= w || t.y >= h) return;
    uint4 sum = 0;
    for (uint i = 0; i < 4; ++i)
        sum += uint4(round(gDown.src.Load(int3(int2(t.xy * 2 + uint2(i & 1, i >> 1)), 0)) * 255.0));
    gDown.dst[t.xy] = float4((sum + 2) / 4) / 255.0;
}

// Reads every kind of texture the probe sets up into one buffer of codes.
struct ProbeUniforms {
    float4 lod;  // x: the level to sample the mip chain at; y: the depth reference
};
struct ProbeParams {
    ConstantBuffer<ProbeUniforms> u;
    Texture2D<float4> chain;          // a mip chain, sampled at u.lod.x with nearest filtering
    Texture2DArray<float4> layers;    // four layers
    TextureCube<float4> cube;         // six faces
    Texture2D<float> depth;           // compared against u.lod.y
    SamplerState nearest;
    SamplerState clampedLod;          // minLod 3: every sample reads mip 3 or below
    SamplerComparisonState less;
    RWStructuredBuffer<uint4> out;
};
ParameterBlock<ProbeParams> gProbe;

uint4 codes(float4 v) { return uint4(round(saturate(v) * 255.0)); }

[shader("compute")]
[numthreads(1, 1, 1)]
void csProbe(uint3 t : SV_DispatchThreadID) {
    float2 c = float2(0.3, 0.7);  // inside one texel of every mip
    gProbe.out[0] = codes(gProbe.chain.SampleLevel(gProbe.nearest, c, gProbe.u.lod.x));
    gProbe.out[1] = codes(gProbe.chain.SampleLevel(gProbe.clampedLod, c, 0.0));
    for (uint l = 0; l < 4; ++l) gProbe.out[2 + l] = codes(gProbe.layers.Load(int4(1, 2, l, 0)));
    const float3 dirs[6] = {float3(1, 0.1, 0.2), float3(-1, 0.1, 0.2), float3(0.1, 1, 0.2), float3(0.1, -1, 0.2),
                            float3(0.1, 0.2, 1), float3(0.1, 0.2, -1)};
    for (uint f = 0; f < 6; ++f) gProbe.out[6 + f] = codes(gProbe.cube.SampleLevel(gProbe.nearest, dirs[f], 0.0));
    for (uint x = 0; x < 4; ++x)
        gProbe.out[12 + x] = uint4(round(gProbe.depth.SampleCmpLevelZero(gProbe.less, float2((x + 0.5) / 4.0, 0.5),
                                                                          gProbe.u.lod.y)),
                                   0, 0, 0);
}

// One layer of a 2D array written through a storage binding of the whole array.
struct LayerParams {
    RWTexture2DArray<float4> layers;
};
ParameterBlock<LayerParams> gLayer;

[shader("compute")]
[numthreads(4, 4, 1)]
void csWriteLayer(uint3 t : SV_DispatchThreadID) {
    gLayer.layers[uint3(t.xy, 3)] = float4(float(t.x) / 255.0, float(t.y) / 255.0, 3.0 / 255.0, 1.0);
}

// Resource tables: arrays of read-only textures, buffers and samplers, indexed dynamically.
struct TableParams {
    Texture2D<float4> textures[256];
    StructuredBuffer<uint4> buffers[3];
    SamplerState samplers[2];
    RWStructuredBuffer<uint4> out;
};
ParameterBlock<TableParams> gTable;

[shader("compute")]
[numthreads(64, 1, 1)]
void csTable(uint3 t : SV_DispatchThreadID) {
    uint i = t.x;
    // Each invocation indexes its own element: the indices are non-uniform and marked so (rhi.h).
    float4 v = gTable.textures[NonUniformResourceIndex(i)].SampleLevel(gTable.samplers[NonUniformResourceIndex(i & 1)],
                                                                       float2(0.5, 0.5), 0.0);
    gTable.out[i] = codes(v) + gTable.buffers[NonUniformResourceIndex(i % 3)][0];
}
