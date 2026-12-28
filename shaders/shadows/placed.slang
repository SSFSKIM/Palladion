//! targets spirv
// How much of up to three lamps arrives at places that are no pixel's: the light of a brush mark as a whole, at the mark's own
// place (shadows.h, engine.placed_light). Every place asks the same points of a lamp at the same moments. So two marks beside each
// other tell no grain apart, a mark at rest keeps its light from frame to frame, and one that a shadow's edge passes goes over in
// steps of one point.
//
//   csPlaced  few rays a place and lamp. Where they agree that is the answer; the others are listed
//   csMany    those of the list again, by many
//   csOnce    one ray a place and lamp, of places that are eight of one thing's, whose light together is what is read (inside/light.slang):
//             each of the eight asks a part of the lamp of its own
//
// Nothing here is the place's own thing: what stands within `clear` of it shades nothing, all else does.
import palladion.gpu.push;
#include "trace.slang"

struct LightPlace {
    float3 at;     // in the space of the frame's points
    uint normal;   // octahedral, 16 bits a side (surfaces.slang)
    float clear;   // metres along the normal, towards the lamp, from where rays start
    uint whose;    // what it moves with over the shutter: 0 nothing; 1 + a draw; or kCopied | a copy, by its place in engine.copies
    uint pad0, pad1;
};
// `groups`: of 64 places, and where they are more than kPlaceRow groups in rows of so many.
struct LightPlaces { uint3 groups; uint count; uint pad[4]; LightPlace first; };
static const uint kPlaceRow = 1024u;  // merge_places.slang writes by it

struct Push {
    ShadowFrame* frame;
    LightPlaces* places;
    uint* shares;   // two words a place: 16 bits a lamp, 65535 all of its light
    uint* list;     // kListHead words: the dispatch of csMany, how many it has, and for who sizes this the room and what was asked;
                    // then for each of them place * 4 + lamp
    [MayBeNull] uint* copies;  // the product of engine.copies, where copies move
    uint room;      // places
    uint group;     // 1 + group of three lamps; zero for the independent node, which asks all
    CastScene scene, glass;
};
[[vk::push_constant]] ConstantBuffer<Push> gPlaced;
#ifdef MOVES
uint* copies() { return gPlaced.copies; }
#endif
static const uint kListHead = 8u, kAcross = 1024u;  // groups of csMany in a row
static const uint kFew = 128u, kMany = 512u;  // the widest thing that the first may all miss hides a twentieth of a sun, of half as many a twelfth

