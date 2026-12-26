// The edges of an open tile, from the triangles that its samples see to the light of each surface in each of its pixels, by one
// group and in the group's own memory. A card waits for its memory hundreds of times as long as it counts, so the passes that
// hand each other their lists through that wait again and again; a group that has its triangles at hand reads its card's memory
// for the triangles, once a step, and for the light.
//
//   1. The triangles that the tile's samples and those of the pixels round it see, and from them on across every side that passes
//      through an open pixel, until none is left. Samples miss what is narrow, and at a round thing's rim many triangles lie in one
//      pixel; but what is seen in part is joined to what isn't. Threads name them in any order, so each step's are put in the order
//      of their numbers: a tile then names the same ones in the same order every time, and its picture is the same.
//   2. Of each open pixel, which of them is nearest at each of 64 places (coverage2d's sample_layout.h): how much of it each surface
//      has.
//   3. Of whom each surface has its light: of the pixel's own samples that see it, or of the nearest that does. Nothing is lit
//      again, and shaded only what no sample near sees, in a view that is shaded by its triangles alone (EDGES_SHADES).
//
// The pixels' records are written here, and what the view's textures say of the pixels by csPublish: the light that a group lends of
// its neighbours' pixels has to be what the samples see.
//
// bind.py makes kernels of this for tiles of few triangles and for the others, which the first leaves to the second (EDGES_MANY).
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#define VIEW_CARDS  // whose numbers a view has too
#include "shade.slang"
uint shownLook() { return g.frame->look; }
float exposureOfLook() { return g.frame->exposure; }
float peakOfLook() { return g.frame->peak; }
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"
#include "edges.slang"
#include "edges_plane.slang"
#include "area_record.slang"
#include "film_over.slang"

// The most triangles that a tile names; of the group's threads.
#ifdef EDGES_MANY
static const uint kMost = 448u, kTable = 1024u, kLanes = 128u;
EdgeList* these() { return g.many; }
void meet() { AllMemoryBarrierWithGroupSync(); }  // before what the group has written to the card's memory is read by another of its threads
#else
static const uint kMost = 64u, kTable = 128u, kLanes = 32u;
EdgeList* these() { return g.open; }
void meet() { GroupMemoryBarrierWithGroupSync(); }
#endif
static const uint kSteps = 6u;  // from what the samples see to a rim
static const uint kNone = ~0u, kLeaves = ~0u - 2u;  // in the place of a draw: nothing opaque; and what a pixel is left as it is for

// ---- The triangles that the group has at hand.
// Of each: its depth's plane, three words; its number; its draw; its own normal; and in a kernel for few EdgePlane::flags and its three sides, in one
// for many where its EdgePlane is, in memory.
#ifdef EDGES_MANY
static const uint kWords = 7u;
#else
static const uint kWords = 16u;
#endif
static const uint kSeenSide = 12u;  // the pixels of the tile and two round it, a row's
static const uint kAsked = 400u;    // the samples of the tile's pixels and of the first round them, four by four
groupshared uint groupTri[kWords * kMost > kAsked ? kWords * kMost : kAsked];  // first what the samples see
groupshared uint groupTouch[2u * kMost];  // which of the tile's pixels a triangle may touch
groupshared uint groupTable[kTable];      // the triangles by a hash of their numbers, and
groupshared uint groupFrom[kTable / 16u]; // two bits for each place of it: whether to go on from it if it faces the eye, and if it doesn't
groupshared uint groupPlace[kTable / 2u]; // and where each is among the named, in halves
groupshared uint groupFresh[kMost];       // the step's as they come, and
groupshared uint groupNamed[kMost];       // all in order
groupshared uint groupSeen[kSeenSide * kSeenSide * 2u];  // of each sample, in halves: the triangle that it sees by its place, or
static const uint kSky = 0xffffu, kUnknown = 0xfffeu;    // nothing opaque, or none that the group knows
groupshared uint groupCount, groupPlanes;
groupshared uint groupOpen[2], groupSky[2];

float3 words3At(uint at) { return asfloat(uint3(groupTri[at], groupTri[at + 1u], groupTri[at + 2u])); }
void put3(uint at, float3 v) { groupTri[at] = asuint(v.x), groupTri[at + 1u] = asuint(v.y), groupTri[at + 2u] = asuint(v.z); }
float3 depthOf(uint k) { return words3At(kWords * k); }
uint idOf(uint k) { return groupTri[kWords * k + 3u]; }
uint drawOfTri(uint k) { return groupTri[kWords * k + 4u]; }
uint flatOf(uint k) { return groupTri[kWords * k + 5u]; }
uint flagsOf(uint k) { return groupTri[kWords * k + 6u]; }  // for many: where its EdgePlane is
struct Sides { float3 a, b, c; uint flags; };
#ifdef EDGES_MANY
EdgePlane* planeOf(uint k) { return planes() + flagsOf(k); }
Sides sidesOf(uint k) {
    const EdgePlane p = *planeOf(k);
    return { p.a, p.b, p.c, p.flags };
}
#else
Sides sidesOf(uint k) { return { words3At(kWords * k + 7u), words3At(kWords * k + 10u), words3At(kWords * k + 13u), flagsOf(k) }; }
#endif
bool touches(uint k, uint pixel) { return (groupTouch[2u * k + (pixel >> 5u)] >> (pixel & 31u) & 1u) != 0u; }

