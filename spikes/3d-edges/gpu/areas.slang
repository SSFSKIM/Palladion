#include "clip_common.slang"
static const uint kEntries = 16;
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

struct Entry { uint which; uint2 mask; };  // of `planes`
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
    for (uint k = 0; k < t0.count; ++k) {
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
    if (full || count == 0) { if (full) InterlockedAdd(g.counts.tooFull, 1); return; }  // the four samples' surfaces stay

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
    if (whole == 0) { outK[p] = 0; return; }
    uint from = 0;
    const bool more = whole > 1 || sky != 0;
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
