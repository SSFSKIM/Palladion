// How much of a pixel each surface has, as shares of the 64 places that curves use too (coverage2d's sample_layout.h), and of
// whom it has its light.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#define VIEW_CARDS  // whose numbers a view has too
#include "shade.slang"
uint shownLook() { return 1u; }
float exposureOfLook() { return 1.0; }
float peakOfLook() { return 1.0; }
float ocioTableAt(uint i) { return 0.0; }
#include "finished.slang"
#include "edges.slang"
#include "edges_plane.slang"

static const float kTie = 0.02;   // and what is nearer to each other than this share of one is in front as the raster has it
static const float kSame = 1e-5;  // nearer than this share of its depth it is in one plane, where the later drawn is in front
static const uint kFew = 4u;       // fewer places than this of what a sample sees, which has a quarter of them mostly, are no measure of it where a triangle is missing
static const uint kNone = ~0u;    // the draw of what lies behind all

// At which places a x + b y + c is not below zero, with x and y from the pixel's corner.
uint2 halfPlane(float a, float b, float c) {
    const float size = sqrt(a * a + b * b), d = (c + 0.5 * (a + b)) / size;
    if (d >= 0.7072) return ~0u;
    if (!(d > -0.7072)) return 0u;
    const float u = b / (abs(a) + abs(b));  // a square's way round
    const float turn = a >= 0.0 ? 1.0 + u : 3.0 - u;
    return g.frame->half[(uint(turn * 128.0 + 0.5) & 511u) * 128u + min(uint((d + 0.7072) * (128.0 / 1.4144)), 127u)];
}
uint2 covered(EdgePlane t, float3 here) {
    const float a = dot(t.a, here), b = dot(t.b, here), c = dot(t.c, here);
    uint2 m = ~0u;
    if (a + min(t.a.x, 0.0) + min(t.a.y, 0.0) < 0.0) m &= halfPlane(t.a.x, t.a.y, a);
    if (b + min(t.b.x, 0.0) + min(t.b.y, 0.0) < 0.0) m &= halfPlane(t.b.x, t.b.y, b);
    if (c + min(t.c.x, 0.0) + min(t.c.y, 0.0) < 0.0) m &= halfPlane(t.c.x, t.c.y, c);
    return m;
}
// Of the sides beyond which a triangle is missing, or that are its mesh's end, those that pass through the pixel, as EdgePlane::flags has them.
uint endsHere(EdgePlane t, float3 here) {
    uint sides = 0u;
    if ((t.flags & (kPlaneOpen | kPlaneLast) * 7u) == 0u) return 0u;
    if (dot(t.a, here) + min(t.a.x, 0.0) + min(t.a.y, 0.0) < 0.0) sides |= 2u;
    if (dot(t.b, here) + min(t.b.x, 0.0) + min(t.b.y, 0.0) < 0.0) sides |= 4u;
    if (dot(t.c, here) + min(t.c.x, 0.0) + min(t.c.y, 0.0) < 0.0) sides |= 1u;
    return t.flags & (kPlaneOpen | kPlaneLast) * sides;
}

// One of a pixel's surfaces. A thread holds all of them at once, so what they take decides how many threads a card runs.
struct Slot {
    uint2 places;
    uint id, draw;  // the triangle that has most of it,
    uint way;       // which way it faces, in 24 bits, and how many places it has, less one
    float3 z;
};
static const uint kSlots = 5u;
uint wayOf(EdgePlane t, uint most) { return octahedral(fromOctahedral(t.flat, 14), 12) | (most - 1u) << 24u; }
uint mostOf(Slot s) { return (s.way >> 24u) + 1u; }
static const uint kMany = 64u;  // triangles that touch a pixel: one with more stays as the samples have it

