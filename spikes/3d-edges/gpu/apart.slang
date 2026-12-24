// The pixels round which the picture differs visibly: more than CONTRAST between the pixel and the eight round it (OKLab times
// 100), from what shade.slang (SHOWN) left. A tile that is even with the eight round it is passed over.
#include "scene.slang"
struct Push { Scene* scene; uint2* open; uint* list; uint2* ranges; };  // list: as open.slang's
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> shown;
groupshared uint gShown[100];
groupshared uint gOpen[2];
bool apart(float3 lo, float3 hi) { return dot(hi - lo, hi - lo) > float(CONTRAST) * float(CONTRAST); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csApart(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
    const int2 tiles = int2(s->tiles), last = int2(s->size) - 1;
    float3 lo = 1e9, hi = -1e9;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) {
        const int2 t = clamp(int2(gid.xy) + int2(k % 3, k / 3) - 1, 0, tiles - 1);
        const uint2 r = g.ranges[t.x + t.y * tiles.x];
        lo = min(lo, labOf(r.x)), hi = max(hi, labOf(r.y));
    }
    if (!apart(lo, hi)) return;
    const int2 corner = int2(gid.xy * 8);
    for (uint i = lane; i < 100; i += 64) gShown[i] = shown[clamp(corner + int2(i % 10, i / 10) - 1, 0, last)];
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
        const uint tile = gid.x + gid.y * tiles.x;
        g.open[tile] = uint2(gOpen[0], gOpen[1]);
        uint n;
        InterlockedAdd(g.list[0], 1, n);
        g.list[4 + n] = tile;
    }
}
