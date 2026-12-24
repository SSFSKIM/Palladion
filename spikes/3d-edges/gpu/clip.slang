// The areas of an edge pixel's surfaces from the triangles themselves: a tile of 8 x 8 takes every triangle that one of its
// samples or of those one pixel round it sees, and those beside them in their mesh (two before and two after each in its list;
// with RING those that share a side with it), and looks at each of the tile's open pixels at the 2D function's 64 places which
// is nearest. A place that none covers shows the background where a sample of the tile does, else what the nearest sample does.
#include "scene.slang"
#include "../../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"
struct Push { Scene* scene; Rest* rest; uint* counter; uint2* open; uint* list; uint2* half; uint capacity, pad; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(0, 0)]] Texture2DMS<uint> ids;
[[vk::binding(1, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outK;
[[vk::binding(2, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outS;
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> outMore;

static const uint kHash = 512, kNamed = 448, kTris = 224, kEntries = 12;
struct Plane { float3 e0, e1, e2, z; };  // a side's worth at a place (x, y) px from the tile's corner: x, y, 1
groupshared uint gHash[kHash];
groupshared uint gNamed[kNamed];
groupshared uint gCount[4];  // named, triangles, whether a sample sees the background, what didn't fit
groupshared Plane gTri[kTris];
groupshared uint3 gWho[kTris];  // number, draw, flat normal

void name(uint id) {
    uint h = id * 2654435761u >> 23;
    for (uint k = 0; k < 24; ++k, h = (h + 1) & (kHash - 1)) {
        uint was;
        InterlockedCompareExchange(gHash[h], 0, id, was);
        if (was == id) return;
        if (was != 0) continue;
        uint n;
        InterlockedAdd(gCount[0], 1, n);
        if (n < kNamed) gNamed[n] = id;
        return;
    }
    InterlockedAdd(gCount[3], 1);
}
void namePixel(int2 p) {
    Scene* s = g.scene;
    if (any(p < 0) || any(p >= int2(s->size))) return;
    uint last = 0;
    bool sky = false;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        const uint id = ids.Load(p, i);
        if (id == 0) sky = true;
        else if (id != last) name(id), last = id;
    }
    if (sky) gCount[2] = 1;
}

// At which of the 64 places a x + b y + c is not below zero, with x and y from the pixel's corner.
uint2 halfPlane(float a, float b, float c) {
#ifdef TABLE
    // By the way it faces (512 ways round) and how far the middle lies from it (128 steps over the pixel).
    const float size = sqrt(a * a + b * b), d = (c + .5 * (a + b)) / size;
    if (d >= .7072) return ~0u;
    if (d <= -.7072) return 0u;
    const float u = b / (abs(a) + abs(b));  // a square's way round
    const float turn = a >= 0 ? 1 + u : 3 - u;
    return g.half[(uint(turn * 128 + .5) & 511) * 128 + min(uint((d + .7072) * (128 / 1.4144)), 127)];
#else
    uint2 m = 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) m.x |= (asuint(c + a * (kG2SampleX[k] / 128.0) + b * (kG2SampleY[k] / 128.0)) >> 31) << k;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) m.y |= (asuint(c + a * (kG2SampleX[k + 32] / 128.0) + b * (kG2SampleY[k + 32] / 128.0)) >> 31) << k;
    return ~m;
#endif
}
float2 middleOf(uint2 mask) {
    float2 sum = 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.x >> k & 1) != 0 ? float2(kG2SampleX[k], kG2SampleY[k]) : 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.y >> k & 1) != 0 ? float2(kG2SampleX[k + 32], kG2SampleY[k + 32]) : 0;
    return sum / (128.0 * float(countbits(mask.x) + countbits(mask.y)));
}
uint bits(uint2 m) { return countbits(m.x) + countbits(m.y); }

void setUp(uint id, int2 corner) {
    Scene* s = g.scene;
    const Chunk c = s->chunks[(id - 1) >> kChunkBits];
    uint* i = c.indices + 3 * ((id - 1) & ((1u << kChunkBits) - 1));
    Record* r = s->records + c.draw;
    const float3 p[3] = { at3(c.mesh, i[0] * 6), at3(c.mesh, i[1] * 6), at3(c.mesh, i[2] * 6) };
    // The corners about the tile's own, in pixels, so that a small triangle's sides keep their places.
    const float2 origin = float2(corner) * s->px * float2(1, -1) + float2(-1, 1), scale = float2(1, -1) / s->px;
    float3 v[3];
    float z[3];
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float4 q = r->mvp[0] * p[k].x + r->mvp[1] * p[k].y + r->mvp[2] * p[k].z + r->mvp[3];
        v[k] = float3((q.xy - origin * q.w) * scale, q.w), z[k] = q.z;
    }
    Plane t;
    t.e0 = cross(v[1], v[2]), t.e1 = cross(v[2], v[0]), t.e2 = cross(v[0], v[1]);
    // y runs down here, so what winds as a front face does has its sign turned.
    const float det = dot(v[0], t.e0);
    const bool front = det < 0;
    if (det == 0 || (c.both == 0 && front == (r->meta.y != 0))) return;
    const float by = 1 / det;
    t.e0 *= by, t.e1 *= by, t.e2 *= by;
    if (max(t.e0.x, 0) * 8 + max(t.e0.y, 0) * 8 + t.e0.z < 0 || max(t.e1.x, 0) * 8 + max(t.e1.y, 0) * 8 + t.e1.z < 0 || max(t.e2.x, 0) * 8 + max(t.e2.y, 0) * 8 + t.e2.z < 0) return;
    // A triangle between two of the tile's corners' sides that lies outside its box.
    t.z = t.e0 * z[0] + t.e1 * z[1] + t.e2 * z[2];
    uint n;
    InterlockedAdd(gCount[1], 1, n);
    if (n >= kTris) return;
    const float3 flat = normalize(turned(r, cross(p[1] - p[0], p[2] - p[0])));
    const float3 to = s->step.camPos.w > .5 ? s->step.camPos.xyz - worldOf(r, p[0]) : s->step.camBack.xyz;
    gTri[n] = t, gWho[n] = uint3(id, c.draw, octahedral(dot(flat, to) < 0 ? -flat : flat, 14));
}

