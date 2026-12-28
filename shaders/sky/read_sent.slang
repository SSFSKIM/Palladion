// What a grid of what surfaces send on (view3d/sent_light.slang) answers at given points, for the tests to read.
#include "../view3d/sent_light.slang"
struct Push {
    AroundLight* light;  // then the points, four numbers each: the last says whether it is a sheet's other side
    float4* sums;        // four for each: red, green, blue, and what a hollow lacks
    uint points, pad;
    DescriptorHandle<Texture2D<float4>> grid;
    DescriptorHandle<SamplerState> linear;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(64, 1, 1)]
void csReadSent(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.points) return;
    const SentGrid grid = { g.grid, g.linear };
    const float4 at = ((float4*)(g.light + 1))[id.x];
    const SentSums s = sentIn(grid, g.light, at.xyz, at.w != 0.0);
    g.sums[4u * id.x] = s.red, g.sums[4u * id.x + 1u] = s.green, g.sums[4u * id.x + 2u] = s.blue, g.sums[4u * id.x + 3u] = float4(s.lacks, 0.0);
}
