// Which places of a pixel each of its surfaces has. A card waits for its memory hundreds of times as long as it counts, and what it can run
// meanwhile is what has room there: so a pixel is one thread's from its first triangle to its record's places, and it hands nobody a list.
//
//   1. The triangles that the pixel's samples and the nearest ones round it see, and from those that touch the pixel on across every side that
//      passes through it, until none is left. Samples miss what is narrow, and at a round thing's rim many triangles lie in one pixel; but what
//      is seen in part is joined to what isn't.
//   2. Which of them is nearest at each of 64 places (coverage2d's sample_layout.h), and which triangles show one surface.
//   3. Which of its samples see each surface. For one that none sees csLend asks round (edges_lend.slang).
//
// bind.py makes a second kernel of this for the few pixels of more triangles than a thread keeps (EDGES_CROWDED): there a group has one.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#define VIEW_CARDS  // whose numbers a view has too
#include "shade.slang"
#include "edges.slang"
#include "edges_plane.slang"
#include "area_record.slang"

static const uint kLanes = 32u;
static const uint kNone = ~0u;  // in the place of a draw: nothing opaque
// Whether a triangle is gone on from if it faces the eye, and if it doesn't: beyond a fold lies what is hidden, unless a sample sees it.
static const uint kFront = 1u, kBack = 2u;

// ---- A pixel's surfaces, from its triangles one after another.
static const float kTie = 0.02;   // what is nearer to each other than this share of a pixel's side is in front as the raster has it
static const float kSame = 1e-5;  // nearer than this share of its depth it is in one plane, where the later drawn is in front
static const uint kSlots = 5u;
static const float2 kMiddle = float2(0.5);