static const uint kFront = 1u, kBack = 2u;
uint hashOf(uint id) { return id * 2654435761u >> (32u - firstbithigh(kTable)); }
void name(uint id, uint from) {
    uint h = hashOf(id);
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        uint was;
        InterlockedCompareExchange(groupTable[h], 0u, id, was);
        if (was == 0u) {
            uint n;
            InterlockedAdd(groupCount, 1u, n);
            if (n < kMost) groupFresh[n] = id;
        }
        if (was == 0u || was == id) {
            InterlockedOr(groupFrom[h >> 4u], from << (2u * (h & 15u)));
            return;
        }
        if ((k & 7u) == 7u && groupCount > kMost) return;  // they are too many whatever comes
    }
}
// Where it is in the table; kNone if it wasn't named.
uint tableAt(uint id) {
    uint h = hashOf(id);
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        const uint its = groupTable[h];
        if (its == id) return h;
        if (its == 0u) break;
    }
    return kNone;
}
uint fromOf(uint id) {
    const uint h = tableAt(id);
    return h == kNone ? 0u : groupFrom[h >> 4u] >> (2u * (h & 15u)) & 3u;
}
// The function of one of a triangle's sides, by the order in which the mesh has its neighbours.
float3 sideAt(EdgePlane t, uint s) { return s == 0u ? t.c : s == 1u ? t.a : t.b; }
// Whether a side passes through the box round these pixels.
bool passes(float3 side, uint2 touch) {
    uint across = touch.x | touch.y;
    across |= across >> 16u, across |= across >> 8u, across &= 255u;
    const float2 low = float2(firstbitlow(across), (touch.x != 0u ? firstbitlow(touch.x) : 32u + firstbitlow(touch.y)) >> 3u);
    const float2 high = float2(firstbithigh(across), (touch.y != 0u ? 32u + firstbithigh(touch.y) : firstbithigh(touch.x)) >> 3u) + 1.0;
    return side.z + min(side.x * low.x, side.x * high.x) + min(side.y * low.y, side.y * high.y) < 0.0;
}
// Whether one of the pixels with these bits is at `q`, from the tile's corner, or beside it.
bool beside(uint2 open, int2 q) {
    const int from = max(q.x - 1, 0), to = min(q.x + 1, 7);
    if (from > to) return false;
    const uint row = (2u << to) - (1u << from);
    uint any3 = 0u;
    [ForceUnroll] for (int k = -1; k < 2; ++k) {
        const int y = q.y + k;
        if (y >= 0 && y < 8) any3 |= open[uint(y) >> 2u] >> (8u * (uint(y) & 3u));
    }
    return (any3 & row) != 0u;
}
int2 inRing(uint i) { return int2(i % 10u, i / 10u) - 1; }
// Of a pixel's samples and the nearest ones round it, where they are from its first.
static const int kNear[16] = {0, 1, 2, 3, -4 + 1, -4 + 3, 4 + 0, 4 + 2, -40 + 2, -40 + 3, 40 + 0, 40 + 1, -44 + 3, -36 + 2, 36 + 1, 44 + 0};
static const uint kOutside = ~0u;

// ---- A pixel's surfaces, from its triangles one after another.
static const float kTie = 0.02;   // what is nearer to each other than this share of a pixel's side is in front as the raster has it
static const float kSame = 1e-5;  // nearer than this share of its depth it is in one plane, where the later drawn is in front
static const uint kFew = 4u;      // fewer places than this of what a sample sees, which has a quarter of them mostly, are no measure of it where a triangle is missing
static const uint kSlots = 5u;

