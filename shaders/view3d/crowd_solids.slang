// What hides copies of flat pictures, and what their coarse layer adds up to (cpp's crowd.h).
#include "crowd.h.slang"
struct Push {
    CrowdHead* head;
    DescriptorHandle<Texture2DMS<float, 4>> depth;
    DescriptorHandle<Texture2D<float2>> from;
    DescriptorHandle<RWTexture2D<float2>> to;
    DescriptorHandle<Texture2D<float4>> low;
    DescriptorHandle<RWTexture2D<float4>> sums;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

// Of 8 x 8 pixels of the picture that hides, the farthest and the nearest, as its raster has depths: the nearer, the larger.
[numthreads(8, 8, 1)]
void crowdNearFar(uint3 id : SV_DispatchThreadID) {
    const uint2 size = gPush.head->solids;
    if (any(id.xy >= (size + 7) / 8)) return;
    float2 o = float2(2.0, -1.0);
    for (uint k = 0; k < 64; ++k) {
        const uint2 at = min(id.xy * 8 + uint2(k & 7, k >> 3), size - 1);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const float d = gPush.depth.Load(int2(at), s);
            o = float2(min(o.x, d), max(o.y, d));
        }
    }
    gPush.to[id.xy] = o;
}
// The same of a square of three by three of those.
[numthreads(8, 8, 1)]
void crowdWider(uint3 id : SV_DispatchThreadID) {
    const int2 size = int2((gPush.head->solids + 7) / 8);
    if (any(int2(id.xy) >= size)) return;
    float2 o = float2(2.0, -1.0);
    for (int k = 0; k < 9; ++k) {
        const float2 d = gPush.from.Load(int3(clamp(int2(id.xy) + int2(k % 3, k / 3) - 1, 0, size - 1), 0));
        o = float2(min(o.x, d.x), max(o.y, d.y));
    }
    gPush.to[id.xy] = o;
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
