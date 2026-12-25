// The triangles that an open tile's pixels may show: those that its samples and the pixels' round it see, and those across
// their sides, which close the cracks that samples leave. Then their sides over the tile, once for all of its pixels, and
// which of them touch each pixel.
//
// Whatever the threads do first, a tile names the same triangles in the same order, so that the picture is the same: of two
// numbers that want one place of the table the greater has it and the other goes on, whichever came first.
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

// The most that a tile names, and up to how many it names those across the sides of the ones that were named across a side
// too: the samples of a thin bar see one here and one there, but a tile that has many already needs none.
#ifdef EDGES_MANY
static const uint kMost = 448u, kAgain = 128u, kTable = 1024u, kHash = 22u;
EdgeList* these() { return g.many; }
#else
static const uint kMost = 96u, kAgain = 64u, kTable = 256u, kHash = 24u;
EdgeList* these() { return g.open; }
#endif
static const uint kEach = kTable / 64u, kFull = kTable / 32u, kBlocks = kMost / 32u;
static const uint kAsked = 400u;  // the samples of the tile's pixels and of those round them, four by four
static const uint kMemory = 5u * kMost > kAsked ? 5u * kMost : kAsked;
groupshared uint groupTable[kTable];
groupshared uint groupFull[kFull];     // which places of it are taken
groupshared uint groupNamed[kMost];
groupshared uint groupMemory[kMemory]; // first what the samples see, and then of each triangle a Being
groupshared uint groupCount, groupPlanes, groupPixels, groupAll, groupTouches;
groupshared uint groupOpen[2];

// What a triangle is to the pixels of its tile: which it touches, and enough of its plane to tell whether it's of one surface
// with another.
struct Being {
    uint2 touch;
    uint kind;    // the draw's last sixteen bits and a rough normal, or kLeaves
    float z;      // the raster's depth in the tile's middle, and
    uint slopes;  // how it changes, in pixels' sides and halves
};
static const uint kLeaves = ~0u;
void keep(uint k, Being b) {
    groupMemory[5u * k] = b.touch.x, groupMemory[5u * k + 1u] = b.touch.y, groupMemory[5u * k + 2u] = b.kind, groupMemory[5u * k + 3u] = asuint(b.z), groupMemory[5u * k + 4u] = b.slopes;
}

