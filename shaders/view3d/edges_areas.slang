// How much of a pixel each surface has, as shares of the 64 places that curves use too (coverage2d's sample_layout.h).
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "edges.slang"

static const float kKey = 0.97;   // triangles of one draw whose planes' normals agree so far, and whose depths agree, are one surface
static const float kReach = 3.0;  // to so many pixels' sides
static const float kTie = 0.02;   // and what is nearer to each other than this share of one is in front as the raster has it
static const float kSame = 1e-5;  // nearer than this share of its depth it is in one plane, where the later drawn is in front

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
// Of a pixel's side at this depth of the raster, how much depth the raster has.
float sideOf(float z) { return g.frame->perspective != 0.0 ? g.frame->pixel * max(z - g.frame->depth.x, 0.0) : g.frame->pixel * abs(g.frame->depth.y); }

struct Slot {
    uint2 places;
    uint id, draw, most;  // the triangle that has most of it, and how many places
    float3 z, way;
};
static const uint kSlots = 5u;
static const uint kFew = 16u;  // triangles that one thread takes; what has more goes to csCrowd, or the others would wait for it

// Which of sixteen of a tile's triangles, from `from` on, touch a pixel of it. Looked at together: one after another, each
// would wait for memory.
uint touching(EdgePixel t, uint from, uint pixel) {
    const uint count = countOf(t);
    if (from >= count) return 0u;
    uint* word = (uint*)(touches() + t.first + from) + (pixel >> 5u);
    const uint most = min(count - from, 16u);
    uint found = 0u;
    [ForceUnroll] for (uint i = 0; i < 16; ++i) found |= (word[2u * min(i, most - 1u)] >> (pixel & 31u) & 1u) << i;
    return found & ((1u << most) - 1u);
}

// Which of two surfaces the pixel's samples show in the places that have both: 1 the first, 2 the second.
uint shown(int2 p, uint first, uint second, uint2 both) {
    uint id[4], out = 0u;
    seenAt(p, id);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        if (id[s] == 0u || !has2(both, sampleAt(s))) continue;
        const uint draw = drawOf(g.shaded, id[s]);
        out |= draw == first ? 1u : draw == second ? 2u : 0u;
    }
    return out;
}

// The pixel's surfaces, or that there are more than fit.
bool surfaces(int2 p, EdgePixel t, out Slot e[kSlots], out bool leave) {
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) e[j].places = 0u, e[j].id = 0u, e[j].draw = ~0u, e[j].most = 0u, e[j].z = 0.0, e[j].way = 0.0;
    leave = false;
    const uint2 at = uint2(p) & 7u;
    const uint pixel = at.x + 8u * at.y;
    const float3 here = float3(float2(at), 1.0), middle = float3(float2(at) + 0.5, 1.0);
    uint4 todo = 0u;  // of the tile's first 128
    [ForceUnroll] for (uint k = 0; k < 8; ++k) todo[k >> 1u] |= touching(t, 16u * k, pixel) << (16u * (k & 1u));
    uint many = count2(todo.xy) + count2(todo.zw);
    for (uint k = 128u; k < (countOf(t)) && many <= kFew; k += 16u) many += touching(t, k, pixel) != 0u ? kFew + 1u : 0u;
    if (many > kFew) return false;
    while (any(todo != 0u)) {
        const uint w = todo.x != 0u ? 0u : todo.y != 0u ? 1u : todo.z != 0u ? 2u : 3u, bits = todo[w];
        const EdgePlane plane = planes()[t.first + 32u * w + firstbitlow(bits)];
        todo[w] = bits & (bits - 1u);
        uint2 m = covered(plane, here);
        if (all(m == 0u)) continue;
        if ((plane.flags & kPlaneLeaves) != 0u) { leave = true; return true; }
        const float3 way = fromOctahedral(plane.flat, 14);
        const float zm = dot(plane.z, middle), side = sideOf(zm);
        const uint most = count2(m);
        uint same = kSlots, free = kSlots;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            if (same == kSlots && e[j].draw == plane.draw && dot(e[j].way, way) > kKey && abs(dot(e[j].z, middle) - zm) < kReach * side) { same = j; continue; }
            const uint2 both = e[j].places & m;
            if (any(both != 0u)) {
                const float3 d = plane.z - e[j].z;
                const float d0 = dot(d, here), low = d0 + min(d.x, 0.0) + min(d.y, 0.0), high = d0 + max(d.x, 0.0) + max(d.y, 0.0);
                uint2 nearer;
                uint by = 0u;
                if (max(abs(low), abs(high)) < kTie * side && e[j].draw != plane.draw) by = shown(p, plane.draw, e[j].draw, both);
                if (by == 1u || by == 2u) nearer = by == 1u ? ~0u : 0u;
                else if (max(abs(low), abs(high)) < kSame * zm) nearer = plane.id > e[j].id ? ~0u : 0u;
                else if (low > 0.0) nearer = ~0u;
                else if (high < 0.0) nearer = 0u;
                else if (plane.id > e[j].id) nearer = halfPlane(d.x, d.y, d0);
                else nearer = ~halfPlane(-d.x, -d.y, -d0);
                m &= ~(both & ~nearer), e[j].places &= ~(both & nearer);
            }
            if (all(e[j].places == 0u)) free = min(free, j), e[j].draw = ~0u;
        }
        if (all(m == 0u)) continue;
        const uint to = same != kSlots ? same : free;
        if (to == kSlots) return false;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
            if (j == to) {
                e[j].places |= m;
                if (same == kSlots || most > e[j].most) e[j].id = plane.id, e[j].draw = plane.draw, e[j].most = most, e[j].z = plane.z, e[j].way = way;
            }
    }
    return true;
}
// Whether all of a pixel's samples see this draw: with one surface in the pixel, that is what it shows already.
bool allSee(int2 p, uint draw) {
    uint id[4];
    seenAt(p, id);
    bool all4 = true;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) all4 = all4 && id[s] != 0u && drawOf(g.shaded, id[s]) == draw;
    return all4;
}

