// Which pixels an edge may run through: those with two surfaces, or whose surface is not the one of each of the eight round
// them; and which tiles have such a pixel.
#include "scene.slang"
struct Push { Scene* scene; uint2* open; uint* list; };  // list: x, y, z of an indirect dispatch, a word, then the tiles
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(1, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> inK;
#ifdef LEAN  // from what find1.slang wrote
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> inTag;
#else
[[vk::binding(2, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> inS;
#endif
groupshared uint gDepth[100];
groupshared uint gNormal[100];  // the shading normal, 22 bits
groupshared uint gThing[100];  // the draw, one more than its number; ~0 where there are two surfaces
groupshared uint gOpen[2];
uint slot(int2 p) { return uint(p.x + 1 + 10 * (p.y + 1)); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csOpen(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
    const int2 corner = int2(gid.xy * 8);
    for (uint i = lane; i < 100; i += 64) {
        const int2 q = clamp(corner + int2(i % 10, i / 10) - 1, 0, int2(s->size) - 1);
#ifdef LEAN
        const uint tag = inTag[q];
        gDepth[i] = inK[q].x, gNormal[i] = tag & 0x3fffffu, gThing[i] = tag >> 22 == 1023 ? ~0u : tag >> 22;
#else
        const uint2 k = inK[q];
        const uint kind = k.y >> 28;
        const uint2 w = inS[q];
        gDepth[i] = k.x, gNormal[i] = w.x & 0x3fffffu;
        gThing[i] = kind == 0 ? 0 : kind > 1 ? ~0u : s->chunks[(w.y - 1) >> kChunkBits].draw + 1;
#endif
    }
    if (lane < 2) gOpen[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    const int2 at = int2(lane & 7, lane >> 3);
    if (all(corner + at < int2(s->size))) {
        const uint me = slot(at), thing = gThing[me];
        bool open = thing == ~0u;
        [ForceUnroll] for (uint n = 0; n < 9; ++n) open = open || gThing[slot(at + int2(n % 3, n / 3) - 1)] != thing;
        if (!open && thing != 0) {
            const float z = asfloat(gDepth[me]);
            const float3 flat = fromOctahedral(inK[corner + at].y & 0xfffffffu, 14), normal = fromOctahedral(gNormal[me], 11);
            // Another way it faces, or the neighbour's point off this one's plane.
            const float3 here = s->ahead.xyz + s->across.xyz * (corner.x + at.x + .5) + s->down.xyz * (corner.y + at.y + .5);
            const float dh = dot(here, flat), dx = dot(s->across.xyz, flat), dy = dot(s->down.xyz, flat), near = 1.5 * s->across.w * (s->origin.w != 0 ? z : 1);
            [ForceUnroll] for (uint n = 0; n < 9; ++n) {
                const int2 d = int2(n % 3, n / 3) - 1;
                const uint o = slot(at + d);
                const float q = asfloat(gDepth[o]);
                const float off = s->origin.w != 0 ? (dh + dx * d.x + dy * d.y) * q - dh * z : dot(s->ahead.xyz, flat) * (q - z) + dx * d.x + dy * d.y;
                open = open || abs(off) > near;
                if (gNormal[o] != gNormal[me]) open = open || dot(fromOctahedral(gNormal[o], 11), normal) < .9;
            }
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
