//! targets spirv
// How much of each lamp arrives once the clouds have kept theirs: the lamps' shares, or all of the light where nothing else is in
// its way, times what every cloud lets by to the place (shadows.h, engine.lamp_shares.clouds).
//
//   csClouds  a group for 8 x 8 pixels, which first finds those of the clouds' pictures that say anything about its surfaces
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "../view3d/cloud_shades.slang"

struct Clouded {
    SurfaceCamera camera;
    float2 one;         // 1 / the size of the pictures
    uint shades, room;  // how many follow, and records of `rest`
};
static const uint kMostShades = 512u, kLamps = 3u;
struct Push {
    Clouded* frame;     // the shades follow, `lamp` being the lamp's place in the node or kLamps of one that isn't its
    uint* head;         // the most of `rest` any pixel names; how much room there is
    uint4* others;      // Surfaces::rest
    uint* shares;       // what arrives: engine.lamp_shares' two
    uint* rest;
    DescriptorHandle<Texture2D<uint>> firstShares;
    DescriptorHandle<RWTexture2D<uint>> first;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> pictures;
    DescriptorHandle<SamplerState> linear;
    uint sharesRoom, pad;  // records of `shares`; 0: all of the light arrives
};
[[vk::push_constant]] ConstantBuffer<Push> gClouds;

groupshared uint gsRest, gsAsked[kMostShades / 32u];
groupshared float3 gsLow[64], gsHigh[64];

[shader("compute")]
[numthreads(8, 8, 1)]
void csClouds(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    Clouded* f = gClouds.frame;
    CloudShade* shades = (CloudShade*)(f + 1);
    const int2 p = int2(id.xy);
    const Surfaces seen = {gClouds.others, gClouds.k, gClouds.s, gClouds.more};
    const bool inside = all(id.xy < uint2(f->camera.width, f->camera.height));
    const uint count = inside ? gClouds.k.Load(int3(p, 0)).y >> 28 : 0u, more = count > 1u ? gClouds.more.Load(int3(p, 0)) : 0u;
    if (all(id.xy == 0u)) gClouds.head[1] = f->room;
    if (at == 0u) gsRest = 0u;
    if (at < kMostShades / 32u) gsAsked[at] = 0u;
    float3 low = float3(1e30), high = float3(-1e30);
    for (uint k = 0u; k < count; ++k) {
        const Surface s = surfaceAt(seen, p, k);
        if (!s.lit) continue;
        const float3 here = surfacePoint(&f->camera, p, s);
        low = min(low, here), high = max(high, here);
    }
    gsLow[at] = low, gsHigh[at] = high;
    GroupMemoryBarrierWithGroupSync();
    if (count > 1u) InterlockedMax(gsRest, more + count - 1u);
    [ForceUnroll] for (uint half = 32u; half != 0u; half >>= 1u) {  // all of them, in six turns
        if (at < half) gsLow[at] = min(gsLow[at], gsLow[at + half]), gsHigh[at] = max(gsHigh[at], gsHigh[at + half]);
        GroupMemoryBarrierWithGroupSync();
    }
    low = gsLow[0], high = gsHigh[0];
    if (all(low <= high))
        for (uint m = at; m < f->shades; m += 64u)
            if (shades[m].lamp < kLamps && shadesBox(shades[m], 0.5 * (low + high), 0.5 * (high - low))) InterlockedOr(gsAsked[m >> 5u], 1u << (m & 31u));
    GroupMemoryBarrierWithGroupSync();
    const CloudShadePictures pictures = {gClouds.pictures, gClouds.linear, f->one};
    if (inside && count == 0u) gClouds.first.Store(p, gClouds.sharesRoom != 0u ? gClouds.firstShares.Load(int3(p, 0)) : ~0u);
    for (uint k = 0u; k < count; ++k) {
        const Surface s = surfaceAt(seen, p, k);
        uint word = gClouds.sharesRoom == 0u ? ~0u : k == 0u ? gClouds.firstShares.Load(int3(p, 0)) : s.index < gClouds.sharesRoom ? gClouds.shares[s.index] : ~0u;
        if (s.lit) {
            const float3 here = surfacePoint(&f->camera, p, s);
            float3 right, down, lets = float3(1);
            const float3 way = sight(f->camera, float2(p) + s.place);
            sides(f->camera, way, s.depth, s.flat, right, down);
            for (uint w = 0u; w * 32u < f->shades; ++w)
                for (uint bits = gsAsked[w]; bits != 0u; bits &= bits - 1u) {
                    const CloudShade m = shades[32u * w + firstbitlow(bits)];
                    lets[m.lamp] *= cloudLets(m, pictures, here, right, down);
                }
            if (any(lets < 1.0)) {
                const uint3 of = uint3(float3(word & 1023u, word >> 10u & 1023u, word >> 20u & 1023u) * lets + 0.5);
                word = of.x | of.y << 10u | of.z << 20u;
            }
        }
        if (k == 0u) gClouds.first.Store(p, word);
        else if (s.index < f->room) gClouds.rest[s.index] = word;
    }
    if (at == 0u && gsRest != 0u) InterlockedMax(gClouds.head[0], gsRest);
}
