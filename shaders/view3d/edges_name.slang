// The triangles that an open tile's pixels may show: those that its samples and the pixels' round it see, and those across
// their sides, which close the cracks that samples leave. Then their sides over the tile, once for all of its pixels, and
// which of them touch each pixel.
//
// Whatever the threads do first, a tile names the same triangles in the same order, so that the picture is the same: of two
// numbers that want one place of the table the greater has it and the other goes on, whichever came first.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#define VIEW_CARDS  // whose numbers a view has too
#include "shade.slang"
#include "edges.slang"
#include "edges_plane.slang"

// The most that a tile names: one with more in reach stays as the samples have it. What a group shares is small on purpose,
// since a card runs as many groups at once as have room for it. Then the triangles across the sides of those that were named
// across a side: the samples of a thin bar see one here and one there, but a tile that has many already needs none.
static const uint kMost = 256u, kAgain = 128u;
static const uint kTable = 512u, kEach = kTable / 64u;
static const uint kHeld = 16u;    // of a pixel's triangles, those that a thread holds while it counts them
groupshared uint groupTable[kTable];
groupshared uint groupFull[64];   // of sixteen places of it each, those that are taken
groupshared uint groupNamed[kMost];
groupshared uint groupCount, groupPlanes, groupPixels, groupAll, groupTouches;
groupshared uint groupSeen[400];  // what the samples of the tile's pixels and of those round them see, four by four
groupshared uint groupOpen[2];
groupshared uint2 groupTouch[kMost];
groupshared uint groupMany[64];
struct Being { float3 z; uint draw, flat; };
groupshared Being groupBeing[kMost];
static const uint kLeaves = ~0u - 1u;

