// How many come before each: 256 at a time, and of their sums the same (body.cpp puts the levels one after another).
import palladion.gpu.push;
struct Push { uint* of; uint* above; uint count, third; };  // csFinish: `above` are the blocks', and from `third` on the blocks' blocks', if there are any
[[vk::push_constant]] ConstantBuffer<Push> g;

groupshared uint sums[256];
[shader("compute")]
[numthreads(256, 1, 1)]
void csScan(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint i = 256u * gid.x + lane;
    sums[lane] = i < g.count ? g.of[i] : 0u;
    GroupMemoryBarrierWithGroupSync();
    uint own = sums[lane];
    [ForceUnroll] for (uint reach = 1u; reach < 256u; reach *= 2u) {
        const uint before = lane >= reach ? sums[lane - reach] : 0u;
        GroupMemoryBarrierWithGroupSync();
        own += before;
        sums[lane] = own;
        GroupMemoryBarrierWithGroupSync();
    }
    if (i < g.count) g.of[i] = lane != 0u ? sums[lane - 1u] : 0u;
    if (lane == 255u) g.above[gid.x] = sums[255];
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csFinish(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint i = 256u * gid.x + lane;
    if (i < g.count) g.of[i] += g.above[i / 256u] + (g.third != 0u ? g.above[g.third + i / 65536u] : 0u);
}
