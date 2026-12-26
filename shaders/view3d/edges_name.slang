// The triangles that an open tile's pixels may show: those that its samples and the pixels' round it see, and from them on
// across every side that passes through an open pixel, until none is left. Samples miss what is narrow, and at a round thing's
// rim many triangles lie in one pixel; but what is seen in part is joined to what isn't. Then which of them touch each pixel.
//
// The threads name in any order, so each step's are put in the order of their numbers: a tile then names the same triangles
// in the same order every time, and its picture is the same.
//
// bind.py makes two kernels of this. The first has little memory that a group shares, since a card runs as many groups at
// once as have room for it; the few tiles with more triangles it leaves to the second (EDGES_MANY).
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#define VIEW_CARDS  // whose numbers a view has too
#include "shade.slang"
#include "edges.slang"
#include "edges_plane.slang"

// The most that a tile names.
#ifdef EDGES_MANY
static const uint kMost = 448u, kTable = 1024u, kHash = 22u, kLanes = 128u;
EdgeList* these() { return g.many; }
#else
static const uint kMost = 96u, kTable = 256u, kHash = 24u, kLanes = 64u;
EdgeList* these() { return g.open; }
#endif
static const uint kSteps = 6u;   // from what the samples see to a rim
static const uint kEach = kTable / kLanes, kBlocks = kMost / 32u;
static const uint kAsked = 400u;  // the samples of the tile's pixels and of those round them, four by four
static const uint kMemory = 6u * kMost > kAsked ? 6u * kMost : kAsked;
groupshared uint groupTable[kTable];
groupshared uint groupFrom[kTable / 16u];  // two bits for each place of it: whether to go on from it if it faces the eye, and if it doesn't
groupshared uint groupFresh[kMost];        // the step's as they come, and
groupshared uint groupNamed[kMost];        // all in order
groupshared uint groupMemory[kMemory];     // first what the samples see, and then of each triangle a Being
groupshared uint groupCount, groupPlanes, groupPixels, groupAll, groupTouches;
groupshared uint groupOpen[2];

// What a triangle is to the pixels of its tile: which it touches, and enough of its plane to tell whether it's of one surface
// with another.
struct Being {
    uint2 touch;
    uint kind;    // the draw's last sixteen bits and a rough normal, or kLeaves
    float z;      // the raster's depth in the tile's middle, and
    uint slopes;  // how it changes, in pixels' sides and halves
    uint at;      // where its EdgePlane is
};
static const uint kLeaves = ~0u;
void keep(uint k, Being b) {
    groupMemory[6u * k] = b.touch.x, groupMemory[6u * k + 1u] = b.touch.y, groupMemory[6u * k + 2u] = b.kind, groupMemory[6u * k + 3u] = asuint(b.z), groupMemory[6u * k + 4u] = b.slopes, groupMemory[6u * k + 5u] = b.at;
}

static const uint kFront = 1u, kBack = 2u;
void name(uint id, uint from) {
    uint h = id * 2654435761u >> kHash;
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
// How it was named: 0 if it wasn't.
uint fromOf(uint id) {
    uint h = id * 2654435761u >> kHash;
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        const uint its = groupTable[h];
        if (its == id) return groupFrom[h >> 4u] >> (2u * (h & 15u)) & 3u;
        if (its == 0u) break;
    }
    return 0u;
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
    const uint row = (2u << to) - (1u << from);
    uint any3 = 0u;
    [ForceUnroll] for (int k = -1; k < 2; ++k) {
        const int y = q.y + k;
        if (y >= 0 && y < 8) any3 |= open[uint(y) >> 2u] >> (8u * (uint(y) & 3u));
    }
    return (any3 & row) != 0u;
}
int2 ringed(uint i) { return int2(i % 10u, i / 10u) - 1; }
// Of a pixel's samples and the nearest ones round it, where they are from its first.
static const int kNear[16] = {0, 1, 2, 3, -4 + 1, -4 + 3, 4 + 0, 4 + 2, -40 + 2, -40 + 3, 40 + 0, 40 + 1, -44 + 3, -36 + 2, 36 + 1, 44 + 0};
static const uint kOutside = ~0u;

