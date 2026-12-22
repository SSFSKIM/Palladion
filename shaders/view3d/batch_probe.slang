//! targets spirv
// Exercise the same reservation with a sparse active mask and partial
// capacity on compute-only subgroup implementations.
import palladion.gpu.bump;
#define BUILD_BATCH
#define BUILD_PROBE
#include "build_trial.slang"
struct TestArgs { BumpCounter* counter; uint* outIdx; };
[[vk::push_constant]] ConstantBuffer<TestArgs> args;
[shader("compute")]
[numthreads(64, 1, 1)]
void csBatch(uint3 t : SV_DispatchThreadID) {
    uint idx = 0;
    if (t.x % 3 != 1) idx = batchNode(args.counter);
    args.outIdx[t.x] = idx;
}