// What the pixel's own samples see: the draw, kNone for nothing opaque.
struct Own { uint draw[4]; };
Own ownOf(int2 p) {
    uint id[4];
    Own o;
    seenAt(p, id);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) o.draw[s] = id[s] == 0u ? kNone : s != 0u && id[s] == id[s - 1u] ? o.draw[s - 1u] : drawOf(g.shaded, id[s]);
    return o;
}
// Which of two surfaces the pixel's samples show in the places that have both: 1 the first, 2 the second.
uint shown(Own own, uint first, uint second, uint2 both) {
    uint out = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if (has2(both, sampleAt(s))) out |= own.draw[s] == first ? 1u : own.draw[s] == second ? 2u : 0u;
    return out;
}

// The pixel's surfaces; false for a pixel that is left as it is. Where there are more of them than have room, one more is
// taken for the same as another of its draw, or as the least.
// `beside`: the places of triangles beside which one is missing, or that are their mesh's last; `ends`: endsHere's of all, seen or not.
bool surfaces(int2 p, EdgePixel t, Own own, out Slot e[kSlots], out uint2 beside, out uint ends) {
    beside = 0u, ends = 0u;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) e[j].places = 0u, e[j].id = 0u, e[j].draw = kNone, e[j].way = 0u, e[j].z = 0.0;
    const uint many = countOf(t);
    if (many > kMany) return false;
    const uint2 at = uint2(p) & 7u;
    const float3 here = float3(float2(at), 1.0), middle = float3(float2(at) + 0.5, 1.0);
    uint used = 0u;  // the slots from this on are empty, and those before it that have no draw
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        uint2 m = covered(plane, here);
        const uint end = endsHere(plane, here);
        ends |= end;
        if (end >= kPlaneLast && any(m != 0u)) ends += 256u;
        if (all(m == 0u)) continue;
        const float3 way = fromOctahedral(plane.flat, 14);
        const float zm = dot(plane.z, middle), side = sideOf(zm);
        const uint most = count2(m);
        uint same = kSlots, free = used;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            if (j >= used || e[j].draw == kNone) {
                free = min(free, j);
                continue;
            }
            if (same == kSlots && e[j].draw == plane.draw && dot(fromOctahedral(e[j].way & 0xffffffu, 12), way) > kKey && abs(dot(e[j].z, middle) - zm) < kReach * side) { same = j; continue; }
            const uint2 both = e[j].places & m;
            if (all(both == 0u)) continue;
            const float3 d = plane.z - e[j].z;
            const float d0 = dot(d, here), low = d0 + min(d.x, 0.0) + min(d.y, 0.0), high = d0 + max(d.x, 0.0) + max(d.y, 0.0);
            uint2 nearer;
            uint by = 0u;
            if (max(abs(low), abs(high)) < kTie * side && e[j].draw != plane.draw) by = shown(own, plane.draw, e[j].draw, both);
            if (by == 1u || by == 2u) nearer = by == 1u ? ~0u : 0u;
            else if (max(abs(low), abs(high)) < kSame * zm) nearer = plane.id > e[j].id ? ~0u : 0u;
            else if (low > 0.0) nearer = ~0u;
            else if (high < 0.0) nearer = 0u;
            else {
                const bool later = plane.id > e[j].id;  // so that the two are told apart alike whichever came first
                nearer = halfPlane(later ? d.x : -d.x, later ? d.y : -d.y, later ? d0 : -d0) ^ (later ? 0u : ~0u);
            }
            m &= ~(both & ~nearer), e[j].places &= ~(both & nearer);
            if (all(e[j].places == 0u)) free = min(free, j), e[j].draw = kNone;
        }
        if (all(m == 0u)) continue;
        uint to = same != kSlots ? same : free;
        if (to == kSlots) {
            uint least = ~0u;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                const uint its = count2(e[j].places) + (e[j].draw == plane.draw ? 0u : 64u);
                if (its < least) least = its, to = j;
            }
            same = to;
        }
        used = max(used, to + 1u);
        beside = end != 0u ? beside | m : beside & ~m;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
            if (j == to) {
                e[j].places |= m;
                if (same == kSlots || most > mostOf(e[j])) e[j].id = plane.id, e[j].draw = plane.draw, e[j].z = plane.z, e[j].way = wayOf(plane, most);
            }
    }
    return true;
}

