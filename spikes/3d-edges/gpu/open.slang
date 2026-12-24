// Which pixels an edge may run through: those with two surfaces, or whose surface is not the one of each of the eight round
// them; and which tiles have such a pixel.
#include "scene.slang"
struct Push { Scene* scene; uint2* open; uint* list; };  // list: x, y, z of an indirect dispatch, a word, then the tiles
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(1, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> inK;
[[vk::binding(2, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> inS;
groupshared uint2 gK[100];
groupshared uint gDraw[100];
groupshared uint gOpen[2];
uint slot(int2 p) { return uint(p.x + 1 + 10 * (p.y + 1)); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csOpen(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
    const int2 corner = int2(gid.xy * 8);
    for (uint i = lane; i < 100; i += 64) {
        const int2 q = clamp(corner + int2(i % 10, i / 10) - 1, 0, int2(s->size) - 1);
        const uint2 k = inK[q];
        gK[i] = k;
        gDraw[i] = k.y >> 28 != 0 ? s->chunks[(inS[q].y - 1) >> kChunkBits].draw + 1 : 0;
    }
    if (lane < 2) gOpen[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    const int2 at = int2(lane & 7, lane >> 3);
    if (all(corner + at < int2(s->size))) {
        const uint me = slot(at);
        const uint2 k = gK[me];
        bool open = k.y >> 28 > 1;
        const float3 flat = fromOctahedral(k.y & 0xfffffffu, 14);
        const float3 here = s->ahead.xyz + s->across.xyz * (corner.x + at.x + .5) + s->down.xyz * (corner.y + at.y + .5);
        const float z = asfloat(k.x);
        const float near = 1.5 * s->across.w * (s->origin.w != 0 ? z : 1);
        for (int y = -1; y <= 1 && !open; ++y)
            for (int x = -1; x <= 1 && !open; ++x) {
                const uint o = slot(at + int2(x, y));
                if (gK[o].y >> 28 > 1 || gDraw[o] != gDraw[me]) { open = true; break; }
                if (gDraw[me] == 0 || o == me) continue;
                const float3 n = fromOctahedral(gK[o].y & 0xfffffffu, 14);
                // Another way it faces, or the neighbour's point off this one's plane.
                const float q = asfloat(gK[o].x);
                float3 way;
                if (s->origin.w != 0) way = (here + s->across.xyz * x + s->down.xyz * y) * q - here * z;
                else way = s->ahead.xyz * (q - z) + s->across.xyz * x + s->down.xyz * y;
                if (dot(n, flat) < .9 || abs(dot(way, flat)) > near) open = true;
            }
        if (open) InterlockedOr(gOpen[lane >> 5], 1u << (lane & 31));
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0 && (gOpen[0] | gOpen[1]) != 0) {
        const uint tile = gid.x + gid.y * s->tiles.x;
        g.open[tile] = uint2(gOpen[0], gOpen[1]);
        uint n;
        InterlockedAdd(g.list[0], 1, n);
        g.list[4 + n] = tile;
    }
}
