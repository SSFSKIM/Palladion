// The GPU layer's self-test kernels (selftest.cpp): exactness of the primitives the spike's kernels rely on.
#include "exact.slang"

[[vk::binding(0, 0)]] RWStructuredBuffer<uint> gIn;
[[vk::binding(1, 0)]] RWStructuredBuffer<uint> gOut;
[[vk::binding(2, 0)]] RWStructuredBuffer<uint> gArgs;

struct Push { uint n, mode, pad0, pad1; };
[[vk::push_constant]] ConstantBuffer<Push> pc;

// mode 0: div_rn(a, b); 1: sqrt_rn(a); 2: hardware a / b; 3: hardware sqrt(a); 4: a * b + c (must not fuse);
// 5: double division a / b (two doubles in, one out); 6: double sqrt; 7: float(double(a) / double(b));
// 8: (double)(a*b) + c unfused in double; 9: ballot of (lane is odd) per subgroup
[shader("compute")]
[numthreads(64, 1, 1)]
void exact_test(uint3 tid : SV_DispatchThreadID) {
  uint i = tid.x;
  if (pc.mode == 9) {
    uint4 b = WaveActiveBallot((WaveGetLaneIndex() & 1u) != 0u);
    if (i < pc.n) gOut[i] = b.x ^ (WaveGetLaneCount() << 24);
    return;
  }
  if (i >= pc.n) return;
  if (pc.mode == 5 || pc.mode == 6 || pc.mode == 8) {
    double a = asdouble(gIn[4 * i], gIn[4 * i + 1]);
    double b = asdouble(gIn[4 * i + 2], gIn[4 * i + 3]);
    double r;
    if (pc.mode == 5) r = a / b;
    else if (pc.mode == 6) r = sqrt(a);
    else r = a * b + a;
    uint lo, hi;
    asuint(r, lo, hi);
    gOut[2 * i] = lo;
    gOut[2 * i + 1] = hi;
    return;
  }
  float a = asfloat(gIn[3 * i]), b = asfloat(gIn[3 * i + 1]), c = asfloat(gIn[3 * i + 2]);
  float r;
  switch (pc.mode) {
    case 0: r = div_rn(a, b); break;
    case 1: r = sqrt_rn(a); break;
    case 2: r = a / b; break;
    case 3: r = sqrt(a); break;
    case 4: r = a * b + c; break;
    default: r = float(double(a) / double(b)); break;
  }
  gOut[i] = asuint(r);
}

// Indirect dispatch: writes groups for n threads of 64 into args
[shader("compute")]
[numthreads(1, 1, 1)]
void set_args(uint3 tid : SV_DispatchThreadID) {
  gArgs[0] = (pc.n + 63u) / 64u;
  gArgs[1] = 1u;
  gArgs[2] = 1u;
}