// Whether something is missing from the pixel's surfaces, so that they are no measure: a triangle that nobody named, whose
// places something has that lies behind it; or most of what the samples see, so little of it is named. A mesh's end is mostly a thing's, with
// what is behind it beside it. But a thing may be made of many pieces, some of which no sample sees: then the samples see far more of it than
// is named.
static const uint kMore = 14u;
static const uint kPieces = 3u;  // so many last triangles in one pixel are pieces of a thing, and not its end
bool lacks(int2 p, Own own, Slot e[kSlots], uint by, uint2 behind, uint2 beside, uint ends) {
    bool missing = false;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        uint its = 0u;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (e[j].draw == own.draw[s]) its += count2(e[j].places);
        missing = missing || (own.draw[s] != kNone && its < ((ends & kPlaneOpen * 7u) != 0u ? kFew : 1u));
    }
    if (missing) return true;
    if (ends == 0u) return false;
    const float3 middle = float3(float2(uint2(p) & 7u) + 0.5, 1.0);
    float farthest = any(behind != 0u) ? -1e9 : 1e9, open = -1e9, last = 1e9;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(e[j].places == 0u)) continue;
        const float z = dot(e[j].z, middle);
        farthest = min(farthest, z);
        if (any((beside & e[j].places) != 0u)) open = max(open, z), last = min(last, z);
    }
    if ((ends & kPlaneOpen * 7u) != 0u) return farthest < open;
    if ((ends >> 8u) < kPieces || !(farthest < last)) return false;
    uint near = 0u, seen = 0u;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(e[j].places == 0u) || dot(e[j].z, middle) < last) continue;
        near += count2(e[j].places);
        seen |= by >> (4u * j) & 15u;
    }
    return 16u * countbits(seen) >= near + kMore;
}

// Of a surface that no sample of the pixel sees, the light of the nearest sample round it that does: one of the same draw, on
// the surface's plane, that faces the same way. A narrow bevel lies as near to the face beside it as to itself, but to the
// light it is another surface: where it is seen a few pixels on it has its light from there, and only where it is seen nowhere
// near from the face beside it.
static const float kLeans = 0.2;  // off that plane by at most this share of the way there: a side of the thing that leans away is another surface
static const float kFaces = 0.95;
static const int kFar = 2;        // pixels: hub_gear's bevels gain 1.5% more with twice this, and nothing else does
// The normal of a triangle's own plane, as EdgePlane::flat.
float3 flatOf(uint id) {
    const Numbered n = numbered(id);
    if (!hasSides(n.chunk)) return 0.0;
    float3 p[3];
    positionsOf(n, p);
    const float3 flat = placeOf(n.chunk).normal(cross(p[1] - p[0], p[2] - p[0]));
    return flat / max(length(flat), 1e-30);
}
bool lent(int2 p, uint2 places, uint id, uint draw, float3 z, float3 way, out uint4 words) {
    words = 0u;
    const float2 middle = middleOf(places) - 0.5;
    const int2 corner = p & ~7;
    float best = 1e9, other = 1e9;
    int2 from = 0, others = 0;
    uint whom = 4u, whose = 4u, last = 0u;
    bool faces = false;
    for (int ring = 1; ring <= kFar && whom == 4u; ++ring) {
        if (ring > 1 && draw == kNone) break;
        for (int k = 0; k < 8 * ring; ++k) {
            const int side = k / (2 * ring), along = k % (2 * ring) - ring;
            const int2 q = p + (side == 0 ? int2(along, -ring) : side == 1 ? int2(ring, along) : side == 2 ? int2(-along, ring) : int2(-ring, -along));
            if (!has(q)) continue;
            uint its[4];
            seenAt(q, its);
            [ForceUnroll] for (uint s = 0; s < 4; ++s) {
                const float2 at = float2(q - p) + kEdgeSamples[s] - 0.5;
                const float far = distance(at, middle);
                if (far >= best || (its[s] == 0u) != (draw == kNone)) continue;
                bool same = true;
                if (its[s] != 0u && its[s] != id) {
                    if (its[s] == last && !faces && (ring > 1 || far >= other)) continue;
                    const float there = loadMS(g.depth, q, int(s));
                    if (abs(dot(z, float3(float2(p - corner) + 0.5 + at, 1.0)) - there) > kLeans * far * sideOf(there) || drawOf(g.shaded, its[s]) != draw) continue;
                    if (its[s] != last) last = its[s], faces = dot(flatOf(last), way) > kFaces;
                    same = faces;
                }
                if (same) best = far, whom = s, from = q;
                else if (ring == 1 && far < other) other = far, whose = s, others = q;
            }
        }
    }
    if (whom == 4u) whom = whose, from = others;
    if (whom == 4u) return false;
    words = storedWords(from, whom);
    return true;
}

