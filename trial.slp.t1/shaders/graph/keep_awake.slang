// Calibration support only: a bounded arithmetic load, one scratch word per lane, no input upload.
// Four independent FMA chains, with a runtime bound and seed, and all four outputs live.
struct AwakePush {
    uint* dst;
    uint rounds;
    float seed;
};
[[vk::push_constant]] ConstantBuffer<AwakePush> gAwake;

[shader("compute")]
[numthreads(64, 1, 1)]
void csKeepAwake(uint3 t : SV_DispatchThreadID) {
    float4 x = float(t.x) * 0.000001 + float4(0.2, 0.4, 0.6, 0.8);
    const float4 a = float4(0.99991, 0.99992, 0.99993, 0.99994);
    const float4 b = gAwake.seed * float4(0.00001, 0.00002, 0.00003, 0.00004);
    for (uint i = 0; i < gAwake.rounds; ++i) {
        [unroll] for (uint j = 0; j < 16; ++j) x = fma(x, a, b);
    }
    gAwake.dst[t.x] = asuint(x.x + x.y + x.z + x.w);
}