// Where the shares of a group's pixels lie: one addition for all of them.
groupshared uint groupShares[64];
groupshared uint groupFirst;

[shader("compute")]
[numthreads(64, 1, 1)]
void csAreas(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    const bool some = n < min(g.pixels->count, g.frame->pixels);
    Slot e[kSlots];
    uint count = 0u;
    int2 p = 0;
    if (some) {
        const EdgePixel t = openPixels()[n];
        p = int2(t.at & 0xffffu, t.at >> 16u);
        bool leave;
        if ((t.count & kEdgeCut) != 0u) {
            // What it sees may have holes, through which the background would show: it stays as the samples have it.
        } else if (!surfaces(p, t, e, leave)) {
            crowdedOf(g.parts, g.frame->pixels)[listed((EdgeList*)g.counts, 1u, 1u)] = n;
        } else if (!leave) {
            // What none covers is the background's, if a sample round the pixel sees that; else a crack, and the largest's.
            uint2 none = ~0u;
            uint big = 0u, best = 0u, draw = ~0u;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                none &= ~e[j].places;
                const uint has = count2(e[j].places);
                if (has > best) best = has, big = j, draw = e[j].draw;
                count += has != 0u ? 1u : 0u;
            }
            const bool sky = any(none != 0u) && (t.count & kEdgeSky) != 0u;
            if (any(none != 0u) && !sky) [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == big) e[j].places |= none;
            if (count == 1u && !sky && allSee(p, draw)) count = 0u;
            if ((g.frame->thin & 4u) != 0u) count = 0u;
        }
    }
    groupShares[lane] = count;
    GroupMemoryBarrierWithGroupSync();
    uint before = 0u, all64 = 0u;
    [ForceUnroll] for (uint k = 0; k < 64; ++k) {
        const uint c = groupShares[k];
        before += k < lane ? c : 0u, all64 += c;
    }
    if (lane == 0u) {
        uint first = 0u;
        if (all64 != 0u) InterlockedAdd(g.parts->shares, all64, first);
        groupFirst = first;
    }
    GroupMemoryBarrierWithGroupSync();
    const bool fits = groupFirst + all64 <= g.frame->shares;  // or the frame is drawn again
    uint at = groupFirst + before;
    if (some) partsOf(g.parts)[n] = fits && count != 0u ? at | count << 28u : 0u;
    if (!fits || count == 0u) return;  // one that stays as it is has no room
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels);
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j)
        if (any(e[j].places != 0u)) shares[at++] = {e[j].id, 0u, e[j].places};
}