// At which places a x + b y + c is not below zero, with x and y from the pixel's corner.
uint2 halfPlane(float a, float b, float c) {
    const float size = sqrt(a * a + b * b), d = (c + 0.5 * (a + b)) / size;
    if (d >= 0.7072) return ~0u;
    if (!(d > -0.7072)) return 0u;
    const float u = b / (abs(a) + abs(b));  // a square's way round
    const float turn = a >= 0.0 ? 1.0 + u : 3.0 - u;
    return g.frame->half[(uint(turn * 128.0 + 0.5) & 511u) * 128u + min(uint((d + 0.7072) * (128.0 / 1.4144)), 127u)];
}
// What a triangle has of the pixel by itself; and the sides beyond which a triangle is missing, or that are its mesh's end, of those that
// pass through the pixel, as EdgePlane::flags has them.
uint2 covered(Sides t, float3 here, out uint ends) {
    const float a = dot(t.a, here), b = dot(t.b, here), c = dot(t.c, here);
    uint2 m = ~0u;
    uint sides = 0u;
    if (a + min(t.a.x, 0.0) + min(t.a.y, 0.0) < 0.0) m &= halfPlane(t.a.x, t.a.y, a), sides |= 2u;
    if (b + min(t.b.x, 0.0) + min(t.b.y, 0.0) < 0.0) m &= halfPlane(t.b.x, t.b.y, b), sides |= 4u;
    if (c + min(t.c.x, 0.0) + min(t.c.y, 0.0) < 0.0) m &= halfPlane(t.c.x, t.c.y, c), sides |= 1u;
    ends = t.flags & (kPlaneOpen | kPlaneLast) * sides;
    return m;
}
// A thread holds all of a pixel's at once, so what they take decides how many threads a card runs.
struct Slot {
    uint2 places;  // none: there is no surface in the slot
    uint tri;      // the triangle that has most of it, and in the upper half how many places that has
};
struct Laid {
    Slot e[kSlots];
    uint2 beside;  // the places of triangles beside which one is missing, or that are their mesh's last
    uint ends;     // `covered`'s of all, seen or not, and how many are a mesh's last by 256
};
// What the pixel's own samples see: the draw, kNone for nothing opaque.
struct Own { uint draw[4]; };
uint seenAt(uint pixel, uint s) { return groupSeen[2u * pixel + (s >> 1u)] >> (16u * (s & 1u)) & 0xffffu; }  // by the pixel's place among the 12 x 12
uint inRegion(uint2 at) { return kSeenSide * (at.y + 2u) + at.x + 2u; }
uint drawSeen(uint k) { return k < kUnknown ? drawOfTri(k) : k == kSky ? kNone : kLeaves; }
#ifndef EDGES_MANY
// Which of two draws the pixel's samples show in the places that have both: 1 the first, 2 the second.
uint shown(Own own, uint first, uint second, uint2 both) {
    uint out = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if (has2(both, sampleAt(s))) out |= own.draw[s] == first ? 1u : own.draw[s] == second ? 2u : 0u;
    return out;
}
// Lays one more triangle to them. Where there are more surfaces than have room, one more is taken for the same as another of its draw, or as
// the least.
void add(inout Laid a, uint k, uint2 at, Own own) {
    const float3 here = float3(float2(at), 1.0), middle = float3(float2(at) + 0.5, 1.0);
    uint ends;
    uint2 m = covered(sidesOf(k), here, ends);
    a.ends |= ends;
    if (all(m == 0u)) return;
    if (ends >= kPlaneLast) a.ends += 256u;
    const uint draw = drawOfTri(k), id = idOf(k);
    const float3 plane = depthOf(k), way = fromOctahedral(flatOf(k), 14);
    const float zm = dot(plane, middle), side = sideOf(zm);
    const uint most = count2(m);
    uint same = kSlots, free = kSlots;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(a.e[j].places == 0u)) {
            free = min(free, j);
            continue;
        }
        const uint other = a.e[j].tri & 0xffffu, its = drawOfTri(other);
        const float3 there = depthOf(other);
        if (same == kSlots && its == draw && dot(fromOctahedral(flatOf(other), 14), way) > kKey && abs(dot(there, middle) - zm) < kReach * side) { same = j; continue; }
        const uint2 both = a.e[j].places & m;
        if (all(both == 0u)) continue;
        const float3 d = plane - there;
        const float d0 = dot(d, here), low = d0 + min(d.x, 0.0) + min(d.y, 0.0), high = d0 + max(d.x, 0.0) + max(d.y, 0.0);
        const bool later = id > idOf(other);  // so that the two are told apart alike whichever came first
        uint2 nearer;
        uint by = 0u;
        if (max(abs(low), abs(high)) < kTie * side && its != draw) by = shown(own, draw, its, both);
        if (by == 1u || by == 2u) nearer = by == 1u ? ~0u : 0u;
        else if (max(abs(low), abs(high)) < kSame * zm) nearer = later ? ~0u : 0u;
        else if (low > 0.0) nearer = ~0u;
        else if (high < 0.0) nearer = 0u;
        else nearer = halfPlane(later ? d.x : -d.x, later ? d.y : -d.y, later ? d0 : -d0) ^ (later ? 0u : ~0u);
        m &= ~(both & ~nearer), a.e[j].places &= ~(both & nearer);
        if (all(a.e[j].places == 0u)) free = min(free, j);
    }
    if (all(m == 0u)) return;
    uint to = same != kSlots ? same : free;
    if (to == kSlots) {
        uint least = ~0u;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            const uint its = count2(a.e[j].places) + (drawOfTri(a.e[j].tri & 0xffffu) == draw ? 0u : 64u);
            if (its < least) least = its, to = j;
        }
        same = to;
    }
    a.beside = ends != 0u ? a.beside | m : a.beside & ~m;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
        if (j == to) {
            a.e[j].places |= m;
            if (same == kSlots || most > a.e[j].tri >> 16u) a.e[j].tri = k | most << 16u;
        }
}
#else
// ---- The same for tiles of many triangles, of which hundreds may lie in one pixel: one after another they'd hold up the whole pass. The
// group's threads share out all pairs of a triangle and a pixel, eight pixels at once, and every place keeps the nearest that comes. Then
// sixteen threads for each pixel share its places, and put together those that show one surface.
static const uint kAtOnce = 8u;
uint depthAt(uint p, uint q) { return 64u * p + q; }  // in groupTable, which nobody asks any more: the nearest depth there, and
uint whoseAt(uint p, uint q) { return 64u * kAtOnce + 64u * p + q; }  // whose it is: twice its place among those that count, and one, and whether it has ends
// In groupFresh, of each of the eight:
uint slotAt(uint p, uint j) { return 15u * p + 3u * j; }  // Slot
uint firstAt(uint p, uint j) { return 120u + 5u * p + j; }  // the first place that has no slot yet, and whose it is
uint endsAt(uint p) { return 160u + p; }  // Laid's
uint besideAt(uint p) { return 168u + 2u * p; }
static const uint kHeld = 184u;
// Where depths are the same, what a sample sees is in front, and of two such the later drawn.
uint rankOf(uint k, uint seen_) { return k < seen_ ? kMost + k : k; }
uint ofRank(uint r) { return r < kMost ? r : r - kMost; }
bool oneSurface(uint k, uint other, float3 middle) {
    if (k == other) return true;
    const float z = dot(depthOf(k), middle);
    return drawOfTri(k) == drawOfTri(other) && dot(fromOctahedral(flatOf(k), 14), fromOctahedral(flatOf(other), 14)) > kKey && abs(dot(depthOf(other), middle) - z) < kReach * sideOf(z);
}
// Of the kept pixels from `begin` on. `seen_`: how many of the named the samples see.
void layEight(uint lane, uint begin, uint pixels, uint named, uint seen_) {
    for (uint k = lane; k < 128u * kAtOnce; k += kLanes) groupTable[k] = 0u;
    for (uint k = lane; k < kHeld; k += kLanes) groupFresh[k] = k >= 120u && k < 160u ? ~0u : 0u;
    GroupMemoryBarrierWithGroupSync();
    [ForceUnroll] for (uint turn = 0; turn < 2; ++turn) {
        for (uint k = lane; k < named; k += kLanes) {
            const Sides t = sidesOf(k);
            const float3 plane = depthOf(k);
            for (uint p = 0; p < min(pixels - begin, kAtOnce); ++p) {
                const uint pixel = groupNamed[begin + p];
                if (!touches(k, pixel)) continue;
                const uint2 at = uint2(pixel & 7u, pixel >> 3u);
                uint ends;
                uint2 m = covered(t, float3(float2(at), 1.0), ends);
                if (turn == 0u && ends != 0u) {
                    InterlockedOr(groupFresh[endsAt(p)], ends);
                    if (any(m != 0u) && ends >= kPlaneLast) InterlockedAdd(groupFresh[endsAt(p)], 256u);
                }
                for (uint2 left = m; any(left != 0u);) {
                    const uint q = left.x != 0u ? firstbitlow(left.x) : 32u + firstbitlow(left.y);
                    if (q < 32u) left.x &= left.x - 1u;
                    else left.y &= left.y - 1u;
                    const float z = max(dot(plane, float3(float2(at) + placeAt(q), 1.0)), 1e-30);
                    if (turn == 0u) InterlockedMax(groupTable[depthAt(p, q)], asuint(z));
                    else if (z >= asfloat(groupTable[depthAt(p, q)]) * (1.0 - kSame)) InterlockedMax(groupTable[whoseAt(p, q)], 2u * rankOf(k, seen_) + 2u + (ends != 0u ? 1u : 0u));
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    const uint p = lane >> 4u, first = 4u * (lane & 15u);
    const bool mine = begin + p < pixels;
    const uint pixel = mine ? groupNamed[begin + p] : 0u;
    const float3 middle = float3(float2(pixel & 7u, pixel >> 3u) + 0.5, 1.0);
    uint its[4], rest = 0u;
    [ForceUnroll] for (uint t = 0; t < 4; ++t) {
        const uint r = mine ? groupTable[whoseAt(p, first + t)] : 0u;
        its[t] = r < 2u ? 0u : ofRank(r / 2u - 1u);
        if (r >= 2u) rest |= 1u << t;
        if ((r & 1u) != 0u) InterlockedOr(groupFresh[besideAt(p) + (first >> 5u)], 1u << ((first & 31u) + t));
    }
    [loop] for (uint j = 0; j < kSlots; ++j) {
        if (rest != 0u) {
            const uint t = firstbitlow(rest);
            uint k = its[0];
            [ForceUnroll] for (uint i = 1; i < 4; ++i) if (i == t) k = its[i];
            InterlockedMin(groupFresh[firstAt(p, j)], (first + t) << 16u | k);
        }
        GroupMemoryBarrierWithGroupSync();
        const uint k = groupFresh[firstAt(p, j)] & 0xffffu;
        if (rest != 0u) {
            uint same = 0u;
            [ForceUnroll] for (uint t = 0; t < 4; ++t) if ((rest >> t & 1u) != 0u && oneSurface(k, its[t], middle)) same |= 1u << t;
            rest &= ~same;
            if (same != 0u) InterlockedOr(groupFresh[slotAt(p, j) + (first >> 5u)], same << (first & 31u));
        }
        if ((lane & 15u) == 0u) groupFresh[slotAt(p, j) + 2u] = k;
        GroupMemoryBarrierWithGroupSync();
    }
    // There are more surfaces than have room: another of the same draw takes them, or the last.
    [ForceUnroll] for (uint t = 0; t < 4; ++t) {
        if ((rest >> t & 1u) == 0u) continue;
        uint to = 0u;
        while (to < kSlots - 1u && drawOfTri(groupFresh[slotAt(p, to) + 2u]) != drawOfTri(its[t])) ++to;
        InterlockedOr(groupFresh[slotAt(p, to) + (first >> 5u)], 1u << ((first & 31u) + t));
    }
    GroupMemoryBarrierWithGroupSync();
}
Laid laid(uint p) {
    Laid a;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) a.e[j] = { uint2(groupFresh[slotAt(p, j)], groupFresh[slotAt(p, j) + 1u]), groupFresh[slotAt(p, j) + 2u] };
    a.beside = uint2(groupFresh[besideAt(p)], groupFresh[besideAt(p) + 1u]), a.ends = groupFresh[endsAt(p)];
    return a;
}
#endif

// Whether something is missing from the pixel's surfaces, so that they are no measure: a triangle that nobody named, whose
// places something has that lies behind it; or most of what the samples see, so little of it is named. A mesh's end is mostly a thing's, with
// what is behind it beside it. But a thing may be made of many pieces, some of which no sample sees: then the samples see far more of it than
// is named.
static const uint kMore = 14u;
static const uint kPieces = 3u;  // so many last triangles in one pixel are pieces of a thing, and not its end
bool lacks(uint2 at, Own own, Laid a, uint by, uint2 behind) {
    bool missing = false;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        uint its = 0u;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (any(a.e[j].places != 0u) && drawOfTri(a.e[j].tri & 0xffffu) == own.draw[s]) its += count2(a.e[j].places);
        missing = missing || (own.draw[s] != kNone && its < ((a.ends & kPlaneOpen * 7u) != 0u ? kFew : 1u));
    }
    if (missing) return true;
    if (a.ends == 0u) return false;
    const float3 middle = float3(float2(at) + 0.5, 1.0);
    float farthest = any(behind != 0u) ? -1e9 : 1e9, open = -1e9, last = 1e9;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(a.e[j].places == 0u)) continue;
        const float z = dot(depthOf(a.e[j].tri & 0xffffu), middle);
        farthest = min(farthest, z);
        if (any((a.beside & a.e[j].places) != 0u)) open = max(open, z), last = min(last, z);
    }
    if ((a.ends & kPlaneOpen * 7u) != 0u) return farthest < open;
    if ((a.ends >> 8u) < kPieces || !(farthest < last)) return false;
    uint near = 0u, seen = 0u;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        if (all(a.e[j].places == 0u) || dot(depthOf(a.e[j].tri & 0xffffu), middle) < last) continue;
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
        const uint draw = drawOfTri(a.e[j].tri & 0xffffu);
        uint others = 0u;
        [ForceUnroll] for (uint i = 0; i < kSlots; ++i) others += i != j && any(a.e[i].places != 0u) && drawOfTri(a.e[i].tri & 0xffffu) == draw ? 1u : 0u;
        by |= seenBy(own, draw, a.e[j].places, others) << (4u * j);
    }
    return any(behind != 0u) ? by | seenBy(own, kNone, behind, 0u) << (4u * kSlots) : by;
}

