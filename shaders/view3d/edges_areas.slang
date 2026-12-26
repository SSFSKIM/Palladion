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
float ocioTableAt(uint i) { return 0.0; }
#include "finished.slang"
#include "edges.slang"
#include "edges_plane.slang"

static const float kTie = 0.02;   // and what is nearer to each other than this share of one is in front as the raster has it
static const float kSame = 1e-5;  // nearer than this share of its depth it is in one plane, where the later drawn is in front
static const uint kFew = 4u;       // fewer places than this of what a sample sees, which has a quarter of them mostly, are no measure of it where a triangle is missing
static const uint kNone = ~0u;    // the draw of what lies behind all

// Whether a side beyond which a triangle is missing passes through the pixel.
bool endsHere(EdgePlane t, float3 here) {
    return ((t.flags & (kPlaneOpen << 1u)) != 0u && dot(t.a, here) + min(t.a.x, 0.0) + min(t.a.y, 0.0) < 0.0) ||
           ((t.flags & (kPlaneOpen << 2u)) != 0u && dot(t.b, here) + min(t.b.x, 0.0) + min(t.b.y, 0.0) < 0.0) ||
           ((t.flags & kPlaneOpen) != 0u && dot(t.c, here) + min(t.c.x, 0.0) + min(t.c.y, 0.0) < 0.0);
}

// One of a pixel's surfaces. A thread holds all of them at once, so what they take decides how many threads a card runs.
struct Slot {
    uint2 places;
    uint id, draw;  // the triangle that has most of it,
    uint way;       // which way it faces, in 20 bits; how many places it has, less one, in six; and which of the pixel's triangles it is
    float3 z;
};
static const uint kSlots = 5u;
static const uint kMany = 64u;  // triangles that touch a pixel: one with more stays as the samples have it
uint wayOf(EdgePlane t, uint most, uint which) { return octahedral(fromOctahedral(t.flat, 14), 10) | (most - 1u) << 20u | which << 26u; }
float3 facing(Slot s) { return fromOctahedral(s.way & 0xfffffu, 10); }
uint mostOf(Slot s) { return (s.way >> 20u & 63u) + 1u; }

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
// `beside`: the places where a triangle shows beside which one is missing; `ends`: whether there is one in the pixel, seen or not.
bool surfaces(int2 p, EdgePixel t, Own own, out Slot e[kSlots], out uint2 beside, out bool ends) {
    beside = 0u, ends = false;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) e[j].places = 0u, e[j].id = 0u, e[j].draw = kNone, e[j].way = 0u, e[j].z = 0.0;
    const uint many = countOf(t);
    if (many > kMany) return false;
    const uint2 at = uint2(p) & 7u;
    const float3 here = float3(float2(at), 1.0), middle = float3(float2(at) + 0.5, 1.0);
    uint used = 0u;  // the slots from this on are empty, and those before it that have no draw
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        uint2 m = covered(plane, here);
        const bool end = endsHere(plane, here);
        ends = ends || end;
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
            if (same == kSlots && e[j].draw == plane.draw && dot(facing(e[j]), way) > kKey && abs(dot(e[j].z, middle) - zm) < kReach * side) { same = j; continue; }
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
        beside = end ? beside | m : beside & ~m;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
            if (j == to) {
                e[j].places |= m;
                if (same == kSlots || most > mostOf(e[j])) e[j].id = plane.id, e[j].draw = plane.draw, e[j].z = plane.z, e[j].way = wayOf(plane, most, k);
            }
    }
    return true;
}

