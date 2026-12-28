// How much of each lamp arrives once the clouds have kept theirs: the lamps' shares, or all of the light where nothing else is in
// its way, times what every cloud lets by to the place (shadows.h, engine.lamp_shares.clouds).
//
//   csClouds      a group for 8 x 8 pixels, which first finds those of the clouds' pictures that say anything about its surfaces
//   csCloudsMany  the same of engine.many_lamps' product, whose tables are copied before: a lamp that was open all over a tile gets a
//                 name there where a cloud darkens it, and each surface its share
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "../view3d/cloud_shades.slang"
#include "many_arrives.slang"

struct Clouded {
    SurfaceCamera camera;
    float2 one;         // 1 / the size of the pictures
    uint shades, room;  // how many follow, and after them their groups; and records of `rest`
    uint lamps[6];      // which of the scene's a shade's `lamp` is
    uint pad0, pad1;
};
static const uint kMostShades = 4096u, kLamps = 6u;  // of these a node of engine.lamp_shares has three
struct Push {
    Clouded* frame;     // the shades follow, `lamp` being the lamp's place in the node, or in `lamps`
    uint* head;         // the most of `rest` any pixel names, and how much room there is; of the tables' own records likewise
    uint4* others;      // Surfaces::rest
    uint* shares;       // what arrives: engine.lamp_shares' two
    uint* rest;
    uint sharesRoom;       // records of `shares`; 0: all of the light arrives
    uint first8;           // which row of groups the dispatch begins with
    DescriptorHandle<Texture2D<uint>> firstShares;
    DescriptorHandle<RWTexture2D<uint>> first;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> pictures;
    DescriptorHandle<SamplerState> linear;
};
[[vk::push_constant]] ConstantBuffer<Push> gClouds;

// Which of the shades say anything about a group's surfaces: a bit for each of them, one for each word of those that isn't 0, and one for
// each group of shades that has such.
groupshared uint gsRest, gsAsked[kMostShades / 32u], gsSome[kMostShades / 1024u], gsNear[kMostShades / kShadeGroup / 32u];
groupshared float3 gsLow[64], gsHigh[64];

