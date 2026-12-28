// What the coarse layer of a frame's copies of flat pictures adds up to (cpp's crowd.h).
#include "crowd.h.slang"
struct Push {
    CrowdHead* head;
    DescriptorHandle<Texture2D<float4>> low;
    DescriptorHandle<RWTexture2D<float4>> sums;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

// Of each of its texels, what all levels up to and with each one show, and what comes through them.
[numthreads(8, 8, 1)]
void crowdSums(uint3 id : SV_DispatchThreadID) {
    const CrowdHead head = *gPush.head;
    if (any(id.xy >= head.low)) return;
    float4 all = float4(0, 0, 0, 1);
    for (uint k = 0; k < kCrowdLevels; ++k) {
        const uint2 at = id.xy + head.low * uint2(k % head.lowBeside.x, k / head.lowBeside.x);
        const float4 one = gPush.low.Load(int3(int2(at), 0));
        all = float4(all.rgb + all.a * one.rgb, all.a * one.a);
        gPush.sums[at] = all;
    }
}