// Whether something is missing from the pixel's surfaces, so that they are no measure: a triangle that nobody named, whose
// places something has that lies behind it; or all of what a sample sees, so little of it is named.
bool lacks(int2 p, Own own, Slot e[kSlots], uint2 behind, uint2 beside, bool ends) {
    bool missing = false;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        uint its = 0u;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (e[j].draw == own.draw[s]) its += count2(e[j].places);
        missing = missing || (own.draw[s] != kNone && its < (ends ? kFew : 1u));
    }
    if (missing) return true;
    const float3 middle = float3(float2(uint2(p) & 7u) + 0.5, 1.0);
    float farthest = any(behind != 0u) ? -1e9 : 1e9, open = -1e9;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(e[j].places == 0u)) continue;
        const float z = dot(e[j].z, middle);
        farthest = min(farthest, z);
        if (any((beside & e[j].places) != 0u)) open = max(open, z);
    }
    return farthest < open;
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
// For one that is shaded anew (`thin`) it is who tells what of the lamps arrives there, whichever way it faces.
bool lent(int2 p, uint2 places, uint id, uint draw, float3 z, float3 way, bool thin, out int2 from, out uint whom) {
    const float2 middle = middleOf(places) - 0.5;
    const int2 corner = p & ~7;
    float best = 1e9, other = 1e9;
    int2 others = p;
    uint whose = 4u, last = 0u;
    from = p, whom = 4u;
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
                    if (its[s] != last) last = its[s], faces = thin || dot(flatOf(last), way) > kFaces;
                    same = faces;
                }
                if (same) best = far, whom = s, from = q;
                else if (ring == 1 && far < other) other = far, whose = s, others = q;
            }
        }
    }
    if (whom == 4u) whom = whose, from = others;
    return whom != 4u;
}
// Whether a surface is narrower than a pixel, or nearly, as a thing's bevel is that lies far off. A sample meets such a one at one height, or
// passes it by, and where it bends it shows another light at another height: along an edge the samples would show a dotted line. So it is
// shaded anew, at its own places (edges_shade.slang). How wide it is: across the strip of triangles that this one is of, which goes over the
// one of its two longest sides behind which the surface turns less. `at`: its middle from the tile's corner.
static const float kNarrow = 1.0;  // px
bool narrow(EdgePixel t, Slot e, float3 at) {
    const EdgePlane plane = planes()[g.triangles[t.first + (e.way >> 26u)]];
    const float all3 = dot(plane.a + plane.b + plane.c, at);
    // How much of each corner a pixel to the right and one down have more.
    const float2 to[3] = {plane.a.xy / all3, plane.b.xy / all3, plane.c.xy / all3};
    const float3 size = float3(dot(to[0], to[0]), dot(to[1], to[1]), dot(to[2], to[2])) * (kNarrow * kNarrow);
    if (max(size.x, max(size.y, size.z)) < 1.0) return false;
    const Numbered its = numbered(e.id);
    if (!hasSides(its.chunk)) return false;
    const uint3 next = beside(e.id, its).yzx;  // across the side that lies over against each corner
    const uint first = size.x >= size.y && size.x >= size.z ? 0u : size.y >= size.z ? 1u : 2u;
    const uint a = (first + 1u) % 3u, b = (first + 2u) % 3u, second = size[a] >= size[b] ? a : b;
    const float3 way = facing(e);
    const float one = next[first] == e.id ? -1.0 : dot(flatOf(next[first]), way), two = next[second] == e.id ? -1.0 : dot(flatOf(next[second]), way);
    return size[one <= two ? first : second] >= 1.0;
}