// At which places a x + b y + c is not below zero, with x and y from the pixel's corner: where the table has it, and what it is where the
// line passes the pixel by.
uint halfAt(float3 side, out float d) {
    d = (side.z + 0.5 * (side.x + side.y)) / length(side.xy);
    const float u = side.y / (abs(side.x) + abs(side.y));  // a square's way round
    const float turn = side.x >= 0.0 ? 1.0 + u : 3.0 - u;
    return (uint(turn * 128.0 + 0.5) & 511u) * 128u + min(uint(max(d + 0.7072, 0.0) * (128.0 / 1.4144)), 127u);
}
uint2 halfOf(uint2 its, float d) { return d >= 0.7072 ? ~0u : !(d > -0.7072) ? 0u : its; }
uint2 halfPlane(float3 side) {
    float d;
    const uint at = halfAt(side, d);
    return halfOf(g.frame->half[at], d);
}
// What a triangle has of the pixel by itself. The table rounds by a hundredth of a pixel, which leaves places between small triangles that
// none has: those are asked place by place, in the squares that they lie in. Of the others all three sides are read at once.
static const float kSmall = 0.25;
uint2 covered(Tri t) {
    if (all(t.high - t.low <= kSmall)) {
        const uint2 from = uint2(clamp(t.low * 8.0, 0.0, 7.0)), last = uint2(clamp(t.high * 8.0, 0.0, 7.0));
        uint2 its = 0u;
        [loop] for (uint k = 0; k < 9u; ++k) {
            const uint2 cell = from + uint2(k % 3u, k / 3u);
            if (any(cell > last)) continue;
            const uint q = kPlaceAt[8u * cell.y + cell.x];
            const float3 at = float3(placeAt(q), 1.0);
            if (dot(t.a, at) >= 0.0 && dot(t.b, at) >= 0.0 && dot(t.c, at) >= 0.0) its[q >> 5u] |= 1u << (q & 31u);
        }
        return its;
    }
    float3 d;
    const uint3 at = uint3(halfAt(t.a, d.x), halfAt(t.b, d.y), halfAt(t.c, d.z));
    uint2* half = g.frame->half;
    const uint2 a = half[at.x], b = half[at.y], c = half[at.z];
    uint2 m = ~0u;
    if (leastOf(t.a) < 0.0) m &= halfOf(a, d.x);
    if (leastOf(t.b) < 0.0) m &= halfOf(b, d.y);
    if (leastOf(t.c) < 0.0) m &= halfOf(c, d.z);
    return m;
}
float depthAt(float3 z, float2 at) { return dot(z, float3(at, 1.0)); }
struct Slot {
    uint2 places;  // none: there is no surface in the slot
    float3 z;      // of the triangle that has most of it: its depth,
    uint id, draw;
    uint way;      // its own normal in 28 bits,
    uint most;     // and how many places it has
};
struct Laid {
    Slot e[kSlots];
    uint2 beside;  // the places of triangles that are their mesh's last
    uint lasts;    // how many of those there are
};
// What the pixel's own samples see: the triangle, 0 for nothing opaque; its draw, or kNone; and the depth there.
struct Own { uint id[4], draw[4]; float z[4]; };
void depthsOf(inout Own own, Tri t) { [ForceUnroll] for (uint s = 0; s < 4; ++s) if (own.id[s] == t.id) own.z[s] = depthAt(t.z, kEdgeSamples[s]); }
Own ownOf(uint id[4]) {
    Own own;
    own.id = id;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) own.draw[s] = id[s] == 0u ? kNone : chunkOf(g.shaded, max(id[s], 1u)).draw, own.z[s] = 0.0;
    return own;
}
float3 wayOf(Slot s) { return fromOctahedral(s.way, 14); }
bool oneSurface(Slot s, uint draw, float3 way, float z) {
    return s.draw == draw && dot(wayOf(s), way) > kKey && abs(depthAt(s.z, kMiddle) - z) < kReach * sideOf(z);
}
#ifndef EDGES_CROWDED
// Which of two draws the pixel's samples show in the places that have both: 1 the first, 2 the second.
uint shown(Own own, uint first, uint second, uint2 both) {
    uint out = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if (has2(both, sampleAt(s))) out |= own.draw[s] == first ? 1u : own.draw[s] == second ? 2u : 0u;
    return out;
}
// Lays one more triangle to them, which has the places `m`. Where there are more surfaces than have room, one more is taken for the same as
// another of its draw, or as the least. `last`: a side of it that passes through the pixel is its mesh's end.
void add(inout Laid a, Tri t, uint2 m, bool last, Own own) {
    if (last) a.lasts += 1u;
    const float zm = depthAt(t.z, kMiddle), side = sideOf(zm);
    const uint most = count2(m);
    uint same = kSlots, free = kSlots;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        const Slot its = a.e[j];
        if (all(its.places == 0u)) {
            free = min(free, j);
            continue;
        }
        if (same == kSlots && oneSurface(its, t.draw, t.way, zm)) { same = j; continue; }
        const uint2 both = its.places & m;
        if (all(both == 0u)) continue;
        const float3 d = t.z - its.z;
        const float low = leastOf(d), high = mostOf(d);
        const bool later = t.id > its.id;  // so that the two are told apart alike whichever came first
        uint2 nearer;
        uint by = 0u;
        if (max(abs(low), abs(high)) < kTie * side && its.draw != t.draw) by = shown(own, t.draw, its.draw, both);
        if (by == 1u || by == 2u) nearer = by == 1u ? ~0u : 0u;
        else if (max(abs(low), abs(high)) < kSame * zm) nearer = later ? ~0u : 0u;
        else if (low > 0.0) nearer = ~0u;
        else if (high < 0.0) nearer = 0u;
        else nearer = halfPlane(later ? d : -d) ^ (later ? 0u : ~0u);
        m &= ~(both & ~nearer), a.e[j].places &= ~(both & nearer);
        if (all(a.e[j].places == 0u)) free = min(free, j);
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
    a.beside = last ? a.beside | m : a.beside & ~m;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
        if (j == to) {
            a.e[j].places |= m;
            if (same == kSlots || most > a.e[j].most) a.e[j].z = t.z, a.e[j].id = t.id, a.e[j].draw = t.draw, a.e[j].way = octahedral(t.way, 14), a.e[j].most = most;
        }
}
#endif

