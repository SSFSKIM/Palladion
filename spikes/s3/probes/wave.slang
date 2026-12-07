// Wave (subgroup / SIMD-group) intrinsics in compute and fragment shaders.
#include "common.slang"

[shader("compute")]
[numthreads(64, 1, 1)]
void csWave(uint3 tid : SV_DispatchThreadID) {
    uint lane = WaveGetLaneIndex();
    uint n = WaveGetLaneCount();
    uint b = tid.x * 8;
    gP.out[b + 0] = n;
    gP.out[b + 1] = lane;
    gP.out[b + 2] = WaveActiveSum(lane + 1);
    gP.out[b + 3] = WavePrefixSum(1u);
    gP.out[b + 4] = WaveReadLaneAt(lane * 10, (lane + 1) % n);
    gP.out[b + 5] = WaveActiveBallot((lane & 1) != 0).x;
    gP.out[b + 6] = QuadReadAcrossX(lane);
    gP.out[b + 7] = WaveActiveMax(lane);
}

// The same on half values (16-bit subgroup arithmetic: shaderSubgroupExtendedTypes on Vulkan).
[shader("compute")]
[numthreads(64, 1, 1)]
void csWaveHalf(uint3 tid : SV_DispatchThreadID) {
    uint lane = WaveGetLaneIndex();
    half s = WaveActiveSum(half(lane & 3));
    gP.out[tid.x] = uint(bit_cast<uint16_t>(s));
}

// [WaveSize(32)]: whether the target expresses a required subgroup size.
[shader("compute")]
[numthreads(64, 1, 1)]
[WaveSize(32)]
void csWaveSize32(uint3 tid : SV_DispatchThreadID) {
    gP.out[tid.x] = WaveGetLaneCount();
}

[shader("fragment")]
float4 fsWave(VOut i) : SV_Target {
    uint2 p = uint2(i.pos.xy);
    uint b = (p.y * kProbeW + p.x) * 6;
    uint n = WaveActiveSum(1u);
    uint4 bal = WaveActiveBallot(true);
    uint cnt = countbits(bal.x) + countbits(bal.y) + countbits(bal.z) + countbits(bal.w);
    gP.out[b + 0] = n == cnt ? 1u : 0u;
    gP.out[b + 1] = QuadReadAcrossX(p.x);
    gP.out[b + 2] = QuadReadAcrossY(p.y);
    gP.out[b + 3] = WaveGetLaneCount();
    gP.out[b + 4] = WavePrefixSum(1u) < n ? 1u : 0u;
    gP.out[b + 5] = WaveReadLaneAt(p.x + 100 * p.y, WaveGetLaneIndex()) == p.x + 100 * p.y ? 1u : 0u;
    return float4(1.0);
}
