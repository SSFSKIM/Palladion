//! targets spirv
// The second view of a blurred frame takes the light of many lamps from the first one's (cpp/render/shadows), as from_first.slang does
// that of three: each surface goes to where it stood in the first view, and takes what arrives at the up to four pixels about it there
// that lie on its plane. A lamp was asked there for the whole shutter, so it is the same light.
//
// But what a surface's shares are of, its tile says, and the tiles of the two views don't lie alike. So a tile here first gathers what
// the tiles know that its surfaces come from: a lamp that is open in all of them is open, one that is dark in all is dark, and what any
// has by name, or some have open and some dark, it has by name. Then each surface finds its shares of those, and each block of 4 x 4 what
// it says of the weak lamps. A surface that stood nowhere in the first view has lamps of its own, for which many_rays.slang's csOwn asks.
import palladion.gpu.push;
#define MANY
#include "trace.slang"
#include "many_slots.slang"
#include "was.slang"

struct FirstView {  // the pass's table: what the first view has
    uint4* others;  // Surfaces::rest
    uint2* rest;    // its other surfaces' shares
    ManyTile* tables;
    [MayBeNull] uint* copies;  // the product of engine.copies, where copies move
    DescriptorHandle<Texture2D<uint2>> light;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint>> more;
    uint room, aloneRoom;  // records of `rest`, and of its ManyAlones
};
struct ManyFirst {
    ShadowFrame* frame;
    uint* work;        // many_rays.slang's
    ManyTile* tables;
    uint2* rest;
    uint4* others;     // Surfaces::rest
    FirstView* was;
    uint* owns;
    DescriptorHandle<RWTexture2D<uint2>> light;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<ManyFirst> gFirst;

uint2 tilesOf() { return (uint2(gFirst.frame->camera.width, gFirst.frame->camera.height) + 7u) / 8u; }
ManyTile wasTile(int2 q) { return gFirst.was->tables[uint(q.y >> 3) * tilesOf().x + uint(q.x >> 3)]; }
uint* blocksIn(ManyTile* tables) { return (uint*)(uint64_t(tables) + uint64_t(manyOf(gFirst.frame)->blocks)); }
// Where a surface has its light from: a corner of four pixels of the first view, how much of each in eight bits, and in three which of its
// pixel's surfaces it is. `alone`: it is a record of its own there, which is taken whole.
struct Found {
    uint corner, weights, which, alone;
    int2 pixel(uint c) { return int2(int(corner << 16) >> 16, int(corner) >> 16) + int2(c & 1u, c >> 1); }
    uint weight(uint c) { return weights >> (8u * c) & 255u; }
    uint heaviest() {
        uint best = 0u;
        [ForceUnroll] for (uint c = 1; c < 4; ++c) if (weight(c) > weight(best)) best = c;
        return best;
    }
    uint2 shares(uint c) {
        const int2 q = pixel(c);
        const uint j = which >> (3u * c) & 7u;
        if (j == 0u) return gFirst.was->light.Load(int3(q, 0));
        const uint at = gFirst.was->more.Load(int3(q, 0)) + j - 1u;
        return at < gFirst.was->room ? gFirst.was->rest[at] : 0u;
    }
};
struct Back { float3 at, flat, normal; float pixel; };  // a surface as it was
Found wasAt(int2 p, Surface s, out Back back) {
    ShadowFrame* f = gFirst.frame;
    Was* was = (Was*)(uint64_t(f) + uint64_t(manyOf(f)->was));
    Spot spot = spotOf(f, uint2(p), s);
    back = { spot.at, s.flat, s.normal, 0.0 };
    if (was->moves != 0u) {
        uint* chunks = (uint*)((float4*)(was + 1) + 3u * was->draws);
        float3 at = spot.at;
        carriedBack(was, gFirst.was->copies, chunks, s, at, back.normal);
        carriedBack(was, gFirst.was->copies, chunks, s, back.at, back.flat);
    }
    Found o = { 0u, 0u, 0u, 0u };
    const float4 v = float4(back.at, 1.0);
    const float3 there = float3(dot(was->place[0], v), dot(was->place[1], v), dot(was->place[2], v));
    if (there.z <= 0.0) return o;
    back.pixel = was->camera.perspective != 0.0 ? was->camera.pixel * there.z : was->camera.pixel;
    const float2 px = (was->camera.perspective != 0.0 ? there.xy / there.z : there.xy) - 0.5;
    if (any(px < -1.0) || any(px > float2(was->camera.width, was->camera.height))) return o;
    const int2 corner = int2(floor(px));
    const float2 part = px - float2(corner);
    const float near = 1.0 / (length(spot.across) * 1.5 + 1e-4);  // from_first.slang's
    o.corner = uint(corner.x) & 0xffffu | uint(corner.y) << 16;
    float each[4], sum = 0.0, lone = 0.0;
    uint loneAt = 0u;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        each[c] = 0.0;
        const int2 q = o.pixel(c);
        const float w = ((c & 1u) != 0u ? part.x : 1.0 - part.x) * ((c >> 1) != 0u ? part.y : 1.0 - part.y);
        if (w < .02 || any(q < 0) || q.x >= int(was->camera.width) || q.y >= int(was->camera.height)) continue;
        uint2 key = gFirst.was->k.Load(int3(q, 0));
        const uint many = min(key.y >> 28, 8u);
        const uint more = many > 1u ? gFirst.was->more.Load(int3(q, 0)) : 0u;
        for (uint j = 0; j < many; ++j) {
            if (j != 0u) key = gFirst.was->others[more + j - 1u].xy;
            const float3 other = pointOf(was->camera, float2(q) + 0.5, asfloat(key.x));
            const float on = saturate(1.0 - abs(dot(other - back.at, back.flat)) * near);
            if (on <= 0.0 || dot(fromOctahedral(key.y & 0xfffffffu, 14), back.flat) <= .9) continue;
            o.which |= j << (3u * c);
            if (o.shares(c).y < kAlone) each[c] = w * on, sum += w * on;
            else if (w * on > lone) lone = w * on, loneAt = c;
            break;
        }
    }
    if (sum > .2) [ForceUnroll] for (uint c = 0; c < 4; ++c) o.weights |= uint(each[c] * 255.0 + .5) << (8u * c);
    else if (lone > .2) o.weights = 255u << (8u * loneAt), o.alone = 1u;
    return o;
}

