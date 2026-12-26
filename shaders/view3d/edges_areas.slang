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
static const uint kMany = 64u;     // a pixel with more triangles than this stays as the samples have it
static const uint kFew = 4u;       // fewer places than this of what a sample sees, which has a quarter of them mostly, are no measure of it where a triangle is missing
static const uint kNone = ~0u;    // the draw of what lies behind all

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
    uint way;       // which way it faces, in 20 bits; how many places it has, less one, in six; and which of the pixel's triangles it is
    float3 z;
};
static const uint kSlots = 5u;
uint wayOf(uint flat, uint most, uint which) { return octahedral(fromOctahedral(flat, 14), 10) | (most - 1u) << 20u | which << 26u; }
float3 facing(uint way) { return fromOctahedral(way & 0xfffffu, 10); }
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

// What a triangle has of a pixel, by itself.
struct Piece {
    uint2 places;
    uint id, draw, flat;  // EdgePlane's
    uint ends;            // endsHere's
    uint which;           // of the pixel's triangles
    float3 z;
};
// A pixel's surfaces, from its triangles one after another.
struct Laid {
    Slot e[kSlots];
    uint used;      // the slots from this on are empty, and those before it that have no draw
    uint2 beside;   // the places of triangles beside which one is missing, or that are their mesh's last
    uint ends;      // endsHere's of all, seen or not, and how many are a mesh's last by 256
};
Laid nothingLaid() {
    Laid a;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) a.e[j].places = 0u, a.e[j].id = 0u, a.e[j].draw = kNone, a.e[j].way = 0u, a.e[j].z = 0.0;
    a.used = 0u, a.beside = 0u, a.ends = 0u;
    return a;
}
// Lays one more triangle to them. Where there are more surfaces than have room, one more is taken for the same as another of its draw, or as
// the least.
void add(inout Laid a, Piece t, uint2 at, Own own) {
    uint2 m = t.places;
    a.ends |= t.ends;
    if (all(m == 0u)) return;
    if (t.ends >= kPlaneLast) a.ends += 256u;
    const float3 here = float3(float2(at), 1.0), middle = float3(float2(at) + 0.5, 1.0), way = fromOctahedral(t.flat, 14);
    const float zm = dot(t.z, middle), side = sideOf(zm);
    const uint most = count2(m);
    uint same = kSlots, free = a.used;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (j >= a.used || a.e[j].draw == kNone) {
            free = min(free, j);
            continue;
        }
        if (same == kSlots && a.e[j].draw == t.draw && dot(facing(a.e[j].way), way) > kKey && abs(dot(a.e[j].z, middle) - zm) < kReach * side) { same = j; continue; }
        const uint2 both = a.e[j].places & m;
        if (all(both == 0u)) continue;
        const float3 d = t.z - a.e[j].z;
        const float d0 = dot(d, here), low = d0 + min(d.x, 0.0) + min(d.y, 0.0), high = d0 + max(d.x, 0.0) + max(d.y, 0.0);
        uint2 nearer;
        uint by = 0u;
        if (max(abs(low), abs(high)) < kTie * side && a.e[j].draw != t.draw) by = shown(own, t.draw, a.e[j].draw, both);
        if (by == 1u || by == 2u) nearer = by == 1u ? ~0u : 0u;
        else if (max(abs(low), abs(high)) < kSame * zm) nearer = t.id > a.e[j].id ? ~0u : 0u;
        else if (low > 0.0) nearer = ~0u;
        else if (high < 0.0) nearer = 0u;
        else {
            const bool later = t.id > a.e[j].id;  // so that the two are told apart alike whichever came first
            nearer = halfPlane(later ? d.x : -d.x, later ? d.y : -d.y, later ? d0 : -d0) ^ (later ? 0u : ~0u);
        }
        m &= ~(both & ~nearer), a.e[j].places &= ~(both & nearer);
        if (all(a.e[j].places == 0u)) free = min(free, j), a.e[j].draw = kNone;
    }
    if (all(m == 0u)) return;
    uint to = same != kSlots ? same : free;
    if (to == kSlots) {
        uint least = ~0u;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            const uint its = count2(a.e[j].places) + (a.e[j].draw == t.draw ? 0u : 64u);
            if (its < least) least = its, to = j;
        }
        same = to;
    }
    a.used = max(a.used, to + 1u);
    a.beside = t.ends != 0u ? a.beside | m : a.beside & ~m;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
        if (j == to) {
            a.e[j].places |= m;
            if (same == kSlots || most > mostOf(a.e[j])) a.e[j].id = t.id, a.e[j].draw = t.draw, a.e[j].z = t.z, a.e[j].way = wayOf(t.flat, most, t.which);
        }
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
// The normal of a triangle's own plane, as EdgePlane::flat.
float3 flatOf(uint id) {
    const Numbered n = numbered(id);
    if (!hasSides(n.chunk)) return 0.0;
    float3 p[3];
    positionsOf(n, p);
    const float3 flat = placeOf(n.chunk).normal(cross(p[1] - p[0], p[2] - p[0]));
    return flat / max(length(flat), 1e-30);
}
// A surface of a pixel's that no sample of it sees.
struct Borrow {
    uint2 places;
    uint id, draw, way;  // Slot's
    float3 z;
    uint at;     // the pixel's
    uint share;  // where the surface's share is, and
    uint to;     // where its light goes, both from the shares' first
    uint anew;   // which of the open pixels it is, 24 bits; which of its samples see the surface: none, but of one that is shaded anew; and whether it is
    bool shaded() { return anew >> 28u != 0u; }
    uint own() { return anew >> 24u & 15u; }
};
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
    const float3 way = facing(e.way);
    const float one = next[first] == e.id ? -1.0 : dot(flatOf(next[first]), way), two = next[second] == e.id ? -1.0 : dot(flatOf(next[second]), way);
    return size[one <= two ? first : second] >= 1.0;
}
// The pixels round one, first the nearest eight and then sixteen.
int2 ringed(uint k) {
    const int ring = k < 8u ? 1 : 2, n = int(k < 8u ? k : k - 8u), side = n / (2 * ring), along = n % (2 * ring) - ring;
    return side == 0 ? int2(along, -ring) : side == 1 ? int2(ring, along) : side == 2 ? int2(-along, ring) : int2(-ring, -along);
}
// The nearest sample of pixel `k` round `p` that could lend a surface its light: of those that face its way, and of the others; ~0 for none.
// The distance, by 2^20, then the pixel and the sample. For one that is shaded anew it is who tells what of the lamps arrives there, whichever way
// it faces.
uint2 lenders(int2 p, Borrow b, uint k) {
    uint2 best = ~0u;
    const int2 q = p + ringed(k);
    if (!has(q)) return best;
    const float2 middle = middleOf(b.places) - 0.5;
    const float3 way = facing(b.way);
    uint its[4], last = 0u;
    bool faces = false;
    seenAt(q, its);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float2 at = float2(q - p) + kEdgeSamples[s] - 0.5;
        const float far = distance(at, middle);
        const uint key = uint(far * 1048576.0) << 7u | k << 2u | s;
        if (key >= best.x || (its[s] == 0u) != (b.draw == kNone)) continue;
        bool same = true;
        if (its[s] != 0u && its[s] != b.id) {
            const float there = loadMS(g.depth, q, int(s));
            if (abs(dot(b.z, float3(float2(p & 7) + 0.5 + at, 1.0)) - there) > kLeans * far * sideOf(there) || drawOf(g.shaded, its[s]) != b.draw) continue;
            if (its[s] != last) last = its[s], faces = b.shaded() || dot(flatOf(last), way) > kFaces;
            same = faces;
        }
        if (same) best.x = key;
        else if (k < 8u) best.y = min(best.y, key);
    }
    return best;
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
// What takes long of a surface that no sample sees, or that is shaded anew, is to look at the samples round it. Few pixels have such surfaces and some have several, so
// a group's threads share them all out, so many at a time.
static const uint kRound = 64u;
groupshared Borrow groupBorrows[kRound];
groupshared uint groupBorrowed, groupLenders[3u * kRound];  // of each: facing it among the nearest eight pixels, further out, and others