// Of one that no sample near sees either, what triangleColour (shade.slang) makes of it in the middle of its places: for a
// view that is shaded by its triangles alone, and has nothing in its air.
bool shadedThere(int2 p, uint2 places, uint id, out uint4 words) {
    words = 0u;
    if ((g.frame->shades & 1u) == 0u || id == 0u) return false;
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
// The surfaces of the group's pixels that no sample of theirs sees, or that are shaded anew, so many at a time: each thread looks for one's light. Few pixels
// have several, most have none, and by itself a thread with three would keep the others waiting.
static const uint kRound = 64u;
struct Borrows {
    Slot its;
    uint pixel;  // which of the open ones
    uint at;     // where it is in the view, 14 bits each, and which of its samples see the surface: none, but of one that is shaded anew
    uint share;  // where the surface's share is, and
    uint to;     // where its light goes, both from the shares' first
    uint anew;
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
    uint count = 0u, more = 0u, by = 0u, thin = 0u;  // `thin`: which are shaded anew
    int2 p = 0;
    EdgePixel t = {};
    if (some) {
        t = openPixels()[n];
        p = int2(t.at & 0xffffu, t.at >> 16u);
        const Own own = ownOf(p);
        uint2 beside;
        bool ends;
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
            const bool lack = lacks(p, own, e, behind, beside, ends);
            [loop] for (uint j = 0; j < (lack ? 0u : kSlots); ++j) {
                Slot its = e[0];
                [ForceUnroll] for (uint i = 1; i < kSlots; ++i) if (i == j) its = e[i];
                if (any(its.places != 0u) && its.id != 0u && narrow(t, its, float3(float2(uint2(p) & 7u) + middleOf(its.places), 1.0))) thin |= 1u << j;
            }
            // What a sample beside a narrow one's shows may be a light of both: engine.surfaces takes the two for one where their normals agree.
            const uint first = thin;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if ((first >> j & 1u) == 0u && (by >> (4u * j) & 15u) != 0u)
                [ForceUnroll] for (uint i = 0; i < kSlots; ++i) if ((first >> i & 1u) != 0u && (by >> (4u * i) & 15u) != 0u && e[i].draw == e[j].draw) thin |= 1u << j;
            [ForceUnroll] for (uint j = 0; j <= kSlots; ++j) {
                const uint2 places = j < kSlots ? e[min(j, kSlots - 1u)].places : behind;
                if (any(places != 0u)) ++count, more += (by >> (4u * j) & 15u) == 0u || (thin >> j & 1u) != 0u ? 1u : 0u;
            }
            if (lack) count = 0u, more = 0u;
            if (count == 1u && thin == 0u && (by >> (4u * (any(behind != 0u) ? kSlots : big)) & 15u) == 15u) count = 0u;  // as it is already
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
            const uint its = (thin >> j & 1u) != 0u ? 0u : by >> (4u * j) & 15u;
            const uint draw = j < kSlots ? e[min(j, kSlots - 1u)].draw + 1u : 0u;
            float depth = 0.0;
            if (g.frame->lens() && j < kSlots) depth = dot(e[min(j, kSlots - 1u)].z, float3(float2(uint2(p) & 7u) + middleOf(places), 1.0));
            shares[at + k] = shareOf(places, its, lends, draw, depth);
            if (its == 0u) borrows |= 1u << j, where |= k << (3u * j), ++lends;
            ++k;
        }
    }
    uint mine = 0u;
    if (borrows != 0u) InterlockedAdd(groupBorrowed, countbits(borrows), mine);
    GroupMemoryBarrierWithGroupSync();
    const uint borrowed = groupBorrowed;
    [loop] for (uint round = 0u; round < borrowed; round += kRound) {
        uint k = 0u;
        for (uint left = borrows; left != 0u; left &= left - 1u, ++k) {
            const uint to = mine + k - round, of = firstbitlow(left);
            if (to >= kRound) continue;
            Slot its = {behind, 0u, kNone, 0u, 0.0};
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == of) its = e[j];
            groupBorrows[to] = {its, n, uint(p.x) | uint(p.y) << 14u | (by >> (4u * of) & 15u) << 28u, at + (where >> (3u * of) & 7u), at + count + k, thin >> of & 1u};
        }
        GroupMemoryBarrierWithGroupSync();
        if (round + lane < borrowed) {
            const Borrows b = groupBorrows[lane];
            const int2 q = int2(b.at & 0x3fffu, b.at >> 14u & 0x3fffu);
            const uint own = b.at >> 28u;
            int2 from = q;
            uint whom = firstbitlow(own | 16u) & 3u;
            uint4 words = 0u;
            bool known = own != 0u || lent(q, b.its.places, b.its.id, b.its.draw, b.its.z, facing(b.its), b.anew != 0u, from, whom);
            if (known) words = storedWords(from, whom);
            else whom = 0u, from = q, known = shadedThere(q, b.its.places, b.its.id, words);
            if (known) *(uint4*)(shares + b.to) = words;
            else shares[b.share].places = 0u;  // nobody knows its light: the others have its places
            if (known && b.anew != 0u && b.pixel < kEdgeAnewPixels) {
                const uint2 off = uint2(from - q + 2);
                anewOf(g.open)[listed(g.open, 1u, 64u)] = { b.pixel | off.x << 24u | off.y << 27u | whom << 30u, b.share, b.to, b.its.id };  // it has room for as many as there are shares
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