// Of one that no sample near sees either, what triangleColour (shade.slang) makes of it in the middle of its places: for a
// view that is shaded by its triangles alone, and has nothing in its air.
bool shadedThere(int2 p, uint2 places, uint id, out uint4 words) {
    words = 0u;
    if (g.frame->shades == 0u || id == 0u) return false;
    const Chunk chunk = chunkOf(g.shaded, id);
    if (hasImages(chunk.looks)) return false;
    Look d = lookOf(chunk);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(id, chunk, place);
    d.meta.y = place.mirrored ? 1u : 0u;
    float3 w = max(t.shares(float2(p) + middleOf(places), pictureSize()), 0.0);
    w /= max(w.x + w.y + w.z, 1e-30);
    const float3 at = t.point(w);
    d.base.rgb = surfaceColour(d, d.meta.w == 0u ? 0.0 : dot(d.base.rgb, at) + d.params.y);
    if ((chunk.looks & kFlagDisplay) != 0u) {
        words = uint4(packHalf2(d.base.r, d.base.g), packHalf2(d.base.b, 0.0), 0u, 0u);
        return true;
    }
    holdMaterial(d);
    const float3 l = sceneRadiance<kLightsDynamic>(d, place.point(at), place.normal(t.normal(w)), t.front);
    words = uint4(0u, packHalf2(0.0, 1.0), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
    return true;
}

// Which of the pixel's samples see a surface: those of its draw at whose own places it lies, or that are of no other.
uint seenBy(Own own, uint draw, uint2 places, uint others) {
    uint by = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) by |= (own.draw[s] == draw && (others == 0u || has2(places, sampleAt(s))) ? 1u : 0u) << s;
    return by;
}

// Which of the pixel's samples see each of its surfaces, four bits each; what lies behind all is the last.
uint seen(Own own, Slot e[kSlots], uint2 behind) {
    uint by = 0u;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(e[j].places == 0u)) continue;
        uint others = 0u;
        [ForceUnroll] for (uint i = 0; i < kSlots; ++i) others += i != j && e[i].draw == e[j].draw && any(e[i].places != 0u) ? 1u : 0u;
        by |= seenBy(own, e[j].draw, e[j].places, others) << (4u * j);
    }
    return any(behind != 0u) ? by | seenBy(own, kNone, behind, 0u) << (4u * kSlots) : by;
}

// How many shares a group's pixels have, and where they lie: one addition for all of them.
groupshared uint groupShares;
groupshared uint groupFirst;
// The surfaces of the group's pixels that no sample of theirs sees, so many at a time: each thread looks for one's light. Few pixels
// have several, most have none, and by itself a thread with three would keep the others waiting.
static const uint kRound = 64u;
struct Borrows {
    uint2 places;
    uint id, draw, way;
    float3 z;
    uint at;     // the pixel's
    uint share;  // where the surface's share is, and
    uint to;     // where its light goes, both from the shares' first
};
groupshared Borrows groupBorrows[kRound];
groupshared uint groupBorrowed;

