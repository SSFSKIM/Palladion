// How much of up to three lamps arrives at places that are no pixel's: the light of a brush mark as a whole, at the mark's own
// place (shadows.h, engine.placed_light). Every place asks the same points of a lamp at the same moments. So two marks beside each
// other tell no grain apart, a mark at rest keeps its light from frame to frame, and one that a shadow's edge passes goes over in
// steps of one point. A place may stand for a piece of a plane (LightPlace::sides): its rays then start all over that, the same way at each.
//
//   csPlaced  few rays a place and lamp. Where they agree that is the answer; the others are listed
//   csMany    those of the list again, by many
//
// Nothing here is the place's own thing: what stands within `clear` of it shades nothing, all else does.
import palladion.gpu.push;
#include "trace.slang"
#include "light_place.slang"

struct Push {
    ShadowFrame* frame;
    LightPlaces* places;
    uint* shares;   // two words a place: 16 bits a lamp, 65535 all of its light
    uint* list;     // kListHead words: the dispatch of csMany, how many it has, and for who sizes this the room and what was asked;
                    // then for each of them place * 4 + lamp
    [MayBeNull] uint* copies;  // the product of engine.copies, where copies move
    uint room;      // places
    uint group;     // 1 + group of three lamps; zero for the independent node, which asks all
    uint from, pad; // of a part of a pass, where a device holds a dispatch to some milliseconds: its first group
    CastScene scene, glass;
};
[[vk::push_constant]] ConstantBuffer<Push> gPlaced;
#ifdef MOVES
uint* copies() { return gPlaced.copies; }
#endif
static const uint kListHead = 8u, kAcross = 1024u;  // groups of csMany in a row
// The first group of this dispatch: a Mac's are parts of a pass (rays/parts.h), in one row; all others are the whole of it.
uint firstGroup() {
    __target_switch {
    case metal: return gPlaced.from;
    default: return 0u;
    }
}
static const uint kFew = 128u, kMany = 512u;  // the widest thing that the first may all miss hides a twentieth of a sun, of half as many a twelfth