// ---- The light of a surface that no sample of the pixel sees: of the nearest sample round it that does, one of the same draw, on
// the surface's plane, that faces the same way. A narrow bevel lies as near to the face beside it as to itself, but to the
// light it is another surface: where it is seen a few pixels on it has its light from there, and only where it is seen nowhere
// near from the face beside it.
static const float kLeans = 0.2;  // off that plane by at most this share of the way there: a side of the thing that leans away is another surface
static const float kFaces = 0.95;
struct Borrow {
    uint2 places;
    uint middle;  // of them, from the tile's corner, by 8192: x, and y in the high half
    uint of;      // the surface's triangle, or kSky; the pixel of the tile's, from bit 16 on; and from bit 24 on the sample nearest to it
};
float2 middleOf(Borrow b) { return float2(b.middle & 0xffffu, b.middle >> 16u) / 8192.0; }
uint triOf(Borrow b) { return b.of & 0xffffu; }
uint2 pixelOf(Borrow b) { return uint2(b.of >> 16u & 7u, b.of >> 19u & 7u); }
groupshared Borrow groupBorrows[kLanes];
groupshared uint groupBorrowed, groupNearest[2u * kLanes];  // of each the nearest sample that sees it facing its way, and otherwise
// The pixels round one, first the nearest eight and then sixteen.
int2 ringed(uint k) {
    const int ring = k < 8u ? 1 : 2, n = int(k < 8u ? k : k - 8u), side = n / (2 * ring), along = n % (2 * ring) - ring;
    return side == 0 ? int2(along, -ring) : side == 1 ? int2(ring, along) : side == 2 ? int2(-along, ring) : int2(-ring, -along);
}
// The nearest sample of pixel `q`, counted from the tile's corner, that could lend a surface its light: of those that face its way, and of
// the others; ~0 for none. The distance, by 2^17, then the pixel among the 12 x 12 and the sample.
uint2 lenders(Borrow b, int2 q) {
    uint2 best = ~0u;
    if (any(q < -2) || any(q > 9)) return best;
    const uint pixel = inRegion(uint2(q));
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const uint its = seenAt(pixel, s);
        if (its == kUnknown || (its == kSky) != (triOf(b) == kSky)) continue;
        const float2 at = float2(q) + kEdgeSamples[s];
        const float far = distance(at, middleOf(b));
        const uint key = min(uint(far * 131072.0), 0x3ffffeu) << 10u | pixel << 2u | s;
        if (key >= best.x) continue;
        bool same = true;
        if (its != kSky && its != triOf(b)) {
            if (drawOfTri(its) != drawOfTri(triOf(b))) continue;
            const float there = dot(depthOf(its), float3(at, 1.0));
            if (abs(dot(depthOf(triOf(b)), float3(at, 1.0)) - there) > kLeans * far * sideOf(there)) continue;
            same = dot(fromOctahedral(flatOf(its), 14), fromOctahedral(flatOf(triOf(b)), 14)) > kFaces;
        }
        if (same) best.x = key;
        else best.y = min(best.y, key);
    }
    return best;
}
// The film over a sample, where they are blended over the pixels that have no list (pixels.slang). What is lent is lent from under
// the one there and lies under the one here; all else that is see-through comes after these passes.
float4 filmAt(int2 p, uint s) {
    if (all(g.films == ~0u)) return float4(0);
    __target_switch {
        case metal: return float4(0);  // resolve.slang's
        default: return loadMS(DescriptorHandle<Texture2DMS<float4>>(g.films), p, int(s));
    }
}
#ifdef EDGES_SHADES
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
#endif

