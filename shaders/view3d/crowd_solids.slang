// What hides copies of flat pictures, and what their coarse layer adds up to (cpp's crowd.h).
#include "crowd.h.slang"
struct Push {
    CrowdHead* head;
    float2* about;
    DescriptorHandle<Texture2DMS<float, 4>> depth;
    DescriptorHandle<Texture2D<float4>> low;
    DescriptorHandle<RWTexture2D<float4>> sums;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

// Of 8 x 8 pixels of the frame, in the picture that hides, the farthest and the nearest, as its raster has depths: the nearer, the larger.
[numthreads(8, 8, 1)]
void crowdNearFar(uint3 id : SV_DispatchThreadID) {
    CrowdHead* head = gPush.head;
    if (any(id.xy >= crowdSquares(head))) return;
    float2 o = float2(2.0, -1.0);
    for (uint k = 0; k < 64; ++k) {
        const uint2 at = min(id.xy * 8 + uint2(k & 7, k >> 3), head->size - 1) + head->margin;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const float d = gPush.depth.Load(int2(at), s);
            o = float2(min(o.x, d), max(o.y, d));
        }
    }
    gPush.about[crowdSquare(head, id.xy, 0)] = o;
}
// Of each texel of the coarse layer, what all levels up to and with each one show, and what comes through them.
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
