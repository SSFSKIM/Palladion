#include "clip_common.slang"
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

static const uint kEntries = 16;
struct Entry { uint which; uint2 mask; };  // of `planes`
// A pixel's surfaces to where shade.slang reads them. normals: added up by their places; zero where the triangle is alone.
void store(int2 p, uint whole, Entry e[kEntries], float3 normals[kEntries], bool sky) {
    Scene* s = g.scene;
#ifdef DEBUG_AT
    if (all(p == int2(DEBUG_AT))) {
        g.counter[8] = whole, g.counter[9] = sky;
        for (uint k = 0; k < min(whole, 12u); ++k) g.counter[10 + 3 * k] = g.planes[e[k].which].draw, g.counter[11 + 3 * k] = g.planes[e[k].which].id, g.counter[12 + 3 * k] = bits(e[k].mask);
    }
#endif
    if (whole == 0) { outK[p] = 0; return; }
    uint from = 0;
    const bool more = whole > 1 || sky;
    if (more) { InterlockedAdd(*g.counter, whole, from); outMore[p] = from; }
    for (uint k = 0; k < whole; ++k) {
        const uint id = g.planes[e[k].which].id;
        const Tri v = triangleOf(s, id, p);
        Seen f;
        f.place = middleOf(e[k].mask);
        const float3 w = v.shares(f.place);
        f.depth = depthOf(s, worldOf(v.r, v.point(w))), f.flat = fromOctahedral(g.planes[e[k].which].flat, 14), f.normal = any(normals[k] != 0) ? normalize(normals[k]) : shadingNormal(v, w), f.triangle = id;
        const uint3 o = packSurface(f);
        if (k == 0) outK[p] = uint2(asuint(f.depth), o.x | (more ? 2u : 1u) << 28), outS[p] = o.yz;
        if (more && from + k < g.capacity) { Rest r = { asuint(f.depth), o.x, o.y, o.z, e[k].mask, whole, 64 }; g.rest[from + k] = r; }
    }
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csAreas(uint3 thread : SV_DispatchThreadID) {
    if (thread.x >= g.counts.pixels) return;
    Scene* s = g.scene;
    const uint q = g.pixels[thread.x];
    const int2 p = int2(q & 0xffff, q >> 16), at = p & 7;
    const Named t0 = g.named[uint(p.x / 8) + uint(p.y / 8) * s->tiles.x];
    Entry e[kEntries];
    uint count = 0;
    bool full = false;
    const float3 here = float3(at, 1);
#ifdef DEBUG_AT
    if (all(p == int2(DEBUG_AT))) {
        uint good = 0, wide = 0;
        for (uint k = 0; k < t0.count; ++k) { const Plane t = g.planes[t0.from + k]; good += t.id != 0; wide += g.items[t0.from + k].id != 0;
          if (k < 60) g.counter[60 + k] = g.items[t0.from + k].id * (t.id == 0 ? -1 : 1); }
        g.counter[48] = t0.count, g.counter[49] = good, g.counter[50] = wide, g.counter[51] = t0.sky;
    }
#endif
    for (uint k = 0; k < t0.count; ++k) {
#ifdef LEAN
        const uint box = g.items[t0.from + k].tile;
        if (box == 0 || at.x < int(box & 7) || at.x > int(box >> 3 & 7) || at.y < int(box >> 6 & 7) || at.y > int(box >> 9 & 7)) continue;
#endif
        const Plane t = g.planes[t0.from + k];
        if (t.id == 0) continue;
        const float a = dot(t.e0, here), b = dot(t.e1, here), c = dot(t.e2, here);
        if (a + max(t.e0.x, 0) + max(t.e0.y, 0) < 0 || b + max(t.e1.x, 0) + max(t.e1.y, 0) < 0 || c + max(t.e2.x, 0) + max(t.e2.y, 0) < 0) continue;
        uint2 m = ~0u;
        if (a + min(t.e0.x, 0) + min(t.e0.y, 0) < 0) m &= halfPlane(t.e0.x, t.e0.y, a);
        if (b + min(t.e1.x, 0) + min(t.e1.y, 0) < 0) m &= halfPlane(t.e1.x, t.e1.y, b);
        if (c + min(t.e2.x, 0) + min(t.e2.y, 0) < 0) m &= halfPlane(t.e2.x, t.e2.y, c);
        if (!any(m)) continue;
        const uint id = t.id;
        uint free = count;
        for (uint j = 0; j < count; ++j) {
            const uint2 both = e[j].mask & m;
            if (any(both)) {
                const float3 d = t.z - g.planes[e[j].which].z;
                const float d0 = dot(d, here);
                uint2 nearer;
                if (d0 + min(d.x, 0) + min(d.y, 0) > 0) nearer = ~0u;
                else if (d0 + max(d.x, 0) + max(d.y, 0) < 0) nearer = 0u;
                else if (id > g.planes[e[j].which].id) nearer = halfPlane(d.x, d.y, d0);   // of two at one depth the later drawn
                else nearer = ~halfPlane(-d.x, -d.y, -d0);
                m &= ~(both & ~nearer), e[j].mask &= ~(both & nearer);
            }
            if (!any(e[j].mask)) free = j;
        }
        if (!any(m)) continue;
        if (free == count) { if (count == kEntries) { full = true; continue; } ++count; }
        e[free].which = t0.from + k, e[free].mask = m;
    }
    uint2 none = ~0u;
    for (uint j = 0; j < count; ++j) none &= ~e[j].mask;
    uint sky = 0;
    if (any(none)) {
        if (t0.sky != 0) sky = bits(none);
        else {
            // To the triangle that the nearest of the pixel's own samples sees.
            static const uint2 kNearest[4] = { NEAREST0, NEAREST1, NEAREST2, NEAREST3 };
            [ForceUnroll] for (uint i = 0; i < 4; ++i) {
                const uint2 m = none & kNearest[i];
                if (!any(m)) continue;
                const uint id = ids.Load(p, i);
                for (uint j = 0; j < count; ++j) if (g.planes[e[j].which].id == id) { e[j].mask |= m; break; }
            }
        }
    }
    if (full || count == 0) {
        if (!full) return;
        uint n;
        InterlockedAdd(g.counts.dense.x, 1, n);
        g.pixels[s->size.x * s->size.y - 1 - n] = q;
        return;
    }

    // Those of one surface together, by the triangle that has most of it: one draw, and normals that agree where they are seen.
    uint whole = 0;
    float3 normals[kEntries];  // added up by their places; zero where the triangle is alone
    for (uint j = 0; j < count; ++j) {
        if (!any(e[j].mask)) continue;
        const Entry mine = e[j];
        const uint draw = g.planes[mine.which].draw;
        bool alone = true;
        for (uint k = 0; k < count; ++k) alone = alone && (k == j || !any(e[k].mask) || g.planes[e[k].which].draw != draw);
        float3 normal = 0;
        uint k = whole;
        if (!alone) {
            const Tri v = triangleOf(s, g.planes[mine.which].id, p);
            normal = shadingNormal(v, v.shares(middleOf(mine.mask)));
            for (k = 0; k < whole; ++k) if (g.planes[e[k].which].draw == draw && dot(normalize(normals[k]), normal) > .9) break;
        }
        const float many = float(bits(mine.mask));
        if (k == whole) e[j].mask = 0, e[whole] = mine, normals[whole++] = normal * many;
        else {
            if (bits(mine.mask) > bits(e[k].mask)) e[k].which = mine.which;
            e[k].mask |= mine.mask, e[j].mask = 0, normals[k] += normal * many;
        }
    }
    store(p, whole, e, normals, sky != 0);
}

// A pixel with more triangles than csAreas holds: a thread for each of the 64 places, and the nearest triangle there.
groupshared uint gWhich[64];  // one more than the plane's number; 0: the background
groupshared uint gWay[64];    // the shading normal
[shader("compute")]
[numthreads(64, 1, 1)]
void csDense(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
    const uint q = g.pixels[s->size.x * s->size.y - 1 - gid.x];
    const int2 p = int2(q & 0xffff, q >> 16);
    const Named t0 = g.named[uint(p.x / 8) + uint(p.y / 8) * s->tiles.x];
    const float2 place = float2(kG2SampleX[lane], kG2SampleY[lane]) / 128;
    const float3 at = float3(float2(p & 7) + place, 1);
    uint which = 0, id = 0;
    float best = 0;
#ifdef SWIFT
    const uint bit = (p.x & 7) + 8 * (p.y & 7);
    for (uint k0 = 0; k0 < t0.count; k0 += 16) for (uint todo = touching(t0, k0, bit); todo != 0; todo &= todo - 1) {
        const uint k = k0 + firstbitlow(todo);
#else
    for (uint k = 0; k < t0.count; ++k) {
#endif
        const Plane t = g.planes[t0.from + k];
        if (t.id == 0 || min(dot(t.e0, at), min(dot(t.e1, at), dot(t.e2, at))) < 0) continue;
        const float z = dot(t.z, at);
        if (which == 0 || z > best || (z == best && t.id > id)) best = z, which = t0.from + k + 1, id = t.id;
    }
    if (which == 0 && t0.sky == 0) {
        static const uint2 kNearest[4] = { NEAREST0, NEAREST1, NEAREST2, NEAREST3 };
        uint own = 0;
        for (uint i = 0; i < 4; ++i) if ((kNearest[i][lane >> 5] >> (lane & 31) & 1) != 0) own = ids.Load(p, i);
        for (uint k = 0; k < t0.count; ++k) if (own != 0 && g.items[t0.from + k].id == own && g.planes[t0.from + k].id == own) which = t0.from + k + 1, id = own;
    }
    uint way = 0;
    if (which != 0) { const Tri v = triangleOf(s, id, p); way = octahedral(shadingNormal(v, v.shares(place)), 16); }
    gWhich[lane] = which, gWay[lane] = way;
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0) return;
    Entry e[kEntries];
    float3 normals[kEntries];
    uint whole = 0;
    bool sky = false;
    for (uint i = 0; i < 64; ++i) {
        if (gWhich[i] == 0) { sky = true; continue; }
        const float3 normal = fromOctahedral(gWay[i], 16);
        const uint draw = g.planes[gWhich[i] - 1].draw;
        uint k = 0;
        for (; k < whole; ++k) if (g.planes[e[k].which].draw == draw && dot(normalize(normals[k]), normal) > .9) break;
        if (k == kEntries) k = kEntries - 1;
        if (k == whole) e[k].which = gWhich[i] - 1, e[k].mask = 0, normals[k] = 0, ++whole;
        e[k].mask[i >> 5] |= 1u << (i & 31), normals[k] += normal;
    }
    store(p, whole, e, normals, sky);
}

// The same for many triangles: a thread takes every 64th of them and leaves each place the depth of its nearest, then a second
// look finds whose it is.
#ifdef SWIFT
static const uint kMost = 8;  // surfaces
groupshared uint gNear[64], gId[64], gLeft[2], gMasks[kMost][2], gFirst[kMost], gFrom;
groupshared int gSums[kMost][3];
uint2 halfPlaneFast(float a, float b, float c) {
    const float size = sqrt(a * a + b * b), d = (c + .5 * (a + b)) / size;
    if (d >= .7072) return ~0u;
    if (d <= -.7072) return 0u;
    const float u = b / (abs(a) + abs(b));
    const float turn = a >= 0 ? 1 + u : 3 - u;
    return g.half[(uint(turn * 128 + .5) & 511) * 128 + min(uint((d + .7072) * (128 / 1.4144)), 127)];
}
uint2 covered(Plane t, float3 here) {
    return halfPlaneFast(t.e0.x, t.e0.y, dot(t.e0, here)) & halfPlaneFast(t.e1.x, t.e1.y, dot(t.e1, here)) & halfPlaneFast(t.e2.x, t.e2.y, dot(t.e2, here));
}
float depthAt(float3 z, int2 at, uint place) { return dot(z, float3(float2(at) + float2(kG2SampleX[place], kG2SampleY[place]) / 128, 1)); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csCrowd(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    Scene* s = g.scene;
#ifdef BEHIND
    const uint q = g.pixels[s->size.x * s->size.y + gid.x];
#else
    const uint q = g.pixels[s->size.x * s->size.y - 1 - gid.x];
#endif
    const int2 p = int2(q & 0xffff, q >> 16), at = p & 7;
    const Named t0 = g.named[uint(p.x / 8) + uint(p.y / 8) * s->tiles.x];
    const uint bit = at.x + 8 * at.y;
    gNear[lane] = 0, gId[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    [ForceUnroll] for (uint look = 0; look < 2; ++look) {
        for (uint k = lane; k < t0.count; k += 64) {
            if ((g.touch[t0.from + k][bit >> 5] >> (bit & 31) & 1) == 0) continue;
            const Plane t = g.planes[t0.from + k];
            for (uint2 m = covered(t, float3(at, 1)); any(m);) {
                const uint i = m.x != 0 ? firstbitlow(m.x) : 32 + firstbitlow(m.y);
                if (m.x != 0) m.x &= m.x - 1; else m.y &= m.y - 1;
                const uint z = asuint(max(depthAt(t.z, at, i), 1e-30));
                if (look == 0) InterlockedMax(gNear[i], z);
                else if (z == gNear[i]) InterlockedMax(gId[i], t.id);
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    // By place from here on, as csDense.
    uint id = gId[lane];
    const float2 place = float2(kG2SampleX[lane], kG2SampleY[lane]) / 128;
    if (id == 0 && t0.sky == 0) {
        static const uint2 kNearest[4] = { NEAREST0, NEAREST1, NEAREST2, NEAREST3 };
        for (uint i = 0; i < 4; ++i) if ((kNearest[i][lane >> 5] >> (lane & 31) & 1) != 0) id = ids.Load(p, i);
    }
    float3 normal = 0;
    uint draw = ~0u;
    if (id != 0) { const Tri v = triangleOf(s, id, p); normal = shadingNormal(v, v.shares(place)), draw = v.draw; }
    gId[lane] = id, gNear[lane] = draw, gWay[lane] = octahedral(normal, 16);
    if (lane < 2) gLeft[lane] = 0;
    if (lane < kMost) gMasks[lane][0] = 0, gMasks[lane][1] = 0, gSums[lane][0] = 0, gSums[lane][1] = 0, gSums[lane][2] = 0, gFirst[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    if (id != 0) InterlockedOr(gLeft[lane >> 5], 1u << (lane & 31));
    // Surfaces one after another: the first place that is left names one, and all that are of it say so together.
    bool mine = id != 0;
    uint whole = 0;
    bool sky = false;
    for (uint r = 0; r < kMost; ++r) {
        GroupMemoryBarrierWithGroupSync();
        const uint2 left = uint2(gLeft[0], gLeft[1]);
        GroupMemoryBarrierWithGroupSync();
        if (r == 0) sky = any(~left);
        if (!any(left)) break;
        const uint first = left.x != 0 ? firstbitlow(left.x) : 32 + firstbitlow(left.y);
        whole = r + 1;
        if (lane == 0) gFirst[r] = gId[first];
        if (mine && (id == gId[first] || (draw == gNear[first] && dot(normal, fromOctahedral(gWay[first], 16)) > .9) || r == kMost - 1)) {
            mine = false;
            InterlockedAnd(gLeft[lane >> 5], ~(1u << (lane & 31)));
            InterlockedOr(gMasks[r][lane >> 5], 1u << (lane & 31));
            [ForceUnroll] for (uint c = 0; c < 3; ++c) InterlockedAdd(gSums[r][c], int(normal[c] * 1024));
        }
    }
    if (lane == 0) {
        uint from = 0;
        if (whole == 0) outK[p] = 0;
        else { InterlockedAdd(*g.counter, whole, from); outMore[p] = from; }
        gFrom = from;
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane < whole && gFrom + lane < g.capacity) {
        Rest r = { q, (lane == 0 ? 1u : 0u) | (whole > 1 || sky ? 2u : 0u) | 4u, octahedral(normalize(float3(gSums[lane][0], gSums[lane][1], gSums[lane][2])), 11), gFirst[lane],
                   uint2(gMasks[lane][0], gMasks[lane][1]), whole, 0 };
        g.rest[gFrom + lane] = r;
    }
}
#endif