// A pixel with many triangles, by a group of its own: a thread takes every 64th of them and leaves each place the depth of
// the nearest, and a second look finds whose it is.
static const uint kSurfaces = 8u;
groupshared uint groupNear[64], groupId[64], groupLeft[2], groupPlaces[kSurfaces][2];
groupshared uint groupWay[64], groupDraw[64], groupNamed[kSurfaces];
groupshared int groupSum[kSurfaces][3];
groupshared uint groupLeave;
float depthAt(float3 z, int2 at, uint place) { return dot(z, float3(float2(at) + placeAt(place), 1.0)); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csCrowd(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint which = gid.y * kEdgeRow + gid.x;
    const bool some = which < min(g.counts->crowd.count, g.frame->pixels);
    EdgePixel t = {};
    int2 p = 0;
    uint n = 0u;
    if (some) {
        n = crowdedOf(g.parts, g.frame->pixels)[which];
        t = openPixels()[n];
        p = int2(t.at & 0xffffu, t.at >> 16u);
    }
    const uint many = countOf(t);
    const int2 at = p & 7;
    const uint bit = uint(at.x + 8 * at.y);
    groupNear[lane] = 0u, groupId[lane] = 0u;
    if (lane == 0u) groupLeave = 0u;
    if (lane < 2u) groupLeft[lane] = 0u;
    if (lane < kSurfaces) groupPlaces[lane][0] = 0u, groupPlaces[lane][1] = 0u, groupNamed[lane] = 0u, groupSum[lane][0] = 0, groupSum[lane][1] = 0, groupSum[lane][2] = 0;
    GroupMemoryBarrierWithGroupSync();
    [ForceUnroll] for (uint look = 0; look < 2; ++look) {
        for (uint k = lane; k < many; k += 64u) {
            if (!has2(touches()[t.first + k], bit)) continue;
            const EdgePlane plane = planes()[t.first + k];
            uint2 m = covered(plane, float3(float2(at), 1.0));
            if (any(m != 0u) && (plane.flags & kPlaneLeaves) != 0u) InterlockedOr(groupLeave, 1u);
            while (any(m != 0u)) {
                const uint i = m.x != 0u ? firstbitlow(m.x) : 32u + firstbitlow(m.y);
                if (m.x != 0u) m.x &= m.x - 1u; else m.y &= m.y - 1u;
                const float z = max(depthAt(plane.z, at, i), 1e-30);
                if (look == 0u) InterlockedMax(groupNear[i], asuint(z));
                else if (z >= asfloat(groupNear[i]) * (1.0 - kSame)) InterlockedMax(groupId[i], plane.id);  // in one plane the later drawn
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    // From here on by place: whose it is, and which way that faces there.
    uint id = groupId[lane];
    const bool sky = some && (t.count & kEdgeSky) != 0u;
    if (some && id == 0u && !sky) {  // a crack: the nearest sample's
        uint own[4];
        seenAt(p, own);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if (has2(kQuarters[s], lane)) id = own[s];
    }
    float3 normal = 0.0;
    uint draw = ~0u;
    if (id != 0u) {
        const Chunk chunk = chunkOf(g.shaded, id);
        const Placed place = placeOf(chunk);
        const Corners c = cornersOf(id, chunk, place);
        float3 w = max(c.shares(float2(p) + placeAt(lane), pictureSize()), 0.0);
        w /= max(w.x + w.y + w.z, 1e-30);
        normal = normalize(place.normal(c.normal(w)));
        draw = chunk.draw;
    }
    groupId[lane] = id, groupDraw[lane] = draw, groupWay[lane] = octahedral(normal, 16);
    if (id != 0u) InterlockedOr(groupLeft[lane >> 5u], 1u << (lane & 31u));
    // One surface after another: the first place that is left names one, and all that are of it say so together.
    bool mine = id != 0u;
    uint count = 0u;
    for (uint r = 0; r < kSurfaces; ++r) {
        GroupMemoryBarrierWithGroupSync();
        const uint2 left = uint2(groupLeft[0], groupLeft[1]);
        GroupMemoryBarrierWithGroupSync();
        if (all(left == 0u)) break;
        const uint first = left.x != 0u ? firstbitlow(left.x) : 32u + firstbitlow(left.y);
        count = r + 1u;
        if (lane == 0u) groupNamed[r] = groupId[first];
        if (mine && (id == groupId[first] || (draw == groupDraw[first] && dot(normal, fromOctahedral(groupWay[first], 16)) > 0.9) || r == kSurfaces - 1u)) {
            mine = false;
            InterlockedAnd(groupLeft[lane >> 5u], ~(1u << (lane & 31u)));
            InterlockedOr(groupPlaces[r][lane >> 5u], 1u << (lane & 31u));
            [ForceUnroll] for (uint c = 0; c < 3; ++c) InterlockedAdd(groupSum[r][c], int(normal[c] * 1024.0));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (groupLeave != 0u || (g.frame->thin & 2u) != 0u) count = 0u;
    if (lane == 0u) {
        uint first = 0u;
        if (count != 0u) InterlockedAdd(g.parts->shares, count, first);
        if (first + count > g.frame->shares) count = 0u;
        if (count != 0u) partsOf(g.parts)[n] = first | count << 28u;
        EdgeShare* shares = sharesOf(g.parts, g.frame->pixels);
        for (uint r = 0; r < count; ++r) {
            const float3 sum = float3(groupSum[r][0], groupSum[r][1], groupSum[r][2]);
            shares[first + r] = {groupNamed[r], any(sum != 0.0) ? octahedral(normalize(sum), 16) : 0u, uint2(groupPlaces[r][0], groupPlaces[r][1])};
        }
    }
}