// Whether something is missing from the pixel's surfaces, so that they are no measure: a sample sees what has no place here; or most of
// what the samples see, so little of it is named. A mesh's end is mostly a thing's, with what is behind it beside it. But a thing may be made
// of many pieces, some of which no sample sees: then the samples see far more of it than is named.
static const uint kMore = 14u;
static const uint kPieces = 3u;  // so many last triangles in one pixel are pieces of a thing, and not its end
bool lacks(Own own, Laid a, uint by, uint2 behind) {
    bool missing = false;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        bool some = own.draw[s] == kNone;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) some = some || (any(a.e[j].places != 0u) && a.e[j].draw == own.draw[s]);
        missing = missing || !some;
    }
    if (missing || a.lasts < kPieces) return missing;
    float farthest = any(behind != 0u) ? -1e9 : 1e9, last = 1e9;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(a.e[j].places == 0u)) continue;
        const float z = depthAt(a.e[j].z, kMiddle);
        farthest = min(farthest, z);
        if (any((a.beside & a.e[j].places) != 0u)) last = min(last, z);
    }
    if (!(farthest < last)) return false;
    uint near = 0u, seen = 0u;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(a.e[j].places == 0u) || depthAt(a.e[j].z, kMiddle) < last) continue;
        near += count2(a.e[j].places);
        seen |= by >> (4u * j) & 15u;
    }
    return 16u * countbits(seen) >= near + kMore;
}

// Which of the pixel's samples see a surface: those of its draw at whose own places it lies, or that are of no other.
uint seenBy(Own own, uint draw, uint2 places, uint others) {
    uint by = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) by |= (own.draw[s] == draw && (others == 0u || has2(places, sampleAt(s))) ? 1u : 0u) << s;
    return by;
}
// Which of the pixel's samples see each of its surfaces, four bits each; what lies behind all is the last.
uint seen(Own own, Laid a, uint2 behind) {
    uint by = 0u;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(a.e[j].places == 0u)) continue;
        uint others = 0u;
        [ForceUnroll] for (uint i = 0; i < kSlots; ++i) others += i != j && any(a.e[i].places != 0u) && a.e[i].draw == a.e[j].draw ? 1u : 0u;
        by |= seenBy(own, a.e[j].draw, a.e[j].places, others) << (4u * j);
    }
    return any(behind != 0u) ? by | seenBy(own, kNone, behind, 0u) << (4u * kSlots) : by;
}

