// The light of a surface that no sample of the pixel sees: of the nearest sample round it that does. Nothing is lit again, and shaded only what
// no sample near sees, in a view that is shaded by its triangles alone (EDGES_SHADES). A thread for each such surface; what it finds lies
// in the pixel's record until csKeep takes it (edges_keep.slang), so that every pixel lends what its samples see.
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
#include "film_over.slang"

float depthAt(float3 z, float2 at) { return dot(z, float3(at, 1.0)); }
// It is one of the same draw, on the surface's plane, that faces the same way. A narrow bevel lies as near to the face beside it as to itself,
// but to the light it is another surface: where it is seen a few pixels on it has its light from there, and only where it is seen nowhere
// near from the face beside it. A thing as small as a pixel faces every way in it: then the nearest sample that sees the thing at all is nearer
// to the truth than what lies behind.
static const float kLeans = 0.2;  // off that plane by at most this share of the way there: a side of the thing that leans away is another surface
static const float kFaces = 0.95;
// The pixels round one, first the nearest eight and then sixteen.
int2 ringed(uint k) {
    const int ring = k < 8u ? 1 : 2, n = int(k < 8u ? k : k - 8u), side = n / (2 * ring), along = n % (2 * ring) - ring;
    return side == 0 ? int2(along, -ring) : side == 1 ? int2(ring, along) : side == 2 ? int2(-along, ring) : int2(-ring, -along);
}
// Of N pixels from the FIRST on the nearest sample that could lend a surface its light, 4 k + s, or ~0. `turned`: of those that
// face otherwise, and of those that are the draw's and no more.
uint among<let FIRST : uint, let N : uint>(int2 p, EdgeBorrow its, bool sky, float2 middle, inout uint2 turned) {
    uint2 rest = 0u;
    uint best = ~0u;
    float least = 1e9;
    uint id[4 * N];
    [ForceUnroll] for (uint i = 0; i < 4u * N; ++i) id[i] = loadMS(g.ids, inView(p + ringed(FIRST + i / 4u)), int(i % 4u));
    [ForceUnroll] for (uint i = 0; i < 4u * N; ++i) {
        const int2 q = ringed(FIRST + i / 4u);
        if (!has(p + q) || (id[i] == 0u) != sky) continue;
        if (!sky && id[i] != its.id) {
            rest[i >> 5u] |= 1u << (i & 31u);
            continue;
        }
        const float far = distance(float2(q) + kEdgeSamples[i % 4u], middle);
        if (far < least) least = far, best = 4u * FIRST + i;
    }
    // One after another from the nearest on; few are asked, since what lies beside a surface is mostly the surface.
    uint2 past = 0u;
    [loop] for (uint turn = 0; turn < 12u; ++turn) {
        uint at = ~0u;
        float far = least;
        [ForceUnroll] for (uint i = 0; i < 4u * N; ++i) {
            if ((rest[i >> 5u] >> (i & 31u) & 1u) == 0u) continue;
            const float to = distance(float2(ringed(FIRST + i / 4u)) + kEdgeSamples[i % 4u], middle);
            if (to < far) far = to, at = i;
        }
        if (at == ~0u) break;
        rest[at >> 5u] &= ~(1u << (at & 31u));
        const int2 q = ringed(FIRST + at / 4u);
        const uint other = loadMS(g.ids, p + q, int(at % 4u));
        if (any(past == other)) continue;
        past = uint2(other, past.x);
        const TriangleRead r = readOf(other);
        if (r.n.chunk.draw != its.draw) continue;
        const Tri t = over(other, r, p);
        const float2 there = float2(q) + kEdgeSamples[at % 4u];
        const float z = depthAt(t.z, there);
        if (turned.y == ~0u) turned.y = 4u * FIRST + at;
        if (abs(depthAt(its.z, there) - z) > kLeans * far * sideOf(z)) continue;
        if (dot(t.way, fromOctahedral(its.way, 14)) > kFaces) return 4u * FIRST + at;
        if (turned.x == ~0u) turned.x = 4u * FIRST + at;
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
// The light of a surface that the pixel's samples don't see, in their form. False where nobody knows it. `by`: whose it is: a pixel round it
// and its sample, as `among` has them, 96 on the pixel's own, or ~0.
bool lent(int2 p, EdgeBorrow its, bool sky, out uint4 words, out uint by) {
    const float2 middle = middleOf(its.places);
    uint2 turned = ~0u;
    uint whom = among<0, 8>(p, its, sky, middle, turned);
    if (whom == ~0u) whom = among<8, 16>(p, its, sky, middle, turned);
    if (whom == ~0u) whom = turned.x;
    float4 film = 0.0;
    words = 0u, by = ~0u;
    bool known = false;
#ifdef EDGES_SHADES
    if (whom == ~0u) known = shadedThere(p, its.places, sky ? 0u : its.id, words);
#endif
    if (whom == ~0u && !known && its.own == 0u) whom = turned.y;
    if (whom != ~0u || (!known && its.own != 0u)) {
        known = true;
        const int2 q = whom != ~0u ? p + ringed(whom / 4u) : p;
        const uint s = whom != ~0u ? whom % 4u : its.own - 1u;
        words = storedWords(q, s), film = filmAt(q, s);
        by = whom != ~0u ? whom : 96u + s;
    }
    const float4 here = filmAt(p, nearestTo(its.places));
    if (any(film != here)) words = filmOver(fromUnder(words, film), here);
    return known;
}
[shader("compute")]
[numthreads(32, 1, 1)]
void csLend(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = 32u * (gid.y * kEdgeRow + gid.x) + lane, count = g.read->count;
    if (entry == 0u) InterlockedMax(g.counts->asked, count);  // the lists have one room
    if (entry >= min(count, g.frame->pixels)) return;
    const EdgeBorrow its = borrowsOf(g.read)[entry];
    if (its.base == ~0u) return;  // the pool refused its record
    const int2 p = int2(its.at & 0xffffu, its.at >> 16u);
    uint4* record = (uint4*)(g.store + its.base);
    uint4 words;
    uint by = 96u + (max(its.own, 1u) - 1u);
    if ((its.k >> kBorrowSeen & 15u) != 0u) record[its.k & kBorrowK] = storedWords(p, by & 3u);  // which stays the samples' if it can't be shaded
    else {
        if (!lent(p, its, its.id == 0u, words, by)) return;
        record[its.k & kBorrowK] = words;
        uint* known = (uint*)(record + kAreaLent);
        InterlockedOr(known[0], 1u << (its.k & kBorrowK));
    }
    if ((its.k & kBorrowAnew) != 0u && by != ~0u) anewOf(g.write)[listed(g.write, 1u, 64u)] = anewBy(entry, by < 96u ? ringed(by / 4u) : int2(0), by & 3u);
}