struct Entry { uint which; uint2 mask; };

[shader("compute")]
[numthreads(64, 1, 1)]
void csClip(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
    const uint tile = g.list[4 + gid.x];
    const int2 corner = int2(tile % s->tiles.x, tile / s->tiles.x) * 8, at = int2(lane & 7, lane >> 3), p = corner + at;
    [ForceUnroll] for (uint k = 0; k < kHash / 64; ++k) gHash[lane * (kHash / 64) + k] = 0;
    if (lane < 4) gCount[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    namePixel(p);
    if (lane < 36) {
        const int k = int(lane);
        namePixel(corner + (k < 10 ? int2(k - 1, -1) : k < 20 ? int2(k - 11, 8) : k < 28 ? int2(-1, k - 20) : int2(8, k - 28)));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint seen = min(gCount[0], kNamed);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = lane; k < seen; k += 64) {
        const uint id = gNamed[k];
        const Chunk c = s->chunks[(id - 1) >> kChunkBits];
        const uint n = id - c.first;  // in its mesh
#ifdef RING
        [ForceUnroll] for (uint i = 0; i < 3; ++i) name(c.first + c.ring[3 * ((id - 1) & ((1u << kChunkBits) - 1)) + i] / 3);
#endif
        if (n >= 1) name(id - 1);
        if (n >= 2) name(id - 2);
        if (n + 1 < c.count) name(id + 1);
        if (n + 2 < c.count) name(id + 2);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint named = min(gCount[0], kNamed);
    for (uint k = lane; k < named; k += 64) setUp(gNamed[k], corner);
    GroupMemoryBarrierWithGroupSync();
    if ((g.open[tile][lane >> 5] >> (lane & 31) & 1) == 0) return;

    Entry e[kEntries];
    uint count = 0;
    bool full = gCount[1] > kTris;
    const uint tris = min(gCount[1], kTris);
    const float3 here = float3(at, 1);
    for (uint k = 0; k < tris; ++k) {
        const Plane t = gTri[k];
        const float a = dot(t.e0, here), b = dot(t.e1, here), c = dot(t.e2, here);
        if (a + max(t.e0.x, 0) + max(t.e0.y, 0) < 0 || b + max(t.e1.x, 0) + max(t.e1.y, 0) < 0 || c + max(t.e2.x, 0) + max(t.e2.y, 0) < 0) continue;
        uint2 m = ~0u;
        if (a + min(t.e0.x, 0) + min(t.e0.y, 0) < 0) m &= halfPlane(t.e0.x, t.e0.y, a);
        if (b + min(t.e1.x, 0) + min(t.e1.y, 0) < 0) m &= halfPlane(t.e1.x, t.e1.y, b);
        if (c + min(t.e2.x, 0) + min(t.e2.y, 0) < 0) m &= halfPlane(t.e2.x, t.e2.y, c);
        if (!any(m)) continue;
        const uint id = gWho[k].x;
        uint free = count;
        for (uint j = 0; j < count; ++j) {
            const uint2 both = e[j].mask & m;
            if (any(both)) {
                const float3 d = t.z - gTri[e[j].which].z;
                const float d0 = dot(d, here);
                uint2 nearer;
                if (d0 + min(d.x, 0) + min(d.y, 0) > 0) nearer = ~0u;
                else if (d0 + max(d.x, 0) + max(d.y, 0) < 0) nearer = 0u;
                else if (id > gWho[e[j].which].x) nearer = halfPlane(d.x, d.y, d0);   // of two at one depth the later drawn
                else nearer = ~halfPlane(-d.x, -d.y, -d0);
                m &= ~(both & ~nearer), e[j].mask &= ~(both & nearer);
            }
            if (!any(e[j].mask)) free = j;
        }
        if (!any(m)) continue;
        if (free == count) { if (count == kEntries) { full = true; continue; } ++count; }
        e[free].which = k, e[free].mask = m;
    }
    uint2 none = ~0u;
    for (uint j = 0; j < count; ++j) none &= ~e[j].mask;
    uint sky = 0;
    if (any(none)) {
        if (gCount[2] != 0) sky = bits(none);
        else {
            // To the triangle that the nearest of the pixel's own samples sees.
            static const uint2 kNearest[4] = { NEAREST0, NEAREST1, NEAREST2, NEAREST3 };
            [ForceUnroll] for (uint i = 0; i < 4; ++i) {
                const uint2 m = none & kNearest[i];
                if (!any(m)) continue;
                const uint id = ids.Load(p, i);
                for (uint j = 0; j < count; ++j) if (gWho[e[j].which].x == id) { e[j].mask |= m; break; }
            }
        }
    }
    if (full || count == 0) { InterlockedAdd(g.counter[1], full ? 1 : 0); return; }  // the four samples' surfaces stay

    // Those of one surface together, the largest first of them.
    uint whole = 0;
    for (uint j = 0; j < count; ++j) {
        if (!any(e[j].mask)) continue;
        uint k = 0;
        const uint3 me = gWho[e[j].which];
        const float3 flat = fromOctahedral(me.z, 14);
        for (; k < whole; ++k) {
            const uint3 o = gWho[e[k].which];
            if (o.y == me.y && dot(fromOctahedral(o.z, 14), flat) > .9) break;
        }
        const Entry mine = e[j];
        if (k == whole) e[whole++] = mine;
        else {
            if (bits(mine.mask) > bits(e[k].mask)) e[k].which = mine.which;
            e[k].mask |= mine.mask;
        }
    }
    if (whole == 0) { outK[p] = 0; return; }
    uint from = 0;
    const bool more = whole > 1 || sky != 0;
    if (more) { InterlockedAdd(*g.counter, whole, from); outMore[p] = from; }
    for (uint k = 0; k < whole; ++k) {
        const uint id = gWho[e[k].which].x;
        const Tri v = triangleOf(s, id);
        Seen f;
        f.place = middleOf(e[k].mask);
        const float3 w = v.shares(float2(p) + f.place, s);
        f.depth = depthOf(s, worldOf(v.r, v.point(w))), f.flat = fromOctahedral(gWho[e[k].which].z, 14), f.normal = shadingNormal(v, w), f.triangle = id;
        const uint3 o = packSurface(f);
        if (k == 0) outK[p] = uint2(asuint(f.depth), o.x | (more ? 2u : 1u) << 28), outS[p] = o.yz;
        if (more && from + k < g.capacity) { Rest r = { asuint(f.depth), o.x, o.y, o.z, e[k].mask, whole, 64 }; g.rest[from + k] = r; }
    }
}