void name(uint id) {
    uint h = id * 2654435761u >> 23u;
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        uint was;
        InterlockedMax(groupTable[h], id, was);
        if (was == id) return;
        if (was == 0u) {
            InterlockedAdd(groupCount, 1u);
            return;
        }
        id = min(id, was);
        if ((k & 7u) == 7u && groupCount > kMost) return;  // they are left out whatever comes
    }
}
bool isNamed(uint id) {
    uint h = id * 2654435761u >> 23u;
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        const uint its = groupTable[h];
        if (its <= id) return its == id;
    }
    return false;
}
// The table's numbers, one after another.
void listNamed(uint lane) {
    uint full = 0u;
    [ForceUnroll] for (uint j = 0; j < kEach; ++j) full |= (groupTable[kEach * lane + j] != 0u ? 1u : 0u) << j;
    groupFull[lane] = full;
    GroupMemoryBarrierWithGroupSync();
    uint n = 0u;
    for (uint k = 0; k < lane; ++k) n += countbits(groupFull[k]);
    for (; full != 0u; full &= full - 1u) groupNamed[n++] = groupTable[kEach * lane + firstbitlow(full)];
    GroupMemoryBarrierWithGroupSync();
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
// Of those of a pixel's samples and the nearest ones round it that see nothing opaque, whether there is one.
static const int kNear[16] = {0, 1, 2, 3, -4 + 1, -4 + 3, 4 + 0, 4 + 2, -40 + 2, -40 + 3, 40 + 0, 40 + 1, -44 + 3, -36 + 2, 36 + 1, 44 + 0};
static const uint kOutside = ~0u;

[shader("compute")]
[numthreads(64, 1, 1)]
void csName(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    const bool some = entry < g.open->count;
    EdgeTile tile = {};
    if (some) tile = openTiles()[entry];
    const int2 corner = cornerOf(tile.tile);
    [ForceUnroll] for (uint k = 0; k < kEach; ++k) groupTable[lane * kEach + k] = 0u;
    for (uint i = lane; i < 100u; i += 64u) {
        const int2 q = ringed(i), p = corner + q;
        uint id[4] = {kOutside, kOutside, kOutside, kOutside};
        if (some && has(p) && beside(tile.open, q)) seenAt(p, id);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) groupSeen[4u * i + s] = id[s];
    }
    if (lane < 2u) groupOpen[lane] = 0u;
    if (lane == 0u) groupCount = 0u;
    GroupMemoryBarrierWithGroupSync();
    // A pixel stays open where its samples and the nearest ones round it see more than one triangle.
    const int own = 4 * int((lane & 7u) + 1u + 10u * ((lane >> 3u) + 1u));
    bool sky = false;
    if (has2(tile.open, lane) && groupSeen[own] != kOutside) {
        bool more = false;
        const uint first = groupSeen[own];
        [ForceUnroll] for (uint k = 0; k < 16; ++k) {
            const uint id = groupSeen[own + kNear[k]];
            more = more || (id != first && id != kOutside);
        }
        [ForceUnroll] for (int y = -1; y < 2; ++y) [ForceUnroll] for (int x = -1; x < 2; ++x) [ForceUnroll] for (int s = 0; s < 4; ++s)
            sky = sky || groupSeen[own + 4 * (x + 10 * y) + s] == 0u;
        if (more) InterlockedOr(groupOpen[lane >> 5u], 1u << (lane & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 open = uint2(groupOpen[0], groupOpen[1]);
    for (uint i = lane; i < 100u; i += 64u) {
        if (!beside(open, ringed(i))) continue;
        uint last = 0u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const uint id = groupSeen[4u * i + s];
            if (id != 0u && id != kOutside && id != last) name(id), last = id;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint seen = groupCount;
    bool cut = seen > kMost;
    GroupMemoryBarrierWithGroupSync();  // before any names more
    if (cut) seen = 0u;
    else listNamed(lane);
    bool whole = false;  // no neighbour is missing
    for (uint step = 0; step < 2 && !cut; ++step) {
        for (uint k = lane; k < seen; k += 64u) {
            const uint id = groupNamed[k];
            const Numbered n = numbered(id);
            if (!hasSides(n.chunk)) continue;
            const uint3 three = beside(id, n);
            name(three.x), name(three.y), name(three.z);
        }
        GroupMemoryBarrierWithGroupSync();
        const uint now = groupCount;
        GroupMemoryBarrierWithGroupSync();
        if (now > kMost) {
            // Too many: a tile does without the second step's, and without the first's it would have holes. The table
            // has only what is named again, for those who ask it.
            cut = step == 0u;
            if (lane == 0u) groupCount = 0u;
            [ForceUnroll] for (uint k = 0; k < kEach; ++k) groupTable[lane * kEach + k] = 0u;
            GroupMemoryBarrierWithGroupSync();
            for (uint k = lane; k < seen; k += 64u) name(groupNamed[k]);
            GroupMemoryBarrierWithGroupSync();
            break;
        }
        whole = now == seen;
        const bool done = whole || now > kAgain;
        seen = now, listNamed(lane);
        if (done) break;
    }

    if (lane == 0u && any(open != 0u)) {
        uint first;
        InterlockedAdd(named()->triangles, seen, first);
        groupPlanes = first + seen > g.frame->triangles ? ~0u : first;  // the frame is drawn again with room for them
        if (cut) InterlockedAdd(named()->cut, 1u);
    }
    if (lane < 2u) groupOpen[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(open == 0u)) return;
    const uint first = groupPlanes;
    for (uint k = lane; k < seen; k += 64u) {
        SetUp t = setUp(groupNamed[k], corner);
        const uint2 touch = t.touch & open;
        groupTouch[k] = touch;
        if (all(touch == 0u)) continue;
        if (!whole) {
            const uint3 three = beside(groupNamed[k], numbered(groupNamed[k]));
            [ForceUnroll] for (uint s = 0; s < 3; ++s)
                if (!isNamed(three[s])) {
                    const SetUp u = setUp(three[s], corner);
                    if (any(u.touch != 0u) && u.front == t.front) t.plane.flags |= kPlaneOpen << s;
                }
        }
        if (first != ~0u) planes()[first + k] = t.plane;
        groupBeing[k] = {t.plane.z, (t.plane.flags & kPlaneLeaves) != 0u ? kLeaves : t.plane.draw, t.plane.flat};
    }
    GroupMemoryBarrierWithGroupSync();
    // A pixel that only one surface touches is as its samples have it, and one with a picture that has holes is left so.
    uint held[kHeld], many = 0u;
    if (has2(open, lane)) {
        bool more = sky, leave = cut;
        Being one;
        float z = 0.0, near = 0.0;
        float3 way = 0.0;
        const float3 middle = float3(float2(lane & 7u, lane >> 3u) + 0.5, 1.0);
        for (uint k = 0; k < seen; ++k) {
            if ((groupTouch[k][lane >> 5u] >> (lane & 31u) & 1u) == 0u) continue;
            const Being b = groupBeing[k];
            leave = leave || b.draw == kLeaves;
            const float its = dot(b.z, middle);
            const float3 its_way = fromOctahedral(b.flat, 14);
            if (many == 0u) one = b, z = its, way = its_way, near = kReach * sideOf(z);
            else more = more || b.draw != one.draw || dot(way, its_way) <= kKey || abs(z - its) >= near;
            if (many < kHeld) held[many] = k;
            ++many;
        }
        if (!more || leave || many == 0u) many = 0u;
        else InterlockedOr(groupOpen[lane >> 5u], 1u << (lane & 31u));
    }
    groupMany[lane] = many;
    GroupMemoryBarrierWithGroupSync();
    const uint2 kept = uint2(groupOpen[0], groupOpen[1]);
    uint before = 0u, all64 = 0u;
    [ForceUnroll] for (uint k = 0; k < 64; ++k) {
        const uint n = groupMany[k];
        before += k < lane ? n : 0u, all64 += n;
    }
    if (lane == 0u && any(kept != 0u)) {
        uint at;
        const uint more = (all64 + kTouches - 1u) / kTouches;
        InterlockedAdd(named()->triangles, more, at);
        groupTouches = first == ~0u || at + more > g.frame->triangles ? ~0u : at * kTouches;
        groupPixels = listed(g.pixels, count2(kept), 64u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!has2(kept, lane)) return;
    const bool fits = groupTouches != ~0u;
    const uint to = groupTouches + before;
    if (fits) {
        for (uint k = 0; k < min(many, kHeld); ++k) g.triangles[to + k] = first + held[k];
        if (many > kHeld) {
            uint n = kHeld;
            for (uint k = held[kHeld - 1u] + 1u; k < seen; ++k)
                if ((groupTouch[k][lane >> 5u] >> (lane & 31u) & 1u) != 0u) g.triangles[to + n++] = first + k;
        }
    }
    const uint n = groupPixels + rank2(kept, lane);
    if (n >= g.frame->pixels) return;
    const int2 p = corner + int2(lane & 7u, lane >> 3u);
    openPixels()[n] = {uint(p.x) | uint(p.y) << 16u, to, (fits ? many : 0u) | (sky ? kEdgeSky : 0u), 0u};
}