// The light that each borrow comes to. Then what the look makes of a light: the group's threads share out what its pixels ask, so many at a time.
groupshared uint groupAsked;
groupshared uint4 groupAsks[kLanes];  // the light, and then what the look makes of it
static const uint kTaken = 7u;  // so many pixels' records at once: a guarded pool gives no more than 255 words to one asker (gpu.h, kBumpInFlight)
groupshared uint groupKept, groupRecords[(kLanes + kTaken - 1u) / kTaken], groupEntries;

[shader("compute")]
[numthreads(kLanes, 1, 1)]
void csTile(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    const bool some = entry < these()->count;
    EdgeTile tile = {};
    if (some) tile = ((EdgeTile*)(these() + 1))[entry];
    const int2 corner = cornerOf(tile.tile);
    for (uint k = lane; k < kTable; k += kLanes) {
        groupTable[k] = 0u;
        if (k < kTable / 16u) groupFrom[k] = 0u;
        if (k < kTable / 2u) groupPlace[k] = 0u;
    }
    // A thread reads all that it can before it looks at any of it: each turn of reading waits for the card's memory.
    uint ids[(100u + kLanes - 1u) / kLanes][4];
    [ForceUnroll] for (uint r = 0; r < (100u + kLanes - 1u) / kLanes; ++r) {
        const uint i = lane + r * kLanes;
        const int2 q = inRing(i), p = corner + q;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) ids[r][s] = kOutside;
        if (some && i < 100u && has(p) && beside(tile.open, q)) seenAt(p, ids[r]);
    }
    [ForceUnroll] for (uint r = 0; r < (100u + kLanes - 1u) / kLanes; ++r)
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if (lane + r * kLanes < 100u) groupTri[4u * (lane + r * kLanes) + s] = ids[r][s];
    if (lane < 2u) groupOpen[lane] = 0u, groupSky[lane] = 0u;
    if (lane == 0u) groupCount = 0u;
    GroupMemoryBarrierWithGroupSync();
    // A pixel stays open where its samples and the nearest ones round it see more than one triangle.
    for (uint i = lane; i < 64u; i += kLanes) {
        const int own = 4 * int((i & 7u) + 1u + 10u * ((i >> 3u) + 1u));
        if (!has2(tile.open, i) || groupTri[own] == kOutside) continue;
        bool more = false, sky = false;
        const uint first = groupTri[own];
        [ForceUnroll] for (uint k = 0; k < 16; ++k) {
            const uint id = groupTri[own + kNear[k]];
            more = more || (id != first && id != kOutside);
        }
        if (!more) continue;
        InterlockedOr(groupOpen[i >> 5u], 1u << (i & 31u));
        [ForceUnroll] for (int y = -1; y < 2; ++y) [ForceUnroll] for (int x = -1; x < 2; ++x) [ForceUnroll] for (int s = 0; s < 4; ++s)
            sky = sky || groupTri[own + 4 * (x + 10 * y) + s] == 0u;
        if (sky) InterlockedOr(groupSky[i >> 5u], 1u << (i & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 open = uint2(groupOpen[0], groupOpen[1]), sky = uint2(groupSky[0], groupSky[1]);
    if (all(open == 0u)) return;
    for (uint i = lane; i < 100u; i += kLanes) {
        if (!beside(open, inRing(i))) continue;
        uint last = 0u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const uint id = groupTri[4u * i + s];
            if (id != 0u && id != kOutside && id != last) name(id, kFront | kBack), last = id;
        }
    }
    uint from = 0u, named = 0u, samples = 0u;  // how many of the named the samples see
    bool over = false;
    [loop] for (uint step = 0; step < 1u + kSteps; ++step) {
        meet();
        const uint now = groupCount;
        if (now == named) break;
        over = now > kMost || step == kSteps;
        if (over) break;
        from = named, named = now;
        if (step == 0u) samples = now;
        for (uint i = from + lane; i < named; i += kLanes) {
            const uint id = groupFresh[i];
            uint rank = from;
            for (uint j = from; j < named; ++j) rank += groupFresh[j] < id ? 1u : 0u;
            groupNamed[rank] = id;
        }
#ifdef EDGES_MANY
        if (lane == 0u) {
            uint first;
            InterlockedAdd(::named()->triangles, named - from, first);
            groupPlanes = first + (named - from) > g.frame->triangles ? ~0u : first;  // the frame is drawn again with room for them
        }
#endif
        GroupMemoryBarrierWithGroupSync();
#ifdef EDGES_MANY
        const uint first = groupPlanes;
        if (first == ~0u) return;
#endif
        for (uint k = from + lane; k < named; k += kLanes) {
            const uint id = groupNamed[k];
            const TriangleRead r = readOf(id);
            const Numbered n = r.n;
            const SetUp t = setUp(id, r, corner);
            const uint2 touch = t.touch & open;
            groupTouch[2u * k] = touch.x, groupTouch[2u * k + 1u] = touch.y;
            uint flags = t.plane.flags;
            // Beyond a fold lies what is hidden, unless a sample sees it.
            const uint faces = t.front ? kFront : kBack;
            if (any(touch != 0u) && hasSides(n.chunk) && (fromOf(id) & faces) != 0u) {
                [ForceUnroll] for (uint s = 0; s < 3; ++s) {
                    if (!passes(sideAt(t.plane, s), touch)) continue;
                    if (r.beside[s] == id) flags |= kPlaneLast << s;
                    else name(r.beside[s], faces);
                }
            }
            const uint at = kWords * k;
            put3(at, t.plane.z), groupTri[at + 3u] = id, groupTri[at + 4u] = (t.plane.flags & kPlaneLeaves) != 0u ? kLeaves : n.chunk.draw, groupTri[at + 5u] = t.plane.flat;
#ifdef EDGES_MANY
            groupTri[at + 6u] = first + (k - from);
            EdgePlane plane = t.plane;
            plane.flags = flags;
            planes()[first + (k - from)] = plane;
#else
            groupTri[at + 6u] = flags, put3(at + 7u, t.plane.a), put3(at + 10u, t.plane.b), put3(at + 13u, t.plane.c);
#endif
            const uint h = tableAt(id);
            InterlockedOr(groupPlace[h >> 1u], (k + 1u) << (16u * (h & 1u)));
        }
    }
    if (over) {
#ifndef EDGES_MANY
        if (lane == 0u) ((EdgeTile*)(g.many + 1))[listed(g.many, 1u, 1u)] = tile;
        return;
#else
        if (named == 0u) {  // the samples alone see too many: it stays as they have it
            if (lane == 0u) InterlockedAdd(::named()->cut, 1u);
            return;
        }
        // The last step's were too many, and a triangle beside which one is missing says so: those that the table has and the group doesn't.
        meet();
        for (uint k = from + lane; k < named; k += kLanes) {
            const uint2 touch = uint2(groupTouch[2u * k], groupTouch[2u * k + 1u]);
            const uint id = groupNamed[k];
            if (all(touch == 0u)) continue;
            const TriangleRead r = readOf(id);
            if (!hasSides(r.n.chunk)) continue;
            const EdgePlane plane = *planeOf(k);
            const uint3 three = r.beside;
            const bool front = frontOf(r, corner);
            uint ends = 0u;
            [ForceUnroll] for (uint s = 0; s < 3; ++s) {
                if (three[s] == id || !passes(sideAt(plane, s), touch)) continue;
                const uint h = tableAt(three[s]);
                if ((h == kNone || (groupPlace[h >> 1u] >> (16u * (h & 1u)) & 0xffffu) == 0u) && frontOf(readOf(three[s]), corner) == front) ends |= kPlaneOpen << s;
            }
            if (ends != 0u) planeOf(k)->flags = plane.flags | ends;
        }
#endif
    }
    meet();
    // Which of them touch the pixel. One that only one surface touches is as its samples have it, and one with a picture that
    // has holes is left so.
    if (lane < 2u) groupOpen[lane] = 0u;
    static const uint kAll = kSeenSide * kSeenSide, kReads = (kAll + kLanes - 1u) / kLanes;
    uint all_[kReads][4];
    [ForceUnroll] for (uint r = 0; r < kReads; ++r) {
        const uint i = lane + r * kLanes;
        const int2 p = corner + int2(i % kSeenSide, i / kSeenSide) - 2;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) all_[r][s] = 0u;
        if (i < kAll && has(p)) seenAt(p, all_[r]);
    }
    [ForceUnroll] for (uint r = 0; r < kReads; ++r) {
        const uint i = lane + r * kLanes;
        if (i >= kAll) continue;
        const int2 p = corner + int2(i % kSeenSide, i / kSeenSide) - 2;
        uint4 its = kUnknown;
        if (has(p)) {
            const uint id[4] = all_[r];
            uint last = 0u, place = kSky;
            [ForceUnroll] for (uint s = 0; s < 4; ++s) {
                if (id[s] != last) {
                    last = id[s], place = kSky;
                    if (last != 0u) {
                        const uint h = tableAt(last), k = h == kNone ? 0u : groupPlace[h >> 1u] >> (16u * (h & 1u)) & 0xffffu;
                        place = k == 0u ? kUnknown : k - 1u;
                    }
                }
                its[s] = place;
            }
        }
        groupSeen[2u * i] = its.x | its.y << 16u, groupSeen[2u * i + 1u] = its.z | its.w << 16u;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = lane; i < 64u; i += kLanes) {
        if (!has2(open, i)) continue;
        bool more = has2(sky, i), leave = false;
        uint one = kNone, draw = 0u;
        float z = 0.0, near = 0.0;
        float3 way = 0.0;
        const float3 middle = float3(float2(i & 7u, i >> 3u) + 0.5, 1.0);
        for (uint k = 0; k < named && !(more && leave); ++k) {
            if (!touches(k, i)) continue;
            leave = leave || drawOfTri(k) == kLeaves;
            const float there = dot(depthOf(k), middle);
            const float3 faces = fromOctahedral(flatOf(k), 14);
            if (one == kNone) one = k, draw = drawOfTri(k), z = there, way = faces, near = kReach * sideOf(z) + 1e-30;
            else more = more || drawOfTri(k) != draw || dot(way, faces) <= kKey || abs(z - there) >= near;
        }
        if (one != kNone && more && !leave) InterlockedOr(groupOpen[i >> 5u], 1u << (i & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 kept = uint2(groupOpen[0], groupOpen[1]);
    const uint pixels = count2(kept);
    for (uint i = lane; i < 64u; i += kLanes) if (has2(kept, i)) groupNamed[rank2(kept, i)] = i;  // nobody asks for the numbers any more
    GroupMemoryBarrierWithGroupSync();

    [loop] for (uint begin = 0u; begin < pixels; begin += kLanes) {
        const bool mine = begin + lane < pixels;
        const uint pixel = mine ? groupNamed[begin + lane] : 0u;
        const uint2 at = uint2(pixel & 7u, pixel >> 3u);
        Own own = {};
        Laid a = {};
        if (mine) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s) own.draw[s] = drawSeen(seenAt(inRegion(at), s));
#ifndef EDGES_MANY
            for (uint k = 0; k < named; ++k) if (touches(k, pixel)) add(a, k, at, own);
#endif
        }
#ifdef EDGES_MANY
        [loop] for (uint k = 0; k < pixels; k += kAtOnce) {
            layEight(lane, k, pixels, named, samples);
            if (lane >= k && lane < min(k + kAtOnce, pixels)) a = laid(lane - k);
        }
#endif
        uint2 behind = 0u;
        uint by = 0u, count = 0u;
        if (mine) {
            // What none covers is the background's, if a sample round the pixel sees that; else a crack, and the largest's.
            uint2 none = ~0u;
            uint big = 0u, best = 0u;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                none &= ~a.e[j].places;
                const uint its = count2(a.e[j].places);
                if (its > best) best = its, big = j;
            }
            if (has2(sky, pixel)) behind = none;
            else [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == big) a.e[j].places |= none;
            by = seen(own, a, behind);
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) count += any(a.e[j].places != 0u) ? 1u : 0u;
            count += any(behind != 0u) ? 1u : 0u;
            if (best == 0u || lacks(at, own, a, by, behind) || (count == 1u && (by >> (4u * (any(behind != 0u) ? kSlots : big)) & 15u) == 15u)) count = 0u;
        }

        // ---- The pixel's lights and their shares (area_record.slang): of its samples' own surfaces,
        const int2 p = corner + int2(at);
        uint4 words[5] = {uint4(0u), uint4(0u), uint4(0u), uint4(0u), uint4(0u)};
        AreaShares areas = { float4(0), 0.0, 0u, 0u };
        Parts mean = { float4(0), float4(0) }, fifth = { float4(0), float4(0) };
        bool sent = false, write = false;
        uint borrows = 0u, first = 0u;  // a bit for each surface that none of them sees, and what lies behind all is the last
        uint edge = 0u;
        if (count != 0u) {
            edge = g.edge.Load(int3(p, 0));
            [ForceUnroll] for (uint j = 0; j <= kSlots; ++j) {
                const uint n = count2(j < kSlots ? a.e[min(j, kSlots - 1u)].places : behind), see = by >> (4u * j) & 15u;
                if (n == 0u) continue;
                if (see == 0u) {
                    borrows |= 1u << j;
                    continue;
                }
                // Of a surface that several samples see each has as much.
                areas.own += select((see >> uint4(0u, 1u, 2u, 3u) & 1u) != 0u, float4(float(n) / float(countbits(see))), float4(0));
                [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((see >> s & 1u) != 0u) areas.surface |= firstbitlow(see) << (2u * s);
            }
            if (edge != 0u) [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = recordWords(edge, s);
            else {
                const uint4 its = wordsOfPixel(g.ow.Load(int3(p, 0)), g.s.Load(int3(p, 0)));
                [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = its;
            }
        }
        // and of those that another pixel's sample lends its light to.
        if (lane == 0u) groupBorrowed = 0u, groupAsked = 0u, groupKept = 0u;
        GroupMemoryBarrierWithGroupSync();
        if (borrows != 0u) InterlockedAdd(groupBorrowed, countbits(borrows), first);
        GroupMemoryBarrierWithGroupSync();
        const uint borrowed = groupBorrowed;
        uint most = 0u;
        [loop] for (uint round = 0u; round < borrowed; round += kLanes) {
            uint n = 0u;
            for (uint left = borrows; left != 0u; left &= left - 1u, ++n) {
                const uint to = first + n - round, of = firstbitlow(left);
                if (to >= kLanes) continue;
                Slot its = { behind, kSky };
                [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == of) its = a.e[j];
                const uint2 middle = uint2((float2(at) + middleOf(its.places)) * 8192.0);
                groupBorrows[to] = { its.places, middle.x | middle.y << 16u, (its.tri & 0xffffu) | pixel << 16u | nearestTo(its.places) << 24u };
            }
            groupNearest[2u * lane] = groupNearest[2u * lane + 1u] = ~0u;
            GroupMemoryBarrierWithGroupSync();
            const uint now = min(borrowed - round, kLanes);
            // The eight pixels round each, then the next sixteen for surfaces that none of the eight sees facing their way, and then all that the
            // group knows.
            [loop] for (uint ring = 0u; ring < 3u; ++ring) {
                const uint each = ring == 0u ? 8u : ring == 1u ? 16u : kSeenSide * kSeenSide;
                for (uint i = lane; i < now * each; i += kLanes) {
                    const uint of = i / each, k = i % each;
                    if (ring != 0u && (groupNearest[2u * of] != ~0u || (ring == 2u && groupNearest[2u * of + 1u] != ~0u))) continue;
                    const Borrow b = groupBorrows[of];
                    const uint2 its = lenders(b, ring == 2u ? int2(k % kSeenSide, k / kSeenSide) - 2 : int2(pixelOf(b)) + ringed(8u * ring + k));
                    if (its.x != ~0u) InterlockedMin(groupNearest[2u * of], its.x);
                    if (its.y != ~0u && ring == 0u) InterlockedMin(groupNearest[2u * of + 1u], its.y);
                }
                GroupMemoryBarrierWithGroupSync();
            }
            if (lane < now) {
                const Borrow b = groupBorrows[lane];
                const int2 to = corner + int2(pixelOf(b));
                const uint whom = groupNearest[2u * lane] != ~0u ? groupNearest[2u * lane] : groupNearest[2u * lane + 1u];
                uint4 its = 0u;
                float4 film = 0.0;
                bool known = whom != ~0u;
                if (known) {
                    const uint q = whom >> 2u & 255u;
                    const int2 from_ = corner + int2(q % kSeenSide, q / kSeenSide) - 2;
                    its = storedWords(from_, whom & 3u), film = filmAt(from_, whom & 3u);
                }
#ifdef EDGES_SHADES
                else known = shadedThere(to, b.places, triOf(b) == kSky ? 0u : idOf(triOf(b)), its);
#endif
                const float4 here = filmAt(to, b.of >> 24u);
                if (any(film != here)) its = filmOver(fromUnder(its, film), here);
                groupAsks[lane] = its, groupNearest[2u * lane] = known ? 0u : ~0u;
            }
            GroupMemoryBarrierWithGroupSync();
            n = 0u;
            for (uint left = borrows; left != 0u; left &= left - 1u, ++n) {
                const uint to = first + n - round;
                if (to >= kLanes || groupNearest[2u * to] != 0u) continue;  // or nobody knows its light: the others have its places
                const Borrow b = groupBorrows[to];
                const uint has_ = count2(b.places);
                const Parts v = partsOfWords(groupAsks[to]);
                sent = sent || abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0;
                gather(fifth, v, float(has_)), areas.fifth += float(has_);
                if (has_ > most) most = has_, areas.nearest = b.of >> 24u;
            }
            GroupMemoryBarrierWithGroupSync();
        }
        if (count != 0u) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s) if (words[s].w >> 31u != 0u) words[s].w &= 0xffffu;  // the samples' gap (place_picture.slang)
            const float whole = areas.own.x + areas.own.y + areas.own.z + areas.own.w + areas.fifth;
            write = whole > 0.0;
            fifth.ow /= max(areas.fifth, 1.0), fifth.s /= max(areas.fifth, 1.0);
            areas.own /= max(whole, 1.0), areas.fifth /= max(whole, 1.0);
            write = write && !(areas.fifth == 0.0 && all(abs(areas.own - 0.25) < 1e-5));  // or it is as it was
        }
        if (write) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s) {
                const Parts v = partsOfWords(words[s]);
                sent = sent || (areas.own[s] > 0.0 && abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0);
                gather(mean, v, areas.own[s]);
            }
            words[4] = uint4(packHalf2(fifth.ow.r, fifth.ow.g), packHalf2(fifth.ow.b, fifth.ow.w), packHalf2(fifth.s.r, fifth.s.g), packHalf2(fifth.s.b, sent ? fifth.s.w : 0.0));
            gather(mean, partsOfWords(words[4]), areas.fifth);
        }
        // As resolve_pixel.slang's storeEnd has it.
        const float4 ow = roundHalf4(mean.ow), s4 = float4(roundHalf3(mean.s.rgb), sent ? -roundHalf(mean.s.w) : roundHalf(mean.ow.w));

        // ---- What it shows beside the picture of its mean light: a look for each different light, and one for the mean.
        uint asks = 0u, ask = 0u, n = 0u;  // bits: the samples', the fifth, the mean
        if (write) {
            asks = 32u | (areas.fifth > 0.0 ? 16u : 0u);
            [ForceUnroll] for (uint s = 0; s < 4; ++s) {
                bool again = !(areas.own[s] > 0.0);
                [ForceUnroll] for (uint t = 0; t < s; ++t) again = again || (areas.own[t] > 0.0 && all(words[t] == words[s]));
                if (!again) asks |= 1u << s;
            }
            InterlockedAdd(groupAsked, countbits(asks), ask);
            InterlockedAdd(groupKept, 1u, n);
        }
        GroupMemoryBarrierWithGroupSync();
        const uint asked = groupAsked;
        float3 gap = 0.0;
        [loop] for (uint round = 0u; round < asked; round += kLanes) {
            uint k = 0u;
            for (uint left = asks; left != 0u; left &= left - 1u, ++k) {
                const uint to = ask + k - round, of = firstbitlow(left);
                if (to >= kLanes) continue;
                uint4 its = wordsOfPixel(ow, s4);
                [ForceUnroll] for (uint j = 0; j < 5; ++j) if (j == of) its = words[j];
                groupAsks[to] = its;
            }
            GroupMemoryBarrierWithGroupSync();
            if (round + lane < asked) groupAsks[lane].xyz = asuint(placePicture(partsOfWords(groupAsks[lane]), 1.0));
            GroupMemoryBarrierWithGroupSync();
            k = 0u;
            for (uint left = asks; left != 0u; left &= left - 1u, ++k) {
                const uint to = ask + k - round, of = firstbitlow(left);
                if (to >= kLanes) continue;
                float share = of == 5u ? -1.0 : areas.fifth;
                [ForceUnroll] for (uint s = 0; s < 4; ++s) if (s == of) {
                    share = 0.0;
                    [ForceUnroll] for (uint t = s; t < 4; ++t) share += all(words[t] == words[s]) ? areas.own[t] : 0.0;
                }
                gap += share * asfloat(groupAsks[to].xyz);
            }
            GroupMemoryBarrierWithGroupSync();
        }

        // ---- The records.
        const uint writes = groupKept;
        if (writes == 0u) continue;
        if (write && n % kTaken == 0u) groupRecords[n / kTaken] = bumpTakeGuarded(g.report, kAreaWords * min(writes - n, kTaken));  // refused: the frame is drawn again
        if (lane == 0u) groupEntries = listed(g.pixels, writes, 64u);
        GroupMemoryBarrierWithGroupSync();
        if (!write || groupEntries + n >= g.frame->pixels) continue;
        EdgeCleaned* entry_ = cleanedPixels() + groupEntries + n;
        *entry_ = {};
        const uint taken = groupRecords[n / kTaken];
        if (bumpRefused(taken)) continue;
        const uint base = taken + kAreaWords * (n % kTaken);
        uint4* record = (uint4*)(g.store + base);
        [ForceUnroll] for (uint k = 0; k < 5; ++k) record[k] = words[k];
        record[kAreaShares] = packShares(areas, true);
        record[kAreaGap] = uint4(asuint(gap), 0u);
        *entry_ = { uint(p.x) | uint(p.y) << 16u, (base / 16u + 1u) | kByArea, packHalf2(ow.r, ow.g), packHalf2(ow.b, ow.w), packHalf2(s4.r, s4.g), packHalf2(s4.b, s4.w), 0u, 0u };
    }
}