uint fewRays() { return gPlaced.places->rays != 0u ? gPlaced.places->rays & 0xffffu : kFew; }
uint manyRays() { return gPlaced.places->rays != 0u ? gPlaced.places->rays >> 16 : kMany; }
// One of a sheet whose light is the same all along stands for all of the moments, that of another for one of them.
uint moreRays(LightPlace p) { return p.whose >= kSheetPlace && sheetMoment(p.whose) == kAllMoments ? 4u : 1u; }
float3 normalOf(uint w) { return fromOctahedral(w, 16); }
Spot spotAt(ShadowFrame* f, LightPlace p) {
    Spot o = {};
    o.at = p.at, o.flat = o.normal = normalOf(p.normal);
    const float3 large = max(abs(p.at), abs(f->camera.origin));
    o.off = kPlaceBits * max(large.x, max(large.y, large.z));
    const bool wide = gPlaced.group == 0u && any(p.sides != 0u);
    o.lift = o.normal * ((wide ? 0.0 : asfloat(p.clear)) + o.off);
    o.both = true;
    if (wide) unpackSides(o.normal, p.sides, o.across, o.down);
#ifdef MOVES
    uint4* moves = (uint4*)(uint64_t(f) + uint64_t(f->moves));
    o.only = kMoments;
    if (p.whose >= kSheetPlace) {  // placeMoment
    } else if (p.whose >= kCopied) {
        // Copies that all rest have no table of where they are (frame.cpp, put_after).
        const uint word = moves->z != 0u ? copyAt(copies(), placesOf(f)->now, p.whose & ~kCopied)->word : 0u;
        if ((word & kCopyBends) != 0u) o.only = moves->y;
        else o.mover = (word & kCopyMoves) != 0u ? p.whose : 0u;
    } else if (p.whose != 0u) {
        const uint word = ((uint*)(moves + 1u + 3u * kMoments * moves->x))[p.whose];
        if ((word >> 31) != 0u) o.only = moves->y;
        else o.mover = word;
    }
#endif
    return o;
}
// The one moment that all of a place's rays are of, or kMoments.
uint placeMoment(LightPlace p) { return p.whose >= kSheetPlace ? min(sheetMoment(p.whose), kMoments) : kMoments; }
// Point k of n: of a sun or a ball a spiral over its disc, of a panel a lattice over it. Both are evener than a sequence that must be even at
// every length; the moments go by a third step that lies even against either.
// Of a place that is asked at one moment the eight moments' points lie between each other's, so that all of them together are as good as
// so many more: `among` is where the moment's lie between one and the next, and `by` how far they are moved the other way.
CastPoint pointOf(uint kind, uint k, uint n, float among = .5, float by = 0.0) {
    CastPoint a = {};
    const float part = (float(k) + among) / float(n);
    if (kind == kCastSun || kind == kCastBall) {
        float2 turn;
        sincos(float(k) * 2.39996323 + by * 6.28318531, turn.y, turn.x);
        a.lamp = turn * sqrt(part);
    } else {
        a.lamp = float2(part, frac(float(k) * .618033989 + .5 + by)) * 2.0 - 1.0;
    }
    a.moment = frac(float(k) * .5497004779 + .5);
    return a;
}
// Where ray k of n starts between a place's two sides, -.5 to .5 of each: a lattice that leaves no strip along either side empty that is
// wider than 1/n of it. Along other ways every lattice leaves wider ones, as much as 1/sqrt(n), so `turn`, any number of the place's
// own, mirrors it, swaps its sides and moves it: what one place's rays all miss a neighbour's meet. ~0: as it is.
float2 startOf(uint k, uint n, uint turn) {
    float2 at = (float2(uint2(k * 5u, k * 19u) % n) + .5) / float(n);
    if (turn == ~0u) return at - .5;
    const uint word = turn * 0x9e3779b1u;
    if ((word >> 31) != 0u) at = at.yx;
    if ((word >> 30 & 1u) != 0u) at.x = 1.0 - at.x;
    return frac(at + float2(word >> 20 & 1023u, word >> 10 & 1023u) / 1024.0) - .5;
}
// One ray: the light that could come its way, and what does; and how wide the edge is of what it met, or 0.
float3 asked(ShadowFrame* f, uint lamp, Spot s, uint moment, uint k, uint n, uint turn = ~0u) {
    float among = .5, by = 0.0;
    if (moment < kMoments) among = (float(reversebits(moment) >> 29) + .5) / float(kMoments), by = float(moment) * .381966011;
    CastPoint a = pointOf(f->lamp[lamp].kind, k, n, among, by);
#ifdef MOVES
    if (s.only < kMoments) a.moment = (float(s.only) + .5) / float(kMoments);
#endif
    if (moment < kMoments) a.moment = (float(moment) + .5) / float(kMoments);
    const float2 start = startOf(k, n, turn);
    s.at += s.across * start.x + s.down * start.y;
    s.across = s.down = 0.0;
    // From the side that the lamp stands on at that moment.
    const float side = sideTo(lampAt(f, lamp, a), spotThen(f, s, momentOf(a)));
    s.at += s.lift * side;
    s.lift = 0.0;
    Asked o = {};
    ask<Asks::Both, true>(gPlaced.scene, gPlaced.glass, f, lamp, s, a, o);
    return float3(o.sent, o.arrived, o.width);
}
uint shareOf(float2 v) { return v.x > 0.0 ? uint(saturate(v.y / v.x) * 65535.0 + .5) : 0u; }

