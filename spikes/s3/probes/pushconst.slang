// Push constants: a [[vk::push_constant]] global and an entry-point uniform parameter (compiled and accepted only:
// the RHI has no push-constant call).
#include "common.slang"

struct PC { uint scale; uint bias; };
[[vk::push_constant]] ConstantBuffer<PC> pc;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPushConst(uint3 tid : SV_DispatchThreadID) {
    gP.out[tid.x] = tid.x * pc.scale + pc.bias;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csEntryUniform(uint3 tid : SV_DispatchThreadID, uniform uint2 sb) {
    gP.out[tid.x] = tid.x * sb.x + sb.y;
}