void name(uint id) {
    uint h = id * 2654435761u >> kHash;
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
    uint h = id * 2654435761u >> kHash;
    for (uint k = 0; k < kTable; ++k, h = (h + 1u) & (kTable - 1u)) {
        const uint its = groupTable[h];
        if (its <= id) return its == id;
    }
    return false;
}
// The table's numbers, one after another.
void listNamed(uint lane) {
    if (lane < kFull) {
        uint full = 0u;
        [ForceUnroll] for (uint j = 0; j < 32u; ++j) full |= (groupTable[32u * lane + j] != 0u ? 1u : 0u) << j;
        groupFull[lane] = full;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint from = kEach * lane, word = from >> 5u;
    uint n = 0u;
    for (uint k = 0; k < word; ++k) n += countbits(groupFull[k]);
    uint full = groupFull[word];
    n += countbits(full & ((1u << (from & 31u)) - 1u));
    for (full = full >> (from & 31u) & ((1u << kEach) - 1u); full != 0u; full &= full - 1u) groupNamed[n++] = groupTable[from + firstbitlow(full)];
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
// Of a pixel's samples and the nearest ones round it, where they are from its first.
static const int kNear[16] = {0, 1, 2, 3, -4 + 1, -4 + 3, 4 + 0, 4 + 2, -40 + 2, -40 + 3, 40 + 0, 40 + 1, -44 + 3, -36 + 2, 36 + 1, 44 + 0};
static const uint kOutside = ~0u;

[shader("compute")]
[numthreads(64, 1, 1)]
void csName(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    const bool some = entry < these()->count;
    EdgeTile tile = {};
    if (some) tile = ((EdgeTile*)(these() + 1))[entry];
    const int2 corner = cornerOf(tile.tile);
    [ForceUnroll] for (uint k = 0; k < kEach; ++k) groupTable[lane * kEach + k] = 0u;
    for (uint i = lane; i < 100u; i += 64u) {
        const int2 q = ringed(i), p = corner + q;
        uint id[4] = {kOutside, kOutside, kOutside, kOutside};
        if (some && has(p) && beside(tile.open, q)) seenAt(p, id);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) groupMemory[4u * i + s] = id[s];
    }
    if (lane < 2u) groupOpen[lane] = 0u;
    if (lane == 0u) groupCount = 0u, groupTouches = 0u;
    GroupMemoryBarrierWithGroupSync();
    // A pixel stays open where its samples and the nearest ones round it see more than one triangle.
    const int own = 4 * int((lane & 7u) + 1u + 10u * ((lane >> 3u) + 1u));
    bool sky = false;
    if (has2(tile.open, lane) && groupMemory[own] != kOutside) {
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
    for (uint i = lane; i < 100u; i += 64u) {
        if (!beside(open, ringed(i))) continue;
        uint last = 0u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const uint id = groupMemory[4u * i + s];
            if (id != 0u && id != kOutside && id != last) name(id), last = id;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint seen = groupCount;
    bool cut = seen > kMost;
    if (!cut) listNamed(lane);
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
        if (now > kMost) {
            // Too many: a tile does without the second step's, and without the first's it would have holes. The table
            // has only what is named again, for those who ask it.
            cut = step == 0u;
            if (cut) break;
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
    if (cut) {
        if (lane != 0u) return;
#ifdef EDGES_MANY
        InterlockedAdd(named()->cut, 1u);  // it stays as the samples have it
#else
        ((EdgeTile*)(g.many + 1))[listed(g.many, 1u, 1u)] = tile;
#endif
        return;
    }

    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) {
        uint first;
        InterlockedAdd(named()->triangles, seen, first);
        groupPlanes = first + seen > g.frame->triangles ? ~0u : first;  // the frame is drawn again with room for them
    }
    if (lane < 2u) groupOpen[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint first = groupPlanes;
    for (uint k = lane; k < seen; k += 64u) {
        const uint id = groupNamed[k];
        const Numbered n = numbered(id);
        SetUp t = setUp(id, n, corner);
        const uint2 touch = t.touch & open;
        Being b = {touch, 0u, 0.0, 0u};
        if (any(touch != 0u)) {
            if (!whole && hasSides(n.chunk)) {
                const uint3 three = beside(id, n);
                [ForceUnroll] for (uint s = 0; s < 3; ++s) {
                    const float3 side = s == 0u ? t.plane.c : s == 1u ? t.plane.a : t.plane.b;
                    // Where no pixel of the tile lies beyond the side, it's all one who is there.
                    if (side.z + 8.0 * (min(side.x, 0.0) + min(side.y, 0.0)) < 0.0 && !isNamed(three[s]) && frontOf(three[s], corner) == t.front) t.plane.flags |= kPlaneOpen << s;
                }
            }
            if (first != ~0u) planes()[first + k] = t.plane;
            b.kind = (t.plane.flags & kPlaneLeaves) != 0u ? kLeaves : t.plane.draw << 16u | octahedral(fromOctahedral(t.plane.flat, 14), 8);
            b.z = dot(t.plane.z, float3(4.0, 4.0, 1.0));
            b.slopes = packHalf2(t.plane.z.x / g.frame->pixel, t.plane.z.y / g.frame->pixel);
        }
        keep(k, b);
    }
    GroupMemoryBarrierWithGroupSync();
    // Which of them touch the pixel. One that only one surface touches is as its samples have it, and one with a picture that
    // has holes is left so.
    uint mask[kBlocks], many = 0u;
    [ForceUnroll] for (uint b = 0; b < kBlocks; ++b) mask[b] = 0u;
    if (has2(open, lane)) {
        bool more = sky, leave = false;
        uint one = 0u;
        float z = 0.0, near = 0.0;
        float3 way = 0.0;
        const float2 from = float2(lane & 7u, lane >> 3u) - 3.5;
        for (uint b = 0; b < kBlocks && 32u * b < seen; ++b) {
            uint its = 0u;
            const uint last = min(seen - 32u * b, 32u);
            for (uint j = 0; j < last; ++j) its |= (groupMemory[5u * (32u * b + j) + (lane >> 5u)] >> (lane & 31u) & 1u) << j;
            mask[b] = its;
            many += countbits(its);
            for (; its != 0u && !(more && leave); its &= its - 1u) {
                const uint at = 5u * (32u * b + firstbitlow(its)), kind = groupMemory[at + 2u];
                leave = leave || kind == kLeaves;
                const float there = asfloat(groupMemory[at + 3u]) + g.frame->pixel * dot(unpackHalf2(groupMemory[at + 4u]), from);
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
        groupAll = first == ~0u || at + more > g.frame->triangles ? ~0u : at * kTouches;
        groupPixels = listed(g.pixels, count2(kept), 64u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (many == 0u) return;
    const bool fits = groupAll != ~0u;
    const uint to = groupAll + before;
    if (fits) {
        uint n = 0u;
        for (uint b = 0; b < kBlocks && 32u * b < seen; ++b)
            for (uint its = mask[b]; its != 0u; its &= its - 1u) g.triangles[to + n++] = first + 32u * b + firstbitlow(its);
    }
    const uint n = groupPixels + rank2(kept, lane);
    if (n >= g.frame->pixels) return;
    const int2 p = corner + int2(lane & 7u, lane >> 3u);
    openPixels()[n] = {uint(p.x) | uint(p.y) << 16u, to, (fits ? many : 0u) | (sky ? kEdgeSky : 0u), 0u};
}