void put(inout uint4 places[2], uint s, uint2 its) {
    [ForceUnroll] for (uint k = 0; k < 4; ++k)
        if (k == s) {
            if ((k & 1u) == 0u) places[k >> 1u].xy |= its;
            else places[k >> 1u].zw |= its;
        }
}
// ---- What is known of a pixel then: of which places the light is known, by the samples that see it (area_record.slang); and the surfaces
// that none of them sees.
struct Whose {
    bool keep;  // false: it stays as its samples have it
    uint4 places[2];
    uint bits;
    uint2 behind;  // the places of what lies behind all
    uint borrows;  // a bit for each slot whose surface no sample sees or that is shaded anew, and the last for what lies behind all
    uint thin;     // those that are shaded anew
    uint seen;     // `seen`
};
// Whether a surface is narrower than a pixel, or nearly, as a thing's bevel is that lies far off. A sample meets such a one at one height, or
// passes it by, and where it bends it shows another light at another height: along an edge the samples would show a dotted line, and a lens
// makes a string of discs of it. So it is shaded anew, at its own places (edges_shade.slang). How wide it is: across the strip of triangles
// that this one is of, which goes over the one of its two longest sides behind which the surface turns less.
static const float kNarrow = 1.0;  // px
float3 flatOf(uint id) {
    const TriangleRead r = readOf(id);
    if (!hasSides(r.n.chunk)) return 0.0;
    const float3 flat = r.place.normal(cross(r.p[1] - r.p[0], r.p[2] - r.p[0]));
    return flat / max(length(flat), 1e-30);
}
bool narrow(int2 p, Slot e) {
    const TriangleRead r = readOf(e.id);
    if (!hasSides(r.n.chunk)) return false;
    const Tri t = over(e.id, r, p);
    const float all3 = dot(t.a + t.b + t.c, float3(middleOf(e.places), 1.0));
    // How much of each corner a pixel to the right and one down have more.
    const float2 to[3] = { t.a.xy / all3, t.b.xy / all3, t.c.xy / all3 };
    const float3 size = float3(dot(to[0], to[0]), dot(to[1], to[1]), dot(to[2], to[2])) * (kNarrow * kNarrow);
    if (max(size.x, max(size.y, size.z)) < 1.0) return false;
    const uint3 next = r.beside.yzx;  // across the side that lies over against each corner
    const uint first = size.x >= size.y && size.x >= size.z ? 0u : size.y >= size.z ? 1u : 2u;
    const uint a = (first + 1u) % 3u, b = (first + 2u) % 3u, second = size[a] >= size[b] ? a : b;
    const float3 way = wayOf(e);
    const float one = next[first] == e.id ? -1.0 : dot(flatOf(next[first]), way), two = next[second] == e.id ? -1.0 : dot(flatOf(next[second]), way);
    return size[one <= two ? first : second] >= 1.0;
}
uint thinOf(int2 p, Laid a, uint by) {
    uint thin = 0u;
    [loop] for (uint j = 0; j < kSlots; ++j) {
        Slot its = a.e[0];
        [ForceUnroll] for (uint i = 1; i < kSlots; ++i) if (i == j) its = a.e[i];
        if (any(its.places != 0u) && its.id != 0u && narrow(p, its)) thin |= 1u << j;
    }
    // What a sample beside a narrow one's shows may be a light of both: engine.surfaces takes the two for one where their normals agree.
    const uint first = thin;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if ((first >> j & 1u) == 0u && (by >> (4u * j) & 15u) != 0u)
        [ForceUnroll] for (uint i = 0; i < kSlots; ++i) if ((first >> i & 1u) != 0u && (by >> (4u * i) & 15u) != 0u && a.e[i].draw == a.e[j].draw) thin |= 1u << j;
    return thin;
}
Whose whose(int2 p, inout Laid a, Own own) {
    Whose to = {};
    // What none covers is the background's, if a sample round the pixel sees that; else a crack, and the largest's.
    uint2 none = ~0u;
    uint big = 0u, best = 0u;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        none &= ~a.e[j].places;
        const uint its = count2(a.e[j].places);
        if (its > best) best = its, big = j;
    }
    if (best == 0u) return to;
    if (any(none != 0u)) {
        bool sky = false;
        [ForceUnroll] for (int y = -1; y < 2; ++y) [ForceUnroll] for (int x = -1; x < 2; ++x) {
            uint id[4];
            seenAt(inView(p + int2(x, y)), id);
            sky = sky || any(uint4(id[0], id[1], id[2], id[3]) == 0u);
        }
        if (sky) to.behind = none;
        else [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == big) a.e[j].places |= none;
    }
    const uint by = seen(own, a, to.behind);
    if (lacks(own, a, by, to.behind)) return to;
    to.seen = by;
    if (g.frame->lens()) to.thin = thinOf(p, a, by);
    uint surface = 1u << 2u | 2u << 4u | 3u << 6u, most = 0u, largest = 0u;
    [ForceUnroll] for (uint j = 0; j <= kSlots; ++j) {
        const uint2 its = j < kSlots ? a.e[min(j, kSlots - 1u)].places : to.behind;
        const uint n = count2(its), see = by >> (4u * j) & 15u;
        if (n == 0u) continue;
        if (see == 0u || (to.thin >> j & 1u) != 0u) to.borrows |= 1u << j;
        if (see == 0u) continue;
        const uint first = firstbitlow(see);
        put(to.places, first, its);
        if (n > most) most = n, largest = first;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((see >> s & 1u) != 0u) surface = (surface & ~(3u << (2u * s))) | first << (2u * s);
    }
    if (countbits(to.borrows) > 5u) to.borrows &= ~(1u << firstbitlow(to.thin));  // the record has no more room, and one of them is seen
    to.bits = surface | largest << kAreaLargest;
    // One surface that all the samples see is as they have it, and so are four that are alike.
    const AreaShares shares = sharesOf(to.places[0], to.places[1], to.bits);
    to.keep = to.borrows != 0u || any(shares.own != 0.25);
    return to;
}
// Lists it: the record's places, and what csLend asks for. `base`: where its record is, in words; `n`: its place among the kept, and `m` that of
// its first borrow among those.
void list(int2 p, Laid a, Own own, Whose to, uint base, uint n, uint m) {
    const uint where = uint(p.x) | uint(p.y) << 16u;
    const bool refused = bumpRefused(base);  // the frame is drawn again
    if (n < g.frame->pixels) keptOf(g.kept)[n] = { where, base };
    uint4* record = (uint4*)(g.store + (refused ? 0u : base));
    uint most = 0u, k = 0u, second = 0u, by = 0u, unseen = 0u;
    uint4 counts = 0u;
    uint2 of_[5] = { uint2(0u), uint2(0u), uint2(0u), uint2(0u), uint2(0u) }, fifth = 0u, other = 0u;  // of each its draw and one, and its depth
    [loop] for (uint left = to.borrows; left != 0u; left &= left - 1u, ++k) {
        const uint of = firstbitlow(left);
        Slot its = {};
        its.places = to.behind, its.draw = kNone;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == of) its = a.e[j];
        const uint its_ = count2(its.places);
        const uint see = to.seen >> (4u * of) & 15u;
        by |= see << (4u * k);
        if (see == 0u) {
            if (k < 4u) counts[k] = its_;
            else counts.x |= its_ << 8u;
        }
        const float2 middle = middleOf(its.places);
        const uint2 whose_ = uint2(its.draw + 1u, of == kSlots ? 0u : asuint(depthAt(its.z, middle)));
        [ForceUnroll] for (uint j = 0; j < 5u; ++j) if (j == k && see == 0u) of_[j] = whose_, unseen |= 1u << j;
        if (see == 0u && its_ > most) most = its_, fifth = whose_, to.bits = (to.bits & ~(3u << kAreaNearest)) | nearestTo(its.places) << kAreaNearest;
        uint same = 0u;
        float least = 1e9;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const float far = distance(kEdgeSamples[s], middle);
            if ((see == 0u ? own.draw[s] == its.draw : (see >> s & 1u) != 0u) && far < least) least = far, same = s + 1u;
        }
        if (m + k < g.frame->pixels) borrowsOf(g.borrows)[m + k] = { its.places, where, its.id, its.z, its.draw, its.way, base, k | see << kBorrowSeen | (to.thin >> of & 1u) * kBorrowAnew, same };
    }
    if (refused) return;
    // Which of them lie nearer to the one that is farthest from the largest than to that.
    float far = 0.0;
    [ForceUnroll] for (uint j = 0; j < 5u; ++j) if ((unseen >> j & 1u) != 0u && abs(asfloat(of_[j].y) - asfloat(fifth.y)) > far) far = abs(asfloat(of_[j].y) - asfloat(fifth.y)), other = of_[j];
    if (far > 0.0) [ForceUnroll] for (uint j = 0; j < 5u; ++j) if ((unseen >> j & 1u) != 0u && abs(asfloat(of_[j].y) - asfloat(other.y)) < abs(asfloat(of_[j].y) - asfloat(fifth.y))) second |= 1u << j;
    to.bits |= second << kAreaSecond;
    record[kAreaPlaces] = to.places[0], record[kAreaPlaces + 1u] = to.places[1];
    record[kAreaGap] = uint4(counts.x | counts.y << 16u | counts.z << 24u, counts.w, by, to.bits);  // for csKeep, which has the lights then
    record[kAreaDraws] = uint4(own.draw[0], own.draw[1], own.draw[2], own.draw[3]) + 1u;
    record[kAreaDepths] = asuint(float4(own.z[0], own.z[1], own.z[2], own.z[3]));
    record[kAreaFifthOf] = uint4(fifth, other), record[kAreaLent] = 0u;
}

