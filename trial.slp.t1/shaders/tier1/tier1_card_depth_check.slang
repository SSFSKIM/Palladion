// The production card depth over a block of pixels (K6.g): CardDepthGpu
// (cpp/render/tier1/tests/card_depth_gpu_test.cpp) holds its bits equal to the CPU's card_centre_depth
// and sample depths, on each backend. No pass uses this module.
#include "tier1_depth.slang"

struct CardDepthCheck {
    RWStructuredBuffer<uint> out;   // per pixel of the block: the centre depth, then the four samples'
    StructuredBuffer<uint4> args;   // [0..3]: the plane's bits (internal.h's CardPlane); [4]: unused, unused, block x0, y0
};
ParameterBlock<CardDepthCheck> gCheck;

static const uint kBlock = 512u;  // the block is kBlock x kBlock pixels

[shader("compute")]
[numthreads(8, 8, 1)]
void csCardDepth(uint3 id : SV_DispatchThreadID) {
    uint4 a = gCheck.args[4];
    int2 p = int2(a.zw + id.xy);
    float3 z = cardPlaneDepth(asfloat(gCheck.args[0]), asfloat(gCheck.args[1]), asfloat(gCheck.args[2]), asfloat(gCheck.args[3]), p);
    uint o = (id.y * kBlock + id.x) * 5u;
    gCheck.out[o] = asuint(z.x);
    for (uint s = 0; s < 4u; ++s) gCheck.out[o + 1u + s] = asuint(sampleDepthAt(z.x, z.yz, s));
}