// The surfaces of a group's pixels, and what the clouds let by to them.
struct Here {
    Clouded* f;
    Surfaces seen;
    int2 p;
    uint count, more;
    CloudShadePictures pictures;
    CloudShade* shades() { return (CloudShade*)(f + 1); }
    // Which of the clouds' pictures say anything about them: for all 64 of the group, `at` this one's number.
    void asks(uint at) {
        if (at == 0u) gsRest = 0u;
        [ForceUnroll] for (uint n = 0u; n < kMostShades / 32u; n += 64u) gsAsked[at + n] = 0u;
        if (at < kMostShades / 1024u) gsSome[at] = 0u;
        if (at < kMostShades / kShadeGroup / 32u) gsNear[at] = 0u;
        float3 low = float3(1e30), high = float3(-1e30);
        for (uint k = 0u; k < count; ++k) {
            const Surface s = surfaceAt(seen, p, k);
            if (!s.lit) continue;
            const float3 here = surfacePoint((SurfaceCamera*)f, p, s);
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
        const float3 middle = 0.5 * (low + high), half = 0.5 * (high - low);
        const bool any = all(low <= high);
        CloudShadeGroup* groups = (CloudShadeGroup*)(shades() + f->shades);
        if (any)
            for (uint n = at; n * kShadeGroup < f->shades; n += 64u)
                if (groups[n].shades(middle, half)) InterlockedOr(gsNear[n >> 5u], 1u << (n & 31u));
        GroupMemoryBarrierWithGroupSync();
        if (any)
            for (uint m = at; m < f->shades; m += 64u)
                if ((gsNear[m / kShadeGroup >> 5u] >> (m / kShadeGroup & 31u) & 1u) != 0u && shadesBox(shades()[m], middle, half)) {
                    InterlockedOr(gsAsked[m >> 5u], 1u << (m & 31u));
                    InterlockedOr(gsSome[m >> 10u], 1u << (m >> 5u & 31u));
                }
        GroupMemoryBarrierWithGroupSync();
    }
    void lets<let N : int>(Surface s, inout float by[N]) {
        const float3 here = surfacePoint((SurfaceCamera*)f, p, s);
        float3 right, down;
        sides(f->camera, sight(f->camera, float2(p) + s.place), s.depth, s.flat, right, down);
        for (uint v = 0u; v * 1024u < f->shades; ++v)
            for (uint words = gsSome[v]; words != 0u; words &= words - 1u) {
                const uint w = 32u * v + firstbitlow(words);
                for (uint bits = gsAsked[w]; bits != 0u; bits &= bits - 1u) {
                    const CloudShade m = shades()[32u * w + firstbitlow(bits)];
                    const float some = cloudLets(m, pictures, here, right, down);
                    [ForceUnroll] for (uint j = 0u; j < uint(N); ++j)
                        if (j == m.lamp) by[j] *= some;
                }
            }
    }
};
Here hereAt(Clouded* f, uint2 id, uint4* others, DescriptorHandle<Texture2D<uint2>> k, DescriptorHandle<Texture2D<uint2>> s, DescriptorHandle<Texture2D<uint>> more,
            DescriptorHandle<Texture2D<float4>> pictures, DescriptorHandle<SamplerState> linear) {
    Here h;
    h.f = f, h.p = int2(id), h.seen = {others, k, s, more}, h.pictures = {pictures, linear, f->one};
    h.count = all(id < uint2(f->camera.width, f->camera.height)) ? k.Load(int3(h.p, 0)).y >> 28 : 0u;
    h.more = h.count > 1u ? more.Load(int3(h.p, 0)) : 0u;
    return h;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csClouds(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    Clouded* f = gClouds.frame;
    id.y += 8u * gClouds.first8;
    Here h = hereAt(f, id.xy, gClouds.others, gClouds.k, gClouds.s, gClouds.more, gClouds.pictures, gClouds.linear);
    if (all(id.xy == 0u)) gClouds.head[1] = f->room;
    h.asks(at);
    const int2 p = h.p;
    if (h.count == 0u && all(id.xy < uint2(f->camera.width, f->camera.height))) gClouds.first.Store(p, gClouds.sharesRoom != 0u ? gClouds.firstShares.Load(int3(p, 0)) : ~0u);
    for (uint k = 0u; k < h.count; ++k) {
        const Surface s = surfaceAt(h.seen, p, k);
        uint word = gClouds.sharesRoom == 0u ? ~0u : k == 0u ? gClouds.firstShares.Load(int3(p, 0)) : s.index < gClouds.sharesRoom ? gClouds.shares[s.index] : ~0u;
        if (s.lit) {
            float by[3] = {1.0, 1.0, 1.0};
            h.lets(s, by);
            const float3 all = float3(by[0], by[1], by[2]);
            if (any(all < 1.0)) {
                const uint3 of = uint3(float3(word & 1023u, word >> 10u & 1023u, word >> 20u & 1023u) * all + 0.5);
                word = of.x | of.y << 10u | of.z << 20u;
            }
        }
        if (k == 0u) gClouds.first.Store(p, word);
        else if (s.index < f->room) gClouds.rest[s.index] = word;
    }
    if (at == 0u && gsRest != 0u) InterlockedMax(gClouds.head[0], gsRest);
}

struct ManyPush {
    Clouded* frame;
    uint* head;
    uint4* others;
    uint2* shares;      // engine.many_lamps' `rest`
    uint2* rest;
    ManyTile* tables;   // the copy
    uint sharesRoom, across;    // records of `shares`, or kNoShares; the tables' tiles in a row
    uint alone, aloneRoom;      // bytes from the tables to their own records, and how many there is room for
    DescriptorHandle<Texture2D<uint2>> firstShares;
    DescriptorHandle<RWTexture2D<uint2>> first;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> pictures;
    DescriptorHandle<SamplerState> linear;
};
[[vk::push_constant]] ConstantBuffer<ManyPush> gMany;
static const uint kNoShares = ~0u;  // nothing else is in any lamp's way: `tables` holds nothing yet
groupshared uint gsDark, gsAlone;
// Of the lamps that the tile's blocks of 4 x 4 speak for, a bit of those that are dark (by their places in Clouded::lamps); and of each block how
// many of its pixels were asked and how much they lost of each, in 1023rds.
groupshared uint gsWeak, gsAsking[4], gsLost[4][6];
groupshared ManyTile gsWas, gsTile;
uint2 slotBits(uint k, uint v) { return k < 3u ? uint2(v << (10u * k), 0u) : uint2(0u, v << (10u * (k - 3u))); }

// A lamp that was open: a name of its own, or a part of the last slot, which then speaks for several.
void named(inout ManyTile t, uint lamp) {
    t.open &= ~lampBit(lamp);
    [ForceUnroll] for (uint k = 0u; k < kSlots; ++k)
        if (slotLamp(t.slots, k) == 0u && (k != kLastSlot || all(t.rest == 0u))) {
            t.slots |= slotBits(k, lamp + 1u);
            return;
        }
    const uint last = slotLamp(t.slots, kLastSlot);
    if (last != 0u) {
        t.rest |= lampBit(last - 1u);
        t.slots &= ~slotBits(kLastSlot, 1023u);
        // Of one whose matte and mirrored light had a share each the first of the two speaks for both.
        if (slotLamp(t.slots, kLastSlot - 1u) == last) t.slots &= ~slotBits(kLastSlot - 1u, 3u << 7u), t.rest &= ~lampBit(last - 1u);
    }
    t.rest |= lampBit(lamp);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCloudsMany(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    Clouded* f = gMany.frame;
    Here h = hereAt(f, id.xy, gMany.others, gMany.k, gMany.s, gMany.more, gMany.pictures, gMany.linear);
    if (all(id.xy == 0u)) gMany.head[1] = f->room, gMany.head[3] = gMany.aloneRoom;
    if (at == 0u) gsDark = gsAlone = 0u;
    if (at < 4u) {
        gsAsking[at] = 0u;
        [ForceUnroll] for (uint j = 0u; j < kLamps; ++j) gsLost[at][j] = 0u;
    }
    h.asks(at);
    const int2 p = h.p;
    float by[4][6];
    bool asking = false;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        [ForceUnroll] for (uint j = 0u; j < kLamps; ++j) by[k][j] = 1.0;
        if (k >= h.count) continue;
        const Surface s = surfaceAt(h.seen, p, k);
        if (!s.lit) continue;
        h.lets(s, by[k]);
        if (k == 0u) asking = true;
        uint dark = 0u;
        [ForceUnroll] for (uint j = 0u; j < kLamps; ++j) dark |= by[k][j] < 0.9995 ? 1u << j : 0u;
        if (dark != 0u) InterlockedOr(gsDark, dark);
    }
    GroupMemoryBarrierWithGroupSync();
    const bool none = gMany.sharesRoom == kNoShares;
    if (at == 0u) {
        ManyTile* tile = gMany.tables + group.y * gMany.across + group.x;
        ManyTile t = {};
        if (none) t.open = ~0u;
        else t = *tile;
        gsWas = t;
        gsWeak = 0u;
        for (uint bits = gsDark; bits != 0u; bits &= bits - 1u) {
            const uint lamp = f->lamps[firstbitlow(bits)];
            if (hasLamp(t.open, lamp)) named(t, lamp);
            else if (hasLamp(t.part, lamp)) gsWeak |= bits & (~bits + 1u);
        }
        gsTile = t;
        if (gsDark != 0u || none) *tile = t;
    }
    GroupMemoryBarrierWithGroupSync();
    const ManyTile was = gsWas;
    if (gsWeak != 0u && asking) {
        const uint block = (at >> 2 & 1u) | (at >> 5 & 1u) << 1;
        InterlockedAdd(gsAsking[block], 1u);
        for (uint bits = gsWeak; bits != 0u; bits &= bits - 1u) InterlockedAdd(gsLost[block][firstbitlow(bits)], uint(saturate(1.0 - by[0][firstbitlow(bits)]) * 1023.0 + 0.5));
    }
    if (h.count == 0u && all(id.xy < uint2(f->camera.width, f->camera.height))) gMany.first.Store(p, none ? 0u : gMany.firstShares.Load(int3(p, 0)));
    for (uint k = 0u; k < h.count; ++k) {
        const Surface s = surfaceAt(h.seen, p, k);
        uint2 word = none ? 0u : k == 0u ? gMany.firstShares.Load(int3(p, 0)) : s.index < gMany.sharesRoom ? gMany.shares[s.index] : 0u;
        const bool alone = word.y >= kAlone;
        const uint record = word.y & ~kAlone;
        if (alone) InterlockedMax(gsAlone, record + 1u);
        if (gsDark != 0u && s.lit && !(alone && record >= gMany.aloneRoom)) {
            ManyAlone* own = (ManyAlone*)(uint64_t(gMany.tables) + uint64_t(gMany.alone)) + record;
            uint2 slots = gsTile.slots, before = was.slots, rest = gsTile.rest, shares = word, open = was.open;
            if (alone) slots = before = own->slots, rest = own->rest, shares = own->shares, open = 0u;
            uint2 now = 0u;
            [ForceUnroll] for (uint n = 0u; n < kSlots; ++n) {
                float v = float(tenBits(shares, n)) * (1.0 / 1023.0);
                const uint name = slotLamp(slots, n);
                if (name != 0u) {
                    if (name != slotLamp(before, n)) v = 1.0;
                    [ForceUnroll] for (uint j = 0u; j < kLamps; ++j)
                        if (f->lamps[j] + 1u == name) v *= by[k][j];
                } else if (n == kLastSlot && any(rest != 0u)) {  // the mean of those that it speaks for
                    float sum = 0.0;
                    uint2 of = rest;
                    const float all = float(countbits(of.x) + countbits(of.y));
                    while (any(of != 0u)) {
                        const uint lamp = nextLamp(of);
                        float one = hasLamp(open, lamp) ? 1.0 : v;
                        [ForceUnroll] for (uint j = 0u; j < kLamps; ++j)
                            if (f->lamps[j] == lamp) one *= by[k][j];
                        sum += one;
                    }
                    v = sum / all;
                }
                now |= slotBits(n, uint(v * 1023.0 + 0.5));
            }
            if (alone) own->shares = now;
            else word = now;
        }
        if (k == 0u) gMany.first.Store(p, word);
        else if (s.index < f->room) gMany.rest[s.index] = word;
    }
    GroupMemoryBarrierWithGroupSync();
    if (at < 4u && gsWeak != 0u && gsAsking[at] != 0u) {  // the four bits that a block has of each
        uint* blocks = (uint*)(gMany.tables + gMany.across * ((f->camera.height + 7u) / 8u));
        uint* own = blocks + kLampBlockWords * ((2u * group.y + (at >> 1)) * 2u * gMany.across + 2u * group.x + (at & 1u));
        for (uint bits = gsWeak; bits != 0u; bits &= bits - 1u) {
            const uint j = firstbitlow(bits), lamp = f->lamps[j], turn = 4u * (lamp & 7u), had = own[2u + (lamp >> 3)] >> turn & 15u;
            if (had < 2u) continue;  // not known, or none
            const float left = 1.0 - float(gsLost[at][j]) / (1023.0 * float(gsAsking[at]));
            own[2u + (lamp >> 3)] = own[2u + (lamp >> 3)] & ~(15u << turn) | (1u + uint(float(had - 1u) * left + 0.5)) << turn;
        }
    }
    if (at == 0u && gsRest != 0u) InterlockedMax(gMany.head[0], gsRest);
    if (at == 0u && gsAlone != 0u) InterlockedMax(gMany.head[2], gsAlone);
}