float3 normalOf(uint w) { return fromOctahedral(w, 16); }
Spot spotAt(ShadowFrame* f, LightPlace p) {
    Spot o = {};
    o.at = p.at, o.flat = o.normal = normalOf(p.normal);
    const float3 large = max(abs(p.at), abs(f->camera.origin));
    o.off = kPlaceBits * max(large.x, max(large.y, large.z));
    o.lift = o.normal * (p.clear + o.off);
    o.both = true;
#ifdef MOVES
    uint4* moves = (uint4*)(uint64_t(f) + uint64_t(f->moves));
    o.only = kMoments;
    if (p.whose >= kCopied) {
        // Copies that all rest have no table of where they are (frame.cpp, put_after).
        if (moves->z != 0u) o.mover = (copyAt(copies(), placesOf(f)->now, p.whose & ~kCopied)->word & kCopyMoves) != 0u ? p.whose : 0u;
    } else if (p.whose != 0u) {
        const uint word = ((uint*)(moves + 1u + 3u * kMoments * moves->x))[p.whose];
        if ((word >> 31) != 0u) o.only = moves->y;
        else o.mover = word;
    }
#endif
    return o;
}
// Point k of n: of a sun or a ball a spiral over its disc, of a panel a lattice over it. Both are evener than a sequence that must be even at
// every length; the moments go by a third step that lies even against either.
CastPoint pointOf(uint kind, uint k, uint n) {
    CastPoint a = {};
    const float part = (float(k) + .5) / float(n);
    if (kind == kCastSun || kind == kCastBall) {
        float2 turn;
        sincos(float(k) * 2.39996323, turn.y, turn.x);
        a.lamp = turn * sqrt(part);
    } else {
        a.lamp = float2(part, frac(float(k) * .618033989 + .5)) * 2.0 - 1.0;
    }
    a.moment = frac(float(k) * .5497004779 + .5);
    return a;
}
// One ray: the light that could come its way, and what does.
float2 asked(ShadowFrame* f, uint lamp, Spot s, uint k, uint n) {
    CastPoint a = pointOf(f->lamp[lamp].kind, k, n);
#ifdef MOVES
    if (s.only < kMoments) a.moment = (float(s.only) + .5) / float(kMoments);
#endif
    // From the side that the lamp stands on at that moment.
    const float side = sideTo(lampAt(f, lamp, a), spotThen(f, s, momentOf(a)));
    s.at += s.lift * side;
    s.lift = 0.0;
    Asked o = {};
    ask<Asks::Both, false>(gPlaced.scene, gPlaced.glass, f, lamp, s, a, o);
    return float2(o.sent, o.arrived);
}
uint shareOf(float2 v) { return v.x > 0.0 ? uint(saturate(v.y / v.x) * 65535.0 + .5) : 0u; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csPlaced(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x + 64u * kPlaceRow * id.y;
    if (i == 0u) gPlaced.list[4] = gPlaced.room, gPlaced.list[5] = gPlaced.places->count;
    if (i >= min(gPlaced.places->count, gPlaced.room)) return;
    ShadowFrame* f = gPlaced.frame;
    const Spot s = spotAt(f, (&gPlaced.places->first)[i]);
    const uint skip = gPlaced.group == 0u ? 0u : (&gPlaced.places->first)[i].pad0 >> (3u * (gPlaced.group - 1u));
    uint2 words = 0u;
    for (uint j = 0; j < f->lamps; ++j) {
        if ((skip & (1u << j)) != 0u) continue;
        float2 all = 0.0;
        bool some = false, less = false;
        for (uint k = 0; k < kFew; ++k) {
            const float2 v = asked(f, j, s, k, kFew);
            all += v;
            some = some || v.y > 0.0, less = less || v.y < v.x;
            if (some && less) break;
        }
        if (!(some && less)) {
            words[j >> 1] |= shareOf(all) << (16u * (j & 1u));
            continue;
        }
        uint at;
        InterlockedAdd(gPlaced.list[3], 1u, at);
        gPlaced.list[kListHead + at] = i << 2 | j;
        if (at % kAcross == 0u) InterlockedAdd(gPlaced.list[1], 1u);
        InterlockedMax(gPlaced.list[0], min(kAcross, at + 1u)), InterlockedMax(gPlaced.list[2], 1u);
    }
    gPlaced.shares[2u * i] = words.x, gPlaced.shares[2u * i + 1u] = words.y;
}

groupshared float2 groupPart[64];
[shader("compute")]
[numthreads(64, 1, 1)]
void csMany(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    const uint n = group.x + kAcross * group.y;
    const bool on = n < gPlaced.list[3];
    const uint word = on ? gPlaced.list[kListHead + n] : 0u, i = word >> 2, j = word & 3u;
    float2 part = 0.0;
    if (on) {
        ShadowFrame* f = gPlaced.frame;
        const Spot s = spotAt(f, (&gPlaced.places->first)[i]);
        for (uint k = 0; k < kMany / 64u; ++k) part += asked(f, j, s, thread + 64u * k, kMany);
    }
    groupPart[thread] = part;
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u || !on) return;
    float2 all = 0.0;  // in one order, or the last bits would differ
    for (uint t = 0; t < 64u; ++t) all += groupPart[t];
    InterlockedAdd(gPlaced.shares[2u * i + (j >> 1)], shareOf(all) << (16u * (j & 1u)));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csOnce(uint3 id : SV_DispatchThreadID) {
    const uint i = id.x + 64u * kPlaceRow * id.y;
    if (i == 0u) gPlaced.list[4] = gPlaced.room, gPlaced.list[5] = gPlaced.places->count;
    if (i >= min(gPlaced.places->count, gPlaced.room)) return;
    ShadowFrame* f = gPlaced.frame;
    const Spot s = spotAt(f, (&gPlaced.places->first)[i]);
    const uint k = 8u * (i % 8u) + (i / 8u * 0x9e3779b9u >> 29);  // always the same, so that what rests keeps its light
    uint2 words = 0u;
    for (uint j = 0; j < f->lamps; ++j) words[j >> 1] |= shareOf(asked(f, j, s, k, 64u)) << (16u * (j & 1u));
    gPlaced.shares[2u * i] = words.x, gPlaced.shares[2u * i + 1u] = words.y;
}