[shader("compute")]
[numthreads(64, 1, 1)]
void csAreas(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) groupShares = 0u, groupBorrowed = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    const bool some = n < min(g.pixels->count, g.frame->pixels);
    Slot e[kSlots];
    uint2 behind = 0u;
    uint count = 0u, more = 0u, by = 0u;
    int2 p = 0;
    if (some) {
        const EdgePixel t = openPixels()[n];
        p = int2(t.at & 0xffffu, t.at >> 16u);
        const Own own = ownOf(p);
        uint2 beside;
        uint ends;
        if (surfaces(p, t, own, e, beside, ends)) {
            // What none covers is the background's, if a sample round the pixel sees that; else a crack, and the largest's.
            uint2 none = ~0u;
            uint big = 0u, best = 0u;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                none &= ~e[j].places;
                const uint has = count2(e[j].places);
                if (has > best) best = has, big = j;
            }
            if ((t.count & kEdgeSky) != 0u) behind = none;
            else [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == big) e[j].places |= none;
            by = seen(own, e, behind);
            const bool lack = lacks(p, own, e, by, behind, beside, ends);
            [ForceUnroll] for (uint j = 0; j <= kSlots; ++j) {
                const uint2 places = j < kSlots ? e[min(j, kSlots - 1u)].places : behind;
                if (any(places != 0u)) ++count, more += (by >> (4u * j) & 15u) == 0u ? 1u : 0u;
            }
            if (lack) count = 0u, more = 0u;
            if (count == 1u && (by >> (4u * (any(behind != 0u) ? kSlots : big)) & 15u) == 15u) count = 0u;  // as it is already
        }
    }
    uint before = 0u;
    if (count != 0u) InterlockedAdd(groupShares, count + more, before);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) {
        uint first = 0u;
        if (groupShares != 0u) InterlockedAdd(g.parts->shares, groupShares, first);
        groupFirst = first;
    }
    GroupMemoryBarrierWithGroupSync();
    const bool fits = groupFirst + groupShares <= g.frame->shares;  // or the frame is drawn again
    const uint at = groupFirst + before;
    if (some) partsOf(g.parts)[n] = fits && count != 0u ? at | count << 28u : 0u;
    if (!fits) return;
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels);
    uint borrows = 0u, where = 0u;  // which borrow, and three bits of where each one's share is
    if (count != 0u) {
        uint k = 0u, lends = 0u;
        [ForceUnroll] for (uint j = 0; j <= kSlots; ++j) {
            const uint2 places = j < kSlots ? e[min(j, kSlots - 1u)].places : behind;
            if (all(places == 0u)) continue;
            const uint its = by >> (4u * j) & 15u;
            shares[at + k] = {places, its, lends};
            if (its == 0u) borrows |= 1u << j, where |= k << (3u * j), ++lends;
            ++k;
        }
    }
    uint mine = 0u;
    if (borrows != 0u) InterlockedAdd(groupBorrowed, countbits(borrows), mine);
    GroupMemoryBarrierWithGroupSync();
    const uint borrowed = groupBorrowed;
    [loop] for (uint round = 0u; round < borrowed; round += kRound) {
        uint n = 0u;
        for (uint left = borrows; left != 0u; left &= left - 1u, ++n) {
            const uint to = mine + n - round, of = firstbitlow(left);
            if (to >= kRound) continue;
            Slot its = {behind, 0u, kNone, 0u, 0.0};
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == of) its = e[j];
            groupBorrows[to] = {its.places, its.id, its.draw, its.way, its.z, uint(p.x) | uint(p.y) << 16u, at + (where >> (3u * of) & 7u), at + count + n};
        }
        GroupMemoryBarrierWithGroupSync();
        if (round + lane < borrowed) {
            const Borrows b = groupBorrows[lane];
            const int2 q = int2(b.at & 0xffffu, b.at >> 16u);
            uint4 words;
            if (lent(q, b.places, b.id, b.draw, b.z, fromOctahedral(b.way & 0xffffffu, 12), words) || shadedThere(q, b.places, b.id, words)) *(uint4*)(shares + b.to) = words;
            else shares[b.share].places = 0u;  // nobody knows its light: the others have its places
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
