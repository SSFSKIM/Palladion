// Which tiles of a blurred frame's views have something of the frame's copies of flat pictures, for who lays those
// (shaders/regions/shutter_crowd.slang).
#include "crowd.h.slang"
struct Push {
    CrowdHead* head;
    uint* marks;    // of each tile, the views' margin included
    uint across, margin;  // tiles in a row there, and the margin's
    uint which, pad;      // kUnder..: which of the last two there are
    DescriptorHandle<Texture2D<float4>> light, under, low;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
static const uint kUnder = 1u, kLow = 2u;
groupshared uint sharedAny;
bool some(float4 v) { return v.a < 1.0 || any(v.rgb > 0.0); }
[numthreads(8, 8, 1)]
void crowdTiles(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID, uint index : SV_GroupIndex) {
    if (index == 0) sharedAny = 0;
    GroupMemoryBarrierWithGroupSync();
    CrowdHead* head = gPush.head;
    const uint2 at = group.xy * 16 + 2 * thread.xy + 1;  // the corner between four pixels, read as one
    if (all(at <= head->size)) {
        const float2 size = float2(head->size * head->beside), on = min(float2(at), float2(head->size) - 0.5);
        bool any = false;
        for (uint i = 0; i < head->slices && !any; ++i) {
            const float2 uv = (on + float2(head->size * uint2(i % head->beside.x, i / head->beside.x))) / size;
            any = some(gPush.light.SampleLevel(head->between, uv, 0));
            if ((gPush.which & kUnder) != 0) any = any || some(gPush.under.SampleLevel(head->between, uv, 0));
        }
        if ((gPush.which & kLow) != 0 && !any) {  // the last level has all of them
            const uint last = kCrowdLevels - 1;
            const float2 low = clamp(float2(at) / float(head->coarse), 0.5, float2(head->low) - 0.5);
            any = some(gPush.low.SampleLevel(head->between, (low + float2(head->low * uint2(last % head->lowBeside.x, last / head->lowBeside.x))) / float2(head->low * head->lowBeside), 0));
        }
        if (any) InterlockedOr(sharedAny, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (index == 0) gPush.marks[(group.y + gPush.margin) * gPush.across + group.x + gPush.margin] = sharedAny;
}
