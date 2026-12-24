// The pixels round which the picture differs visibly: more than CONTRAST between the pixel and the eight round it (OKLab times
// 100), from the light that shade.slang left. A tile that is even with the eight round it is passed over.
#include "scene.slang"
struct Push { Scene* scene; uint2* open; uint* list; uint2* ranges; uint* counts; };  // list: as open.slang's
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(4, 0)]] [[vk::image_format("rgba16f")]] RWTexture2D<float4> inOW;
[[vk::binding(5, 0)]] [[vk::image_format("rgba16f")]] RWTexture2D<float4> inL;
groupshared uint gShown[100];
groupshared uint gOpen[2];
bool apart(float3 lo, float3 hi) { return dot(hi - lo, hi - lo) > float(CONTRAST) * float(CONTRAST); }
uint* maybe() { return (uint*)(g.ranges + g.scene->tiles.x * g.scene->tiles.y); }  // the tiles that csNear leaves, behind the ranges
// A thread for each tile: read once for all its pixels, the nine ranges cost next to nothing.
[shader("compute")]
[numthreads(64, 1, 1)]
void csNear(uint3 at : SV_DispatchThreadID) {
    const int2 tiles = int2(g.scene->tiles), tile = int2(at.x % tiles.x, at.x / tiles.x);
    float3 lo = 1e9, hi = -1e9;
    const bool here = at.x < uint(tiles.x * tiles.y);
    if (here) [ForceUnroll] for (uint k = 0; k < 9; ++k) {
        const int2 t = clamp(tile + int2(k % 3, k / 3) - 1, 0, tiles - 1);
        const uint2 r = g.ranges[t.x + t.y * tiles.x];
        lo = min(lo, labOf(r.x)), hi = max(hi, labOf(r.y));
    }
    const bool stays = here && apart(lo, hi);
    const uint all = WaveActiveCountBits(stays), before = WavePrefixCountBits(stays);
    uint n = 0;
    if (WaveIsFirstLane() && all != 0) InterlockedAdd(g.counts[24], all, n);
    n = WaveReadLaneFirst(n) + before;
    if (stays) maybe()[n] = at.x;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csApart(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
    const uint tile = maybe()[group.x];
    const uint2 gid = uint2(tile % s->tiles.x, tile / s->tiles.x);
    const int2 last = int2(s->size) - 1;
    float3 lo, hi;
    const int2 corner = int2(gid * 8);
    for (uint i = lane; i < 100; i += 64) {
        const int2 p = clamp(corner + int2(i % 10, i / 10) - 1, 0, last);
        const uint3 v = labBits(shownLab(inOW[p].rgb + inL[p].rgb));
        gShown[i] = v.x | v.y << 10 | v.z << 21;
    }
    if (lane < 2) gOpen[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    const int2 at = int2(lane & 7, lane >> 3);
    if (all(corner + at <= last)) {
        lo = 1e9, hi = -1e9;
        [ForceUnroll] for (uint k = 0; k < 9; ++k) { const float3 v = labOf(gShown[uint(at.x + int(k % 3) + 10 * (at.y + int(k / 3)))]); lo = min(lo, v), hi = max(hi, v); }
        if (apart(lo, hi)) InterlockedOr(gOpen[lane >> 5], 1u << (lane & 31));
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0 && (gOpen[0] | gOpen[1]) != 0) {
        g.open[tile] = uint2(gOpen[0], gOpen[1]);
        uint n;
        InterlockedAdd(g.list[0], 1, n);
        g.list[4 + n] = tile;
    }
}