#ifndef EDGES_CROWDED
// ---- One pixel to a thread.
static const uint kHold = 32u;  // so many triangles a thread keeps the numbers of; what has more goes to the other kernel
static const uint kTaken = 255u / kAreaWords;  // so many pixels' records at once: a guarded pool gives no more words to one asker (gpu.h, kBumpInFlight)
groupshared uint groupMet[kHold * kLanes];
groupshared uint groupKept, groupBorrows, groupRecords[(kLanes + kTaken - 1u) / kTaken], groupEntries, groupLent;
uint2 markOf(uint id) { const uint h = id * 2654435761u >> 26u; return h < 32u ? uint2(1u << h, 0u) : uint2(0u, 1u << (h - 32u)); }

[shader("compute")]
[numthreads(kLanes, 1, 1)]
void csEach(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = kLanes * (gid.y * kEdgeRow + gid.x) + lane, count = g.read->count;
    if (entry == 0u) g.counts->asked = count;  // read back with the view's report
    int2 p = 0;
    Whose to = {};
    Own own = {};
    Laid a = {};
    if (entry < min(count, g.frame->pixels)) {
        const uint where = pixelsOf(g.read)[entry];
        p = int2(where & 0xffffu, where >> 16u);
        uint ids[16];
        [ForceUnroll] for (uint k = 0; k < 16; ++k) ids[k] = loadMS(g.ids, inView(p + kNear[k].xy), kNear[k].z);
        const uint first[4] = { ids[0], ids[1], ids[2], ids[3] };
        own = ownOf(first);
        uint n = 0u;
        uint2 marks = 0u;
        [ForceUnroll] for (uint k = 0; k < 16; ++k) {
            bool again = ids[k] == 0u;
            [ForceUnroll] for (uint j = 0; j < k; ++j) again = again || ids[j] == ids[k];
            if (again) continue;
            groupMet[n * kLanes + lane] = ids[k], marks |= markOf(ids[k]), n += 1u;
        }
        uint front = (1u << n) - 1u, back = front;  // which of them are gone on from
        bool leave = false, crowded = false;
        [loop] for (uint k = 0; k < n; ++k) {
            const uint id = groupMet[k * kLanes + lane];
            const TriangleRead r = readOf(id);
            const Tri t = over(id, r, p);
            if (!t.there) continue;
            leave = t.leaves;
            if (leave) break;
            depthsOf(own, t);
            bool last = false;
            if (((t.front ? front : back) >> k & 1u) != 0u) [ForceUnroll] for (uint s = 0; s < 3; ++s) {
                if (!(leastOf(t.side(s)) < 0.0)) continue;
                const uint next = r.beside[s];
                if (next == id) {
                    last = true;
                    continue;
                }
                const uint2 mark = markOf(next);
                uint at = n;
                if (any((marks & mark) != 0u)) for (uint j = 0; j < n; ++j) if (groupMet[j * kLanes + lane] == next) { at = j; break; }
                if (at == kHold) {
                    crowded = true;
                    continue;
                }
                if (at == n) groupMet[n * kLanes + lane] = next, marks |= mark, n += 1u;
                if (t.front) front |= 1u << at;
                else back |= 1u << at;
            }
            if (crowded) break;
            const uint2 m = covered(t);
            if (any(m != 0u)) add(a, t, m, last, own);
        }
        if (crowded) pixelsOf(g.write)[listed(g.write, 1u, 1u)] = where;
        else if (!leave) to = whose(p, a, own);
    }
    if (lane == 0u) groupKept = 0u, groupBorrows = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint n = 0u, m = 0u;
    if (to.keep) InterlockedAdd(groupKept, 1u, n), InterlockedAdd(groupBorrows, countbits(to.borrows), m);
    GroupMemoryBarrierWithGroupSync();
    const uint keeps = groupKept, borrows = groupBorrows;
    if (keeps == 0u) return;
    if (to.keep && n % kTaken == 0u) groupRecords[n / kTaken] = bumpTakeGuarded(g.report, kAreaWords * min(keeps - n, kTaken));
    if (lane == 0u) groupEntries = listed(g.kept, keeps, kLanes);
    if (lane == 1u) groupLent = borrows == 0u ? 0u : listed(g.borrows, borrows, kLanes);
    GroupMemoryBarrierWithGroupSync();
    if (!to.keep) return;
    const uint base = groupRecords[n / kTaken];
    list(p, a, own, to, bumpRefused(base) ? base : base + kAreaWords * (n % kTaken), groupEntries + n, groupLent + m);
}
#else
// ---- One pixel to a group: its threads read as many triangles at once, and every place keeps the nearest that comes. Then each has two of the
// places, and they put together those that show one surface.
static const uint kMost = 512u, kTable = 1024u;  // the triangles that a pixel may have; and by a hash of their numbers
static const uint kSteps = 64u;                  // from what the samples see to the last of them
groupshared uint groupTable[kTable], groupFrom[kTable / 16u];  // and two bits for each: kFront, kBack
groupshared uint groupNamed[kMost], groupCount;                // as they come
groupshared uint groupNearest[64], groupSeen[64], groupWhose[64];  // of each place: the nearest depth; and who has it, of those that a sample sees, and of the others
groupshared uint groupLasts, groupLeave, groupIds[16];
groupshared float groupDepths[4];
groupshared Slot groupSlots[kSlots];
groupshared uint groupFirst[kSlots], groupPlaces[2u * kSlots], groupBeside[2];