[shader("compute")]
[numthreads(64, 1, 1)]
void csPlaced(uint3 id : SV_DispatchThreadID) {
    const uint i = 64u * firstGroup() + id.x + 64u * kPlaceRow * id.y;
    if (i == 0u) gPlaced.list[4] = gPlaced.room, gPlaced.list[5] = gPlaced.places->count;
    if (i >= min(min(gPlaced.places->count, gPlaced.places->room), gPlaced.room)) return;
    ShadowFrame* f = gPlaced.frame;
    const LightPlace place = placeList(gPlaced.places)[i];
    if (place.whose == kNoPlace) {
        gPlaced.shares[2u * i] = gPlaced.shares[2u * i + 1u] = 0u;
        return;
    }
    const Spot s = spotAt(f, place);
    const uint few = fewRays() * moreRays(place);
    const float longer = sqrt(max(dot(s.across, s.across), dot(s.down, s.down)));
    const uint skip = gPlaced.group == 0u ? 0u : place.sides.x >> (3u * (gPlaced.group - 1u));
    uint2 words = 0u;
    for (uint j = 0; j < f->lamps; ++j) {
        if ((skip & (1u << j)) != 0u) continue;
        float2 all = 0.0;
        bool some = false, less = false;
        float narrow = 1e30;
        for (uint k = 0; k < few; ++k) {
            const float3 v = asked(f, j, s, placeMoment(place), k, few, place.clear);
            all += v.xy;
            if (v.z > 0.0) narrow = min(narrow, v.z);
            some = some || v.y > 0.0, less = less || v.y < v.x;
            if (some && less) break;
        }
        if (!(some && less)) {
            words[j >> 1] |= shareOf(all) << (16u * (j & 1u));
            continue;
        }
        if (longer > 0.0 && narrow < 1e30) words.y |= edgeCode(narrow, longer) << (16u + 5u * j);  // which csMany's own rays may miss
        uint at;
        InterlockedAdd(gPlaced.list[3], 1u, at);
        gPlaced.list[kListHead + at] = i << 2 | j;
        if (at % kAcross == 0u) InterlockedAdd(gPlaced.list[1], 1u);
        InterlockedMax(gPlaced.list[0], min(kAcross, at + 1u)), InterlockedMax(gPlaced.list[2], 1u);
    }
    gPlaced.shares[2u * i] = words.x, gPlaced.shares[2u * i + 1u] = words.y;
}

static const uint kTogether = 32u;  // rays of a place at once; `many` is so many times some
groupshared float2 groupPart[kTogether];
groupshared float groupNarrow[kTogether];
[shader("compute")]
[numthreads(kTogether, 1, 1)]
void csMany(uint3 group : SV_GroupID, uint thread : SV_GroupIndex) {
    const uint n = firstGroup() + group.x + kAcross * group.y;
    const bool on = n < gPlaced.list[3];
    const uint word = on ? gPlaced.list[kListHead + n] : 0u, i = word >> 2, j = word & 3u;
    float2 part = 0.0;
    float narrow = 1e30, side = 0.0;
    if (on) {
        ShadowFrame* f = gPlaced.frame;
        const LightPlace place = placeList(gPlaced.places)[i];
        const Spot s = spotAt(f, place);
        side = sqrt(max(dot(s.across, s.across), dot(s.down, s.down)));
        const uint many = manyRays() * moreRays(place), moment = placeMoment(place);
        for (uint k = 0; k < many / kTogether; ++k) {
            const float3 v = asked(f, j, s, moment, thread + kTogether * k, many, moment < kMoments ? place.clear : ~0u);
            part += v.xy;
            if (v.z > 0.0) narrow = min(narrow, v.z);
        }
    }
    groupPart[thread] = part, groupNarrow[thread] = narrow;
    GroupMemoryBarrierWithGroupSync();
    if (thread != 0u || !on) return;
    float2 all = 0.0;  // in one order, or the last bits would differ
    for (uint t = 0; t < kTogether; ++t) all += groupPart[t], narrow = min(narrow, groupNarrow[t]);
    InterlockedAdd(gPlaced.shares[2u * i + (j >> 1)], shareOf(all) << (16u * (j & 1u)));
    if (side > 0.0 && narrow < 1e30) {
        uint had;  // others of its lamps may be adding theirs
        InterlockedAdd(gPlaced.shares[2u * i + 1u], 0u, had);
        const uint shift = 16u + 5u * j, met = edgeOfPlace(had, j), code = edgeCode(narrow, side);
        if (met == 0u || code < met) InterlockedAdd(gPlaced.shares[2u * i + 1u], (code - met) << shift);  // the other lamps' bits stay
    }
}
