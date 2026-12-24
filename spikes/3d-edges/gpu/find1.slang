// The one surface of each pixel whose four samples see one. The others are left to the areas, so that nothing is found
// twice: this with open.slang (LEAN) stands where find.slang does.
#include "scene.slang"
struct Push { Scene* scene;
#ifdef QUICK
    uint2* several;  // a tile's pixels with several surfaces, then those with another surface to one side inside the tile
#endif
};
groupshared uint gSeveral[2], gDiffer[2];
groupshared uint gTag[64];
static uint tagHere;
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(0, 0)]] Texture2DMS<uint> ids;
[[vk::binding(1, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outK;
[[vk::binding(2, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outS;
// Two pixels compare by a tag: the shading normal in 22 bits and the draw's number in 10 (0 the background, 1023 several).
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> outTag;
// Whether it has several.
bool find(int2 p) {
    Scene* s = g.scene;
    const uint4 id = uint4(ids.Load(p, 0), ids.Load(p, 1), ids.Load(p, 2), ids.Load(p, 3));
    if (all(id == 0)) { outK[p] = 0; outTag[p] = tagHere = 0; return false; }
    bool one = all(id != 0);
    if (one && any(id.yzw != id.x)) {
        const uint draw = s->chunks[(id.x - 1) >> kChunkBits].draw;
        [ForceUnroll] for (uint i = 1; i < 4; ++i) one = one && (id[i] == id.x || s->chunks[(id[i] - 1) >> kChunkBits].draw == draw);
    }
    if (!one) { outK[p] = uint2(0, 2u << 28); outTag[p] = tagHere = ~0u; return true; }
    const Tri v = triangleOf(s, id.x, p);
    const float3 w = v.shares(.5);
    Seen f;
    f.depth = depthOf(s, worldOf(v.r, v.point(w))), f.flat = flatOf(s, v), f.normal = shadingNormal(v, w), f.place = .5, f.triangle = id.x;
    // Other triangles of the draw, if they face another way there or lie off its plane, are other surfaces.
    if (any(id.yzw != id.x)) {
        const float near = 1.5 * s->across.w * (s->origin.w != 0 ? f.depth : 1);
        const float3 at = worldOf(v.r, v.point(w));
        float3 sum = f.normal;  // the mean over the samples, as ribs and facets need it
        float3 now = f.normal;
        uint last = id.x;
        for (uint i = 1; i < 4 && one; ++i) {
            if (id[i] == id.x) { sum += f.normal; continue; }
            if (id[i] == last) { sum += now; continue; }
            last = id[i];
            const Tri o = triangleOf(s, last, p);
            const float3 u = o.shares(kFour[i]);
            now = shadingNormal(o, u), sum += now;
            one = dot(now, f.normal) > .9 && abs(dot(worldOf(o.r, o.point(u)) - at, f.flat)) < near;
        }
        if (!one) { outK[p] = uint2(0, 2u << 28); outTag[p] = tagHere = ~0u; return true; }
        f.normal = normalize(sum);
    }
    const uint3 k = packSurface(f);
    tagHere = (k.y & 0x3fffffu) | (v.draw % 1021 + 1) << 22;
    outK[p] = uint2(asuint(f.depth), k.x | 1u << 28), outS[p] = k.yz, outTag[p] = tagHere;
    return false;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFind1(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
#ifdef QUICK
    if (lane < 2) gSeveral[lane] = 0, gDiffer[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
#endif
    const bool several = all(t.xy < g.scene->size) && find(int2(t.xy));
#ifdef QUICK
    if (several) InterlockedOr(gSeveral[lane >> 5], 1u << (lane & 31));
    gTag[lane] = tagHere;
    GroupMemoryBarrierWithGroupSync();
    if (tagHere != ~0u && ((lane & 7) != 7 && differ(tagHere, gTag[lane + 1]) || (lane & 7) != 0 && differ(tagHere, gTag[lane - 1]) || lane < 56 && differ(tagHere, gTag[lane + 8]) || lane > 7 && differ(tagHere, gTag[lane - 8])))
        InterlockedOr(gDiffer[lane >> 5], 1u << (lane & 31));
    GroupMemoryBarrierWithGroupSync();
    const uint tile = gid.x + gid.y * g.scene->tiles.x;
    if (lane == 0) g.several[tile] = uint2(gSeveral[0], gSeveral[1]), g.several[tile + g.scene->tiles.x * g.scene->tiles.y] = uint2(gDiffer[0], gDiffer[1]);
#endif
}