void name(uint id, uint from) {
    uint h = id * 2654435761u >> 22u;
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        uint was;
        InterlockedCompareExchange(groupTable[h], 0u, id, was);
        if (was == 0u) {
            uint n;
            InterlockedAdd(groupCount, 1u, n);
            if (n < kMost) groupNamed[n] = id;
        }
        if (was == 0u || was == id) {
            InterlockedOr(groupFrom[h >> 4u], from << (2u * (h & 15u)));
            return;
        }
        if ((k & 7u) == 7u && groupCount > kMost) return;  // they are too many whatever comes
    }
}
uint fromOf(uint id) {
    uint h = id * 2654435761u >> 22u;
    for (uint k = 0; k < kTable && groupTable[h] != id; ++k) h = (h + 1u) & (kTable - 1u);
    return groupFrom[h >> 4u] >> (2u * (h & 15u)) & 3u;
}
// The first of some places, which it takes from them.
uint taken(inout uint2 left) {
    if (left.x != 0u) {
        const uint q = firstbitlow(left.x);
        left.x &= left.x - 1u;
        return q;
    }
    const uint q = firstbitlow(left.y);
    left.y &= left.y - 1u;
    return 32u + q;
}

[shader("compute")]
[numthreads(kLanes, 1, 1)]
void csCrowded(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x, count = g.read->count;
    if (entry >= count) return;
    const uint where = pixelsOf(g.read)[entry];
    const int2 p = int2(where & 0xffffu, where >> 16u);
    for (uint k = lane; k < kTable; k += kLanes) groupTable[k] = 0u;
    for (uint k = lane; k < 64u; k += kLanes) groupNearest[k] = 0u, groupSeen[k] = 0u, groupWhose[k] = 0u, groupFrom[k] = 0u;
    if (lane < 2u * kSlots) groupPlaces[lane] = 0u;
    if (lane < kSlots) groupFirst[lane] = ~0u, groupSlots[lane] = {};
    if (lane < 2u) groupBeside[lane] = 0u;
    if (lane < 4u) groupDepths[lane] = 0.0;
    if (lane == 0u) groupCount = 0u, groupLasts = 0u, groupLeave = 0u;
    const uint near = lane & 15u, id = loadMS(g.ids, inView(p + kNear[near].xy), kNear[near].z);
    if (lane < 16u) groupIds[lane] = id;
    GroupMemoryBarrierWithGroupSync();
    if (lane < 16u && id != 0u) name(id, kFront | kBack);
    uint named = 0u;
    bool many = false;
    [loop] for (uint step = 0; step < kSteps; ++step) {
        GroupMemoryBarrierWithGroupSync();
        const uint now = groupCount, from = named;
        if (now == named) break;
        many = now > kMost || step + 1u == kSteps;
        if (many) break;
        named = now;
        GroupMemoryBarrierWithGroupSync();
        for (uint i = from + lane; i < now; i += kLanes) {
            const uint its = groupNamed[i];
            const TriangleRead r = readOf(its);
            const Tri t = over(its, r, p);
            if (!t.there) continue;
            if (t.leaves) {
                InterlockedOr(groupLeave, 1u);
                continue;
            }
            const uint faces = t.front ? kFront : kBack;
            bool last = false;
            if ((fromOf(its) & faces) != 0u) [ForceUnroll] for (uint s = 0; s < 3; ++s) {
                if (!(leastOf(t.side(s)) < 0.0)) continue;
                if (r.beside[s] == its) last = true;
                else name(r.beside[s], faces);
            }
            uint2 left = covered(t);
            if (last && any(left != 0u)) InterlockedAdd(groupLasts, 1u);
            while (any(left != 0u)) {
                const uint q = taken(left);
                InterlockedMax(groupNearest[q], asuint(max(depthAt(t.z, placeAt(q)), 1e-30)));
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (many || groupLeave != 0u) return;  // it stays as its samples have it
    // Whose they are: where depths are the same, what a sample sees is in front, and of two such the later drawn.
    for (uint i = lane; i < named; i += kLanes) {
        const uint its = groupNamed[i];
        const Tri t = over(its, readOf(its), p);
        if (!t.there) continue;
        bool sees = false;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if (groupIds[s] == its) sees = true, groupDepths[s] = depthAt(t.z, kEdgeSamples[s]);
        for (uint2 left = covered(t); any(left != 0u);) {
            const uint q = taken(left);
            if (depthAt(t.z, placeAt(q)) < asfloat(groupNearest[q]) * (1.0 - kSame)) continue;
            if (sees) InterlockedMax(groupSeen[q], its);
            else InterlockedMax(groupWhose[q], its);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    Slot its[2];
    uint rest = 0u;
    [ForceUnroll] for (uint i = 0; i < 2; ++i) {
        const uint q = 2u * lane + i, whose = groupSeen[q] != 0u ? groupSeen[q] : groupWhose[q];
        its[i] = {};
        if (whose == 0u) continue;
        const TriangleRead r = readOf(whose);
        const Tri t = over(whose, r, p);
        its[i].z = t.z, its[i].id = whose, its[i].draw = t.draw, its[i].way = octahedral(t.way, 14), its[i].most = 1u;
        rest |= 1u << i;
        bool last = false;
        [ForceUnroll] for (uint s = 0; s < 3; ++s) last = last || (r.beside[s] == whose && leastOf(t.side(s)) < 0.0);
        if (last) InterlockedOr(groupBeside[q >> 5u], 1u << (q & 31u));
    }
    [loop] for (uint j = 0; j < kSlots; ++j) {
        if (rest != 0u) InterlockedMin(groupFirst[j], 2u * lane + firstbitlow(rest));
        GroupMemoryBarrierWithGroupSync();
        const uint first = groupFirst[j];
        if (first == ~0u) break;
        if (first >> 1u == lane) {
            if ((first & 1u) == 0u) groupSlots[j] = its[0];
            else groupSlots[j] = its[1];
        }
        GroupMemoryBarrierWithGroupSync();
        const Slot slot = groupSlots[j];
        [ForceUnroll] for (uint i = 0; i < 2; ++i) {
            if ((rest >> i & 1u) == 0u || !(its[i].id == slot.id || oneSurface(slot, its[i].draw, wayOf(its[i]), depthAt(its[i].z, kMiddle)))) continue;
            const uint q = 2u * lane + i;
            InterlockedOr(groupPlaces[2u * j + (q >> 5u)], 1u << (q & 31u)), rest &= ~(1u << i);
        }
    }
    // There are more surfaces than have room: another of the same draw takes them, or the last.
    [ForceUnroll] for (uint i = 0; i < 2; ++i) {
        if ((rest >> i & 1u) == 0u) continue;
        uint to = 0u;
        while (to < kSlots - 1u && groupSlots[to].draw != its[i].draw) ++to;
        const uint q = 2u * lane + i;
        InterlockedOr(groupPlaces[2u * to + (q >> 5u)], 1u << (q & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    Laid a;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) a.e[j] = groupSlots[j], a.e[j].places = uint2(groupPlaces[2u * j], groupPlaces[2u * j + 1u]);
    a.beside = uint2(groupBeside[0], groupBeside[1]), a.lasts = groupLasts;
    const uint ids[4] = { groupIds[0], groupIds[1], groupIds[2], groupIds[3] };
    Own own = ownOf(ids);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) own.z[s] = groupDepths[s];
    const Whose to = whose(p, a, own);
    if (!to.keep) return;
    const uint borrows = countbits(to.borrows);
    list(p, a, own, to, bumpTakeGuarded(g.report, kAreaWords), listed(g.kept, 1u, kLanes), borrows == 0u ? 0u : listed(g.borrows, borrows, kLanes));
}
#endif
