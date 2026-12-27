// engine.strands.open, once for each body: how far the sky and what else is all round is open through the strands, about places in the body and round it.
//   csOpenness   of each of kOpens^3 places: the mean over all ways of what strands let through, and by which way that is more
import palladion.gpu.push;
#include "open.h.slang"
struct Push {
    BodyHead* head;
    uint* look;
    uint2* to;
    DescriptorHandle<Texture2D<float4>> cells;
    DescriptorHandle<SamplerState> smooth;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(64, 1, 1)]
void csOpenness(uint3 t : SV_DispatchThreadID) {
    if (t.x >= kOpens * kOpens * kOpens) return;
    const BodyOf b = bodyOf(g.head, g.look, g.cells, g.smooth);
    const float3 place = float3(uint3(t.x % kOpens, t.x / kOpens % kOpens, t.x / (kOpens * kOpens))), size = b.most - b.least;
    const float3 at = b.least - kOpenRound * size + (place + 0.5) / float(kOpens) * (1.0 + 2.0 * kOpenRound) * size;
    float4 sum = 0.0;
    [loop] for (uint k = 0; k < kWays; ++k) {
        const float3 d = wayOf(k, kWays);
        sum += throughStrands(b, at, d) * float4(1.0, 3.0 * d);
    }
    sum /= float(kWays);
    g.to[t.x] = uint2(packHalf2x16(sum.xy), packHalf2x16(sum.zw));
}