Piece pieceOf(uint first, uint which, uint2 at) {
    const EdgePlane plane = planes()[g.triangles[first + which]];
    const float3 here = float3(float2(at), 1.0);
    const Piece t = { covered(plane, here), plane.id, plane.draw, plane.flat, endsHere(plane, here), which, plane.z };
    return t;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csAreas(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) groupShares = 0u, groupBorrowed = 0u;
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    const bool some = n < min(g.pixels->count, g.frame->pixels);
    GroupMemoryBarrierWithGroupSync();
    EdgePixel t = {};
    int2 p = 0;
    uint many = 0u;
    Own own = {};
    Laid a = nothingLaid();
    if (some) {
        t = openPixels()[n], many = countOf(t) > kMany ? 0u : countOf(t);
        p = int2(t.at & 0xffffu, t.at >> 16u);
        own = ownOf(p);
    }
    for (uint k = 0; k < many; ++k) add(a, pieceOf(t.first, k, uint2(p) & 7u), uint2(p) & 7u, own);
    uint2 behind = 0u;
    uint count = 0u, more = 0u, by = 0u, thin = 0u;  // `thin`: which are shaded anew
    if (many != 0u) {
        // What none covers is the background's, if a sample round the pixel sees that; else a crack, and the largest's.
        uint2 none = ~0u;
        uint big = 0u, best = 0u;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            none &= ~a.e[j].places;
            const uint has = count2(a.e[j].places);
            if (has > best) best = has, big = j;
        }
        if ((t.count & kEdgeSky) != 0u) behind = none;
        else [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == big) a.e[j].places |= none;
        by = seen(own, a.e, behind);
        const bool lack = lacks(p, own, a.e, by, behind, a.beside, a.ends);
        [loop] for (uint j = 0; j < (lack ? 0u : kSlots); ++j) {
            Slot its = a.e[0];
            [ForceUnroll] for (uint i = 1; i < kSlots; ++i) if (i == j) its = a.e[i];
            if (any(its.places != 0u) && its.id != 0u && narrow(t, its, float3(float2(uint2(p) & 7u) + middleOf(its.places), 1.0))) thin |= 1u << j;
        }
        // What a sample beside a narrow one's shows may be a light of both: engine.surfaces takes the two for one where their normals agree.
        const uint first = thin;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if ((first >> j & 1u) == 0u && (by >> (4u * j) & 15u) != 0u)
            [ForceUnroll] for (uint i = 0; i < kSlots; ++i) if ((first >> i & 1u) != 0u && (by >> (4u * i) & 15u) != 0u && a.e[i].draw == a.e[j].draw) thin |= 1u << j;
        [ForceUnroll] for (uint j = 0; j <= kSlots; ++j) {
            const uint2 places = j < kSlots ? a.e[min(j, kSlots - 1u)].places : behind;
            if (any(places != 0u)) ++count, more += (by >> (4u * j) & 15u) == 0u || (thin >> j & 1u) != 0u ? 1u : 0u;
        }
        if (lack) count = 0u, more = 0u;
        if (count == 1u && thin == 0u && (by >> (4u * (any(behind != 0u) ? kSlots : big)) & 15u) == 15u) count = 0u;  // as it is already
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
            const uint2 places = j < kSlots ? a.e[min(j, kSlots - 1u)].places : behind;
            if (all(places == 0u)) continue;
            const uint its = (thin >> j & 1u) != 0u ? 0u : by >> (4u * j) & 15u;
            const uint draw = j < kSlots ? a.e[min(j, kSlots - 1u)].draw + 1u : 0u;
            float depth = 0.0;
            if (g.frame->lens() && j < kSlots) depth = dot(a.e[min(j, kSlots - 1u)].z, float3(float2(uint2(p) & 7u) + middleOf(places), 1.0));
            shares[at + k] = shareOf(places, its, lends, draw, depth);
            if (its == 0u) borrows |= 1u << j, where |= k << (3u * j), ++lends;
            ++k;
        }
    }
    uint firstLent = 0u;
    if (borrows != 0u) InterlockedAdd(groupBorrowed, countbits(borrows), firstLent);
    GroupMemoryBarrierWithGroupSync();
    const uint borrowed = groupBorrowed;
    [loop] for (uint round = 0u; round < borrowed; round += kRound) {
        uint nth = 0u;
        for (uint left = borrows; left != 0u; left &= left - 1u, ++nth) {
            const uint to = firstLent + nth - round, of = firstbitlow(left);
            if (to >= kRound) continue;
            Slot its = {behind, 0u, kNone, 0u, 0.0};
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == of) its = a.e[j];
            groupBorrows[to] = {its.places, its.id, its.draw, its.way, its.z, uint(p.x) | uint(p.y) << 16u, at + (where >> (3u * of) & 7u), at + count + nth, min(n, 0xffffffu) | (by >> (4u * of) & 15u) << 24u | (thin >> of & 1u) << 28u};
        }
        [ForceUnroll] for (uint k = 0; k < 3; ++k) groupLenders[3u * lane + k] = ~0u;
        GroupMemoryBarrierWithGroupSync();
        const uint now = min(borrowed - round, kRound);
        // The eight pixels round each, and then those further out for surfaces that none of the eight sees facing their way.
        [ForceUnroll] for (uint ring = 0u; ring < 2u; ++ring) {
            const uint each = 8u + 8u * ring;
            for (uint i = lane; i < now * each; i += 64u) {
                const uint of = i / each;
                const Borrow b = groupBorrows[of];
                if (b.own() != 0u) continue;
                if (ring != 0u && (b.draw == kNone || groupLenders[3u * of] != ~0u)) continue;
                const uint2 its = lenders(int2(b.at & 0xffffu, b.at >> 16u), b, 8u * ring + i % each);
                if (its.x != ~0u) InterlockedMin(groupLenders[3u * of + ring], its.x);
                if (its.y != ~0u) InterlockedMin(groupLenders[3u * of + 2u], its.y);
            }
            GroupMemoryBarrierWithGroupSync();
        }
        if (lane < now) {
            const Borrow b = groupBorrows[lane];
            const int2 q = int2(b.at & 0xffffu, b.at >> 16u);
            uint whom = ~0u;
            [ForceUnroll] for (uint k = 0; k < 3; ++k) if (whom == ~0u) whom = groupLenders[3u * lane + k];
            uint4 words;
            bool known = whom != ~0u || b.own() != 0u;
            int2 from = q;
            if (b.own() != 0u) whom = firstbitlow(b.own());
            else if (known) from += ringed(whom >> 2u & 31u), whom &= 3u;
            if (known) words = storedWords(from, whom);
            else whom = 0u, known = shadedThere(q, b.places, b.id, words);
            if (known) *(uint4*)(shares + b.to) = words;
            const uint pixel = b.anew & 0xffffffu;
            if (known && b.shaded() && pixel < kEdgeAnewPixels) {
                const uint2 off = uint2(from - q + 2);
                anewOf(g.open)[listed(g.open, 1u, 64u)] = { pixel | off.x << 24u | off.y << 27u | whom << 30u, b.share, b.to, b.id };  // it has room for as many as there are shares
            }
            if (!known) shares[b.share].places = 0u;  // nobody knows its light: the others have its places
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