[shader("compute")]
[numthreads(kLanes, 1, 1)]
void csName(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    const bool some = entry < these()->count;
    EdgeTile tile = {};
    if (some) tile = ((EdgeTile*)(these() + 1))[entry];
    const int2 corner = cornerOf(tile.tile);
    [ForceUnroll] for (uint k = 0; k < kEach; ++k) groupTable[lane * kEach + k] = 0u;
    if (lane < kTable / 16u) groupFrom[lane] = 0u;
    for (uint i = lane; i < 100u; i += kLanes) {
        const int2 q = ringed(i), p = corner + q;
        uint id[4] = {kOutside, kOutside, kOutside, kOutside};
        if (some && has(p) && beside(tile.open, q)) seenAt(p, id);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) groupMemory[4u * i + s] = id[s];
    }
    if (lane < 2u) groupOpen[lane] = 0u;
    if (lane == 0u) groupCount = 0u, groupTouches = 0u;
    GroupMemoryBarrierWithGroupSync();
    // A pixel stays open where its samples and the nearest ones round it see more than one triangle.
    const int own = 4 * int((lane & 7u) + 1u + 10u * ((lane >> 3u & 7u) + 1u));
    const bool pixel = lane < 64u && has2(tile.open, lane & 63u);
    bool sky = false;
    if (pixel && groupMemory[own] != kOutside) {
        bool more = false;
        const uint first = groupMemory[own];
        [ForceUnroll] for (uint k = 0; k < 16; ++k) {
            const uint id = groupMemory[own + kNear[k]];
            more = more || (id != first && id != kOutside);
        }
        [ForceUnroll] for (int y = -1; y < 2; ++y) [ForceUnroll] for (int x = -1; x < 2; ++x) [ForceUnroll] for (int s = 0; s < 4; ++s)
            sky = sky || groupMemory[own + 4 * (x + 10 * y) + s] == 0u;
        if (more) InterlockedOr(groupOpen[lane >> 5u], 1u << (lane & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 open = uint2(groupOpen[0], groupOpen[1]);
    if (all(open == 0u)) return;
    for (uint i = lane; i < 100u; i += kLanes) {
        if (!beside(open, ringed(i))) continue;
        uint last = 0u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const uint id = groupMemory[4u * i + s];
            if (id != 0u && id != kOutside && id != last) name(id, kFront | kBack), last = id;
        }
    }
    uint from = 0u, seen = 0u;
    bool over = false;
    [loop] for (uint step = 0; step < 1u + kSteps; ++step) {
        GroupMemoryBarrierWithGroupSync();
        const uint now = groupCount;
        if (now == seen) break;
        over = now > kMost || step == kSteps;
        if (over) break;
        from = seen, seen = now;
        for (uint i = from + lane; i < seen; i += kLanes) {
            const uint id = groupFresh[i];
            uint rank = from;
            for (uint j = from; j < seen; ++j) rank += groupFresh[j] < id ? 1u : 0u;
            groupNamed[rank] = id;
        }
        if (lane == 0u) {
            uint first;
            InterlockedAdd(named()->triangles, seen - from, first);
            groupPlanes = first + (seen - from) > g.frame->triangles ? ~0u : first;  // the frame is drawn again with room for them
        }
        GroupMemoryBarrierWithGroupSync();
        const uint first = groupPlanes;
        for (uint k = from + lane; k < seen; k += kLanes) {
            const uint id = groupNamed[k];
            const Numbered n = numbered(id);
            const SetUp t = setUp(id, n, corner);
            const uint2 touch = t.touch & open;
            Being b = {touch, 0u, 0.0, 0u, first == ~0u ? ~0u : first + (k - from)};
            if (any(touch != 0u)) {
                b.kind = (t.plane.flags & kPlaneLeaves) != 0u ? kLeaves : t.plane.draw << 16u | octahedral(fromOctahedral(t.plane.flat, 14), 8);
                b.z = dot(t.plane.z, float3(4.0, 4.0, 1.0));
                b.slopes = packHalf2(t.plane.z.x / g.frame->pixel, t.plane.z.y / g.frame->pixel);
                if (first != ~0u) planes()[b.at] = t.plane;
                // Beyond a fold lies what is hidden, unless a sample sees it.
                const uint faces = t.front ? kFront : kBack;
                if (hasSides(n.chunk) && (fromOf(id) & faces) != 0u) {
                    const uint3 three = beside(id, n);
                    uint last = 0u;
                    [ForceUnroll] for (uint s = 0; s < 3; ++s) {
                        if (!passes(sideAt(t.plane, s), touch)) continue;
                        if (three[s] == id) last |= kPlaneLast << s;
                        else name(three[s], faces);
                    }
                    if (last != 0u && first != ~0u) planes()[b.at].flags = t.plane.flags | last;
                }
            }
            keep(k, b);
        }
    }
    if (over) {
#ifndef EDGES_MANY
        if (lane == 0u) ((EdgeTile*)(g.many + 1))[listed(g.many, 1u, 1u)] = tile;
        return;
#else
        if (seen == 0u) {  // the samples alone see too many: it stays as they have it
            if (lane == 0u) InterlockedAdd(named()->cut, 1u);
            return;
        }
        // The last step's were too many. The table keeps what is named, and a triangle beside which one is missing says so.
        GroupMemoryBarrierWithGroupSync();
        if (lane == 0u) groupCount = 0u;
        [ForceUnroll] for (uint k = 0; k < kEach; ++k) groupTable[lane * kEach + k] = 0u;
        GroupMemoryBarrierWithGroupSync();
        for (uint k = lane; k < seen; k += kLanes) name(groupNamed[k], kFront);
        GroupMemoryBarrierWithGroupSync();
        for (uint k = from + lane; k < seen; k += kLanes) {
            const uint2 touch = uint2(groupMemory[6u * k], groupMemory[6u * k + 1u]);
            const uint id = groupNamed[k], at = groupMemory[6u * k + 5u];
            const Numbered n = numbered(id);
            if (all(touch == 0u) || at == ~0u || !hasSides(n.chunk)) continue;
            const EdgePlane plane = planes()[at];
            const uint3 three = beside(id, n);
            const bool front = frontOf(id, corner);
            uint ends = 0u;
            [ForceUnroll] for (uint s = 0; s < 3; ++s)
                if (passes(sideAt(plane, s), touch) && fromOf(three[s]) == 0u && frontOf(three[s], corner) == front) ends |= kPlaneOpen << s;
            if (ends != 0u) planes()[at].flags = plane.flags | ends;
        }
#endif
    }
    if (lane < 2u) groupOpen[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    // Which of them touch the pixel. One that only one surface touches is as its samples have it, and one with a picture that
    // has holes is left so.
    uint mask[kBlocks], many = 0u;
    [ForceUnroll] for (uint b = 0; b < kBlocks; ++b) mask[b] = 0u;
    if (pixel && has2(open, lane & 63u)) {
        bool more = sky, leave = false;
        uint one = 0u;
        float z = 0.0, near = 0.0;
        float3 way = 0.0;
        const float2 off = float2(lane & 7u, lane >> 3u) - 3.5;
        for (uint b = 0; b < kBlocks && 32u * b < seen; ++b) {
            uint its = 0u;
            const uint last = min(seen - 32u * b, 32u);
            for (uint j = 0; j < last; ++j) its |= (groupMemory[6u * (32u * b + j) + (lane >> 5u & 1u)] >> (lane & 31u) & 1u) << j;
            mask[b] = its;
            many += countbits(its);
            for (; its != 0u && !(more && leave); its &= its - 1u) {
                const uint at = 6u * (32u * b + firstbitlow(its)), kind = groupMemory[at + 2u];
                leave = leave || kind == kLeaves;
                const float there = asfloat(groupMemory[at + 3u]) + g.frame->pixel * dot(unpackHalf2(groupMemory[at + 4u]), off);
                const float3 faces = fromOctahedral(kind & 0xffffu, 8);
                if (near == 0.0) one = kind, z = there, way = faces, near = kReach * sideOf(z) + 1e-30;
                else more = more || (kind ^ one) >> 16u != 0u || dot(way, faces) <= kKey || abs(z - there) >= near;
            }
        }
        if (!more || leave) many = 0u;
    }
    uint before = 0u;
    if (many != 0u) InterlockedOr(groupOpen[lane >> 5u], 1u << (lane & 31u)), InterlockedAdd(groupTouches, many, before);
    GroupMemoryBarrierWithGroupSync();
    const uint2 kept = uint2(groupOpen[0], groupOpen[1]);
    if (lane == 0u && any(kept != 0u)) {
        uint at;
        const uint more = (groupTouches + kTouches - 1u) / kTouches;
        InterlockedAdd(named()->triangles, more, at);
        groupAll = at + more > g.frame->triangles ? ~0u : at * kTouches;
        groupPixels = listed(g.pixels, count2(kept), 64u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (many == 0u) return;
    const bool fits = groupAll != ~0u;
    const uint to = groupAll + before;
    if (fits) {
        uint n = 0u;
        for (uint b = 0; b < kBlocks && 32u * b < seen; ++b)
            for (uint its = mask[b]; its != 0u; its &= its - 1u) g.triangles[to + n++] = groupMemory[6u * (32u * b + firstbitlow(its)) + 5u];
    }
    const uint n = groupPixels + rank2(kept, lane);
    if (n >= g.frame->pixels) return;
    const int2 p = corner + int2(lane & 7u, lane >> 3u);
    openPixels()[n] = {uint(p.x) | uint(p.y) << 16u, to, (fits ? many : 0u) | (sky ? kEdgeSky : 0u), 0u};
}