static const uint kFewSteps = 4u;   // eight rays (many_rays.slang's raysOf), for a lamp that no surface of the first view knows and this one faces
static const float kSlight = .02;  // of a tile's light: what may less, and is open in some of the tiles it comes from and dark in others, is told by blocks
groupshared uint gOpen[2], gPart[2], gKept[2], gDark[2], gTwo[2], gMost, gRep[4];
groupshared uint gNamed[6];  // the tile's: its slots, part, and what shares the last
groupshared Skin gSkin[4];
groupshared Back gBack[4];
groupshared Found gFound[4];
groupshared float gWeigh[64][4], gSum[4], gGives[64];
uint spread(uint bits) {  // a bit to a nibble
    bits = (bits | bits << 12) & 0x000f000fu;
    bits = (bits | bits << 6) & 0x03030303u;
    return (bits | bits << 3) & 0x11111111u;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csManyFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    ShadowFrame* f = gFirst.frame;
    ManyLamps* m = manyOf(f);
    if (at < 2u) gOpen[at] = gPart[at] = gKept[at] = gDark[at] = gTwo[at] = 0u;
    if (at < 4u) gRep[at] = ~0u;
    if (at == 0u) gMost = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        gFirst.owns[0] = 0u, gFirst.owns[1] = gFirst.owns[2] = gFirst.owns[3] = 1u;
        gFirst.work[kGivenOwn] = f->list, gFirst.work[kGivenRest] = f->room, gFirst.work[kGivenAlone] = m->aloneRoom;
    }
    const int2 p = int2(id.xy);
    const uint q = (lane.x >> 2) + (lane.y >> 2) * 2u;
    const uint mine = (all((lane.xy & 3u) == 3u) ? 16u : (lane.x * 5u + lane.y * 3u + 2u) & 15u) << 8 | at;
    const Surfaces surfaces = { gFirst.others, gFirst.k, gFirst.s, gFirst.more };
    const uint count = all(id.xy < uint2(f->camera.width, f->camera.height)) ? surfaceCount(surfaces, p) : 0u;
    Found found[4];
    Back first = {};
    if (count > 1u) InterlockedMax(gMost, gFirst.more.Load(int3(p, 0)) + count - 1u);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) found[k] = { 0u, 0u, 0u, 0u };
    uint2 open = 0u, part = 0u, kept = 0u, dark = 0u, two = 0u;
    for (uint k = 0; k < min(count, 4u); ++k) {
        const Surface s = surfaceAt(surfaces, p, k);
        if (!s.lit) continue;
        Back back;
        found[k] = wasAt(p, s, back);
        if (found[k].weights == 0u || found[k].alone != 0u) continue;
        if (k == 0u) first = back, InterlockedMin(gRep[q], mine);
        int2 last = -1;
        for (uint c = 0; c < 4; ++c) {
            const int2 from = found[k].pixel(c);
            if (found[k].weight(c) == 0u || all(from >> 3 == last)) continue;
            last = from >> 3;
            const ManyTile t = wasTile(from);
            uint2 names = t.rest;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                const uint name = slotLamp(t.slots, j);
                if (name == 0u) continue;
                names |= lampBit(name - 1u);
                if (slotPart(t.slots, j) == 1u) two |= lampBit(name - 1u);
            }
            open |= t.open, part |= t.part, kept |= names, dark |= ~(t.open | t.part | names);
        }
    }
    [ForceUnroll] for (uint h = 0; h < 2; ++h) {
        if (open[h] != 0u) InterlockedOr(gOpen[h], open[h]);
        if (part[h] != 0u) InterlockedOr(gPart[h], part[h]);
        if (kept[h] != 0u) InterlockedOr(gKept[h], kept[h]);
        if (dark[h] != 0u) InterlockedOr(gDark[h], dark[h]);
        if (two[h] != 0u) InterlockedOr(gTwo[h], two[h]);
    }
    GroupMemoryBarrierWithGroupSync();
    if (gRep[q] == mine) {
        const Surface s = surfaceAt(surfaces, p, 0u);
        gSkin[q] = skinOf(f, s, spotOf(f, id.xy, s).at), gBack[q] = first, gFound[q] = found[0];
    }
    GroupMemoryBarrierWithGroupSync();
    // How much each of those may give that some surface here has by name, or that some have open and some dark.
    const uint2 all_ = uint2(gOpen[0] | gPart[0] | gKept[0], gOpen[1] | gPart[1] | gKept[1]), mixed = uint2(gOpen[0] & gDark[0], gOpen[1] & gDark[1]) & ~uint2(gKept[0], gKept[1]);
    const bool weighs = any(mixed != 0u) || countbits(gKept[0]) + countbits(gKept[1]) > kSlots;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) gWeigh[at][c] = weighs && at < f->lamps && hasLamp(all_, at) && gRep[c] != ~0u ? mayGive(f, at, castLamp(f, kMoments / 2u, at), gSkin[c]) : 0.0;
    GroupMemoryBarrierWithGroupSync();
    if (at < 4u) {
        float sum = 0.0;
        for (uint l = 0; l < f->lamps; ++l) sum += gWeigh[l][at];
        gSum[at] = sum;
    }
    GroupMemoryBarrierWithGroupSync();
    float most = 0.0;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) if (gSum[c] > 0.0) most = max(most, gWeigh[at][c] / gSum[c]);
    gGives[at] = most;
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u) {
        ManyTile t = {};
        uint2 left = uint2(gKept[0], gKept[1]);
        uint2 of = mixed;
        while (any(of != 0u)) {
            const uint l = nextLamp(of);
            if (gGives[l] >= kSlight) left |= lampBit(l);
            else t.part |= lampBit(l);
        }
        t.part = (t.part | uint2(gPart[0], gPart[1])) & ~left, t.open = uint2(gOpen[0], gOpen[1]) & ~left & ~t.part;
        uint2 named = left;
        if (countbits(left.x) + countbits(left.y) > kSlots) {
            named = 0u;
            [ForceUnroll] for (uint k = 0; k < kLastSlot; ++k) {
                uint2 those = left;
                uint best = 0u;
                float greatest = -1.0;
                while (any(those != 0u)) {
                    const uint l = nextLamp(those);
                    if (gGives[l] > greatest) greatest = gGives[l], best = l;
                }
                named |= lampBit(best), left &= ~lampBit(best);
            }
            t.rest = left;
        }
        uint spare = any(t.rest != 0u) ? 0u : kSlots - countbits(named.x) - countbits(named.y);
        for (uint k = 0; k < kSlots && any(named != 0u); ++k) {
            const uint l = nextLamp(named);
            const bool parts = spare > 0u && hasLamp(uint2(gTwo[0], gTwo[1]), l);
            t.slots |= inTen(l + 1u | (parts ? 1u << 7 : 0u), k);
            if (parts) --spare, ++k, t.slots |= inTen(l + 1u | 2u << 7, k);
        }
        gFirst.tables[group.y * tilesOf().x + group.x] = t;
        gNamed[0] = t.slots.x, gNamed[1] = t.slots.y, gNamed[2] = t.part.x, gNamed[3] = t.part.y, gNamed[4] = t.rest.x, gNamed[5] = t.rest.y;
        if (gMost != 0u) InterlockedMax(gFirst.work[kRestMost], gMost);
    }
    GroupMemoryBarrierWithGroupSync();
    ManyTile here = {};
    here.slots = uint2(gNamed[0], gNamed[1]), here.part = uint2(gNamed[2], gNamed[3]), here.rest = uint2(gNamed[4], gNamed[5]);
    const Slots slots = slotsOf(here);
    if (count == 0u && all(id.xy < uint2(f->camera.width, f->camera.height))) gFirst.light.Store(p, 0u);
    for (uint k = 0; k < count; ++k) {
        const Surface s = surfaceAt(surfaces, p, k);
        uint2 answer = 0u;
        const Found o = found[min(k, 3u)];
        if (s.lit && (k > 3u || o.weights == 0u || o.alone != 0u)) {
            answer = uint2(0u, kAlone);
            const uint was = k > 3u || o.alone == 0u ? ~0u : o.shares(o.heaviest()).y & ~kAlone;
            if (was < gFirst.was->aloneRoom) {
                uint n;
                InterlockedAdd(gFirst.work[kAlones], 1u, n);
                if (n < m->aloneRoom) ((ManyAlone*)(uint64_t(gFirst.tables) + uint64_t(m->alone)))[n] = ((ManyAlone*)(uint64_t(gFirst.was->tables) + uint64_t(m->alone)))[was];
                answer.y |= n;
            } else if (any(thingOf(f, s.triangle).lights != 0u)) listFor(gFirst.work, gFirst.owns, (uint*)(uint64_t(gFirst.work) + uint64_t(m->lists)), f->list, id.xy, k | kAsksAll);
            else answer = 0u;
        } else if (s.lit && slots.many != 0u) {
            float shares_[6], weights[6];
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) shares_[j] = weights[j] = 0.0;
            int2 last = -1;
            uint there = 0u;
            for (uint c = 0; c < 4; ++c) {
                const int2 from = o.pixel(c);
                const float w = float(o.weight(c));
                if (w == 0.0) continue;
                if (any(from >> 3 != last)) last = from >> 3, there = thereOf(slots, wasTile(from));
                const uint2 shares = o.shares(c);
                [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                    const uint v = there >> (4u * j) & 15u;
                    float share = v == kThereOpen ? 1.0 : 0.0, counts = w;
                    if (j >= slots.many || slots.shared(j) || v == kThereNot) continue;
                    if (v < kSlots) share = shareIn(shares, v), counts = tenBits(shares, v) == kNotAskedShare ? 0.0 : w;
                    if (v == kThereBlocks) {
                        const uint l = slots.lamp(j);
                        uint* block = blocksIn(gFirst.was->tables) + kLampBlockWords * (uint(from.y >> 2) * 2u * tilesOf().x + uint(from.x >> 2));
                        const uint n = block[2u + (l >> 3)] >> (4u * (l & 7u)) & 15u;
                        share = n != 0u ? float(n - 1u) / 14.0 : .5, counts = n != 0u ? w : .01 * w;
                    }
                    shares_[j] += counts * share, weights[j] += counts;
                }
            }
            // What shares the last slot, from the nearest pixel alone: the mean of what they give this surface.
            if (any(here.rest != 0u)) {
                const uint c = o.heaviest();
                const ManyTile t = wasTile(o.pixel(c));
                const uint2 shares = o.shares(c);
                ManyKnown known = {};
                known.open = t.open, known.slots = t.slots, known.shares = shares, known.rest = t.rest;
                if (all((here.rest & ~t.rest) == 0u)) shares_[kLastSlot] = shareIn(shares, kLastSlot), weights[kLastSlot] = 1.0;
                else {
                    const Skin skin = skinOf(f, s, spotOf(f, id.xy, s).at);
                    uint2 those = here.rest;
                    while (any(those != 0u)) {
                        const uint l = nextLamp(those);
                        const float2 gives = partsOf(f, l, castLamp(f, kMoments / 2u, l), skin);
                        float2 arrives;
                        if (gives.x + gives.y <= 0.0 || (!known.told(l, arrives) && hasLamp(t.part, l))) continue;
                        shares_[kLastSlot] += dot(gives, arrives), weights[kLastSlot] += gives.x + gives.y;
                    }
                }
            }
            uint steps = 0u;
            const Spot spot = spotOf(f, id.xy, s);
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                if (j >= slots.many) continue;
                if (weights[j] > 0.0) answer |= packShare(shares_[j] / weights[j], j);
                else {
                    answer |= inTen(kNotAskedShare, j);
                    if (!slots.shared(j) && slotLamp(slots.names, j) != 0u && everFaces(f, slots.lamp(j), spot)) steps |= kFewSteps << (3u * j);
                }
            }
            if (steps != 0u) listFor(gFirst.work, gFirst.owns, (uint*)(uint64_t(gFirst.work) + uint64_t(m->lists)), f->list, id.xy, k | 3u << 2 | steps << kRaysAt);
        }
        if (k == 0u) gFirst.light.Store(p, answer);
        else if (s.index < f->room) gFirst.rest[s.index] = answer;
    }
    if (at >= 4u) return;
    // What a block says: what the first view's does that lies most like it and nearest; of lamps that the tile there knows otherwise, that.
    const uint r = gRep[at];
    uint* block = blocksIn(gFirst.tables) + kLampBlockWords * ((group.y * 2u + (at >> 1)) * 2u * tilesOf().x + group.x * 2u + (at & 1u));
    uint v[8] = {};
    block[0] = 0u, block[1] = 15u << 28;
    if (r != ~0u) {
        const uint2 c = uint2(r & 7u, r >> 3 & 7u);
        block[0] = gFirst.k.Load(int3(int2(group.xy * 8u + c), 0)).x, block[1] = octahedral(gSkin[at].normal, 14) | ((c.x & 3u) | (c.y & 3u) << 2) << 28;
        const uint heavy = gFound[at].heaviest();
        const int2 from = gFound[at].pixel(heavy);
        const ManyTile t = wasTile(from);
        const uint2 shares = gFound[at].shares(heavy);
        uint* near[4];
        float4 much;
        Was* was = (Was*)(uint64_t(f) + uint64_t(m->was));
        blocksAbout(blocksIn(gFirst.was->tables), was->camera, tilesOf() * 2u, from, gBack[at].at, gBack[at].flat, gBack[at].normal, gBack[at].pixel, near, much);
        uint best = 0u;
        [ForceUnroll] for (uint n = 1; n < 4; ++n) if (much[n] > much[best]) best = n;
        const uint shared = 1u + uint(shareIn(shares, kLastSlot) * 14.0 + .5);
        [ForceUnroll] for (uint w = 0; w < 8; ++w) {
            const uint h = w >> 2, by = 8u * (w & 3u);
            const uint open_ = spread(t.open[h] >> by & 255u), weak = spread(t.part[h] >> by & 255u), rest = spread(t.rest[h] >> by & 255u), dark_ = 0x11111111u & ~(open_ | weak | rest);
            v[w] = open_ * 15u | dark_ | rest * shared | (much[best] > 0.0 ? near[best][2u + w] & weak * 15u : 0u);
        }
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            const uint name = slotLamp(t.slots, j);
            if (name == 0u || slotPart(t.slots, j) == 2u) continue;
            const uint l = name - 1u, by = 4u * (l & 7u);
            v[l >> 3] = v[l >> 3] & ~(15u << by) | (1u + uint(shareIn(shares, j) * 14.0 + .5)) << by;
        }
    }
    [ForceUnroll] for (uint w = 0; w < 8; ++w) block[2u + w] = v[w];
}
