// Battery passes for GPU time (K2): a load of known, scalable size.
struct TimingUniforms {
    uint4 n;  // x: iterations per thread
};
struct TimingParams {
    ConstantBuffer<TimingUniforms> u;
    RWStructuredBuffer<uint> out;
};
ParameterBlock<TimingParams> gTiming;

// Every thread runs a dependent xorshift chain of n.x steps: GPU time proportional to n.x over a grid wide enough to
// fill the GPU. The result is stored, so no step can be removed.
[shader("compute")]
[numthreads(64, 1, 1)]
void csLoad(uint3 t : SV_DispatchThreadID) {
    uint x = t.x * 2654435761u + 1u;
    for (uint i = 0; i < gTiming.u.n.x; ++i) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
    }
    gTiming.out[t.x] = x;
}
