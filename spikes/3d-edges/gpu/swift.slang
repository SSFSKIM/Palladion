// The areas again, for speed: setup.slang (SWIFT) says of each triangle which of the tile's open pixels it touches, a pixel
// keeps up to six surfaces in registers and joins a triangle to one of them as it comes, and csFill makes each surface's
// point and normal, a thread for each. What needs more than six goes to csDense.
#include "clip_common.slang"
#ifndef SLOTS
#define SLOTS 6
#endif
static const uint kSlots = SLOTS;
#ifndef LEVEL
#define LEVEL 0
#endif
uint2 halfPlane(float a, float b, float c) {
    const float size = sqrt(a * a + b * b), d = (c + .5 * (a + b)) / size;
    if (d >= .7072) return ~0u;
    if (d <= -.7072) return 0u;
    const float u = b / (abs(a) + abs(b));
    const float turn = a >= 0 ? 1 + u : 3 - u;
    return g.half[(uint(turn * 128 + .5) & 511) * 128 + min(uint((d + .7072) * (128 / 1.4144)), 127)];
}
uint bits(uint2 m) { return countbits(m.x) + countbits(m.y); }
struct Slot { uint2 mask; uint id, draw, most; float3 z, flat; };
// Returns how many surfaces the pixel has to store.
uint surfaces(uint q, out Slot e[kSlots], out bool sky) {
    Scene* s = g.scene;
    const int2 p = int2(q & 0xffff, q >> 16), at = p & 7;
    const Named t0 = g.named[uint(p.x / 8) + uint(p.y / 8) * s->tiles.x];
    sky = false;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) e[j].mask = 0, e[j].id = 0, e[j].draw = ~0u, e[j].most = 0, e[j].z = 0, e[j].flat = 0;
    const uint bit = at.x + 8 * at.y;
    const float3 here = float3(at, 1), middle = float3(float2(at) + .5, 1);
    const float near = 3 * s->across.w;
    bool full = false;
#ifdef MOST
    // Which of the tile's first 128 triangles touch the pixel, all looked at together: one after another, each would wait for
    // memory. A pixel with more than MOST of them, or with one further on, goes to csCrowd, or the others would wait for it.
    uint4 todo = 0;
    [ForceUnroll] for (uint k0 = 0; k0 < 128; k0 += 16) if (k0 < t0.count) todo[k0 >> 5] |= touching(t0, k0, bit) << (k0 & 16);
    uint left = bits(todo.xy) + bits(todo.zw);
    for (uint k1 = 128; k1 < t0.count && left <= MOST; k1 += 128) [ForceUnroll] for (uint i = 0; i < 8; ++i) if (k1 + 16 * i < t0.count) left += touching(t0, k1 + 16 * i, bit) != 0 ? MOST + 1 : 0;
    full = left > MOST;
    if (full) todo = 0;
    while (any(todo)) {
        const uint w = todo.x != 0 ? 0 : todo.y != 0 ? 1 : todo.z != 0 ? 2 : 3, low = w == 0 ? todo.x : w == 1 ? todo.y : w == 2 ? todo.z : todo.w, k = t0.from + 32 * w + firstbitlow(low);
        if (w == 0) todo.x &= low - 1; else if (w == 1) todo.y &= low - 1; else if (w == 2) todo.z &= low - 1; else todo.w &= low - 1;
#else
    // Which triangles touch the pixel, sixteen looked at together: one after another, each would wait for memory.
    for (uint k0 = 0; k0 < t0.count; k0 += 16) for (uint todo = touching(t0, k0, bit); todo != 0; todo &= todo - 1) {
        const uint k = t0.from + k0 + firstbitlow(todo);
#endif
        const Plane t = g.planes[k];
        const float3 e0 = t.e0, e1 = t.e1, e2 = t.e2;
        const float a = dot(e0, here), b = dot(e1, here), c = dot(e2, here);
        uint2 m = ~0u;
        if (a + min(e0.x, 0) + min(e0.y, 0) < 0) m &= halfPlane(e0.x, e0.y, a);
        if (b + min(e1.x, 0) + min(e1.y, 0) < 0) m &= halfPlane(e1.x, e1.y, b);
        if (c + min(e2.x, 0) + min(e2.y, 0) < 0) m &= halfPlane(e2.x, e2.y, c);
        if (!any(m)) continue;
        const float3 z = t.z;
        const uint id = t.id, draw = t.draw;
        const float3 flat = fromOctahedral(t.flat, 14);
        const float zm = dot(z, middle);
        const uint most = bits(m);
        uint same = kSlots, free = kSlots;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            if (e[j].draw == draw && same == kSlots && dot(e[j].flat, flat) > KEY && abs(dot(e[j].z, middle) - zm) < near * zm) { same = j; continue; }
            const uint2 both = e[j].mask & m;
            if (any(both)) {
                const float3 d = z - e[j].z;
                const float d0 = dot(d, here);
                uint2 nearer;
                if (d0 + min(d.x, 0) + min(d.y, 0) > 0) nearer = ~0u;
                else if (d0 + max(d.x, 0) + max(d.y, 0) < 0) nearer = 0u;
                else if (id > e[j].id) nearer = halfPlane(d.x, d.y, d0);
                else nearer = ~halfPlane(-d.x, -d.y, -d0);
                m &= ~(both & ~nearer), e[j].mask &= ~(both & nearer);
            }
            if (!any(e[j].mask)) free = min(free, j), e[j].draw = ~0u;
        }
        if (!any(m)) continue;
        const uint to = same != kSlots ? same : free;
        full = full || to == kSlots;
#ifdef MOST
        if (full) break;
#endif
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == to) {
            e[j].mask |= m;
            if (same == kSlots || most > e[j].most) e[j].id = id, e[j].draw = draw, e[j].most = most, e[j].z = z, e[j].flat = flat;
        }
    }
    if (full) {
#ifdef LEAVE  // as it was
        outMore[p] = ~0u;
        return 0;
#endif
        uint n;
#if LEVEL == 1  // to the second kernel, whose list grows down from the pixels' end
        InterlockedAdd(g.counts.seconds, 1, n);
        g.pixels[s->size.x * s->size.y - 1 - n] = q;
#elif LEVEL == 2  // to csCrowd, behind it
        InterlockedAdd(g.counts.dense.x, 1, n);
        g.pixels[s->size.x * s->size.y + n] = q;
#else
        InterlockedAdd(g.counts.dense.x, 1, n);
        g.pixels[s->size.x * s->size.y - 1 - n] = q;
#endif
        return 0;
    }
    // What none covers: the background if the tile sees it, else to the surface that has most.
    uint2 none = ~0u;
    uint whole = 0, big = 0, best = 0;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        none &= ~e[j].mask;
        const uint n = bits(e[j].mask);
        if (n > best) best = n, big = j;
        whole += n != 0 ? 1 : 0;
    }
    sky = any(none) && t0.sky != 0;
    if (any(none) && !sky) [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j == big) e[j].mask |= none;
#ifdef AFTER  // for shade.slang's csAgain
    outMore[p] = ~0u;
    if (whole == 0) { if (sky) outMore[p] = ~0u - 1; return 0; }
    if (whole == 1 && !sky && outK[p].y >> 28 == 1) return 0;
#else
    if (whole == 0) { if (sky) outK[p] = 0; return 0; }
    if (whole == 1 && !sky && outK[p].y >> 28 == 1) return 0;  // find1.slang's stands
#endif
    return whole;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSwift(uint3 thread : SV_DispatchThreadID) {
    uint whole = 0, q = 0;
    Slot e[kSlots];
    bool sky = false;
#if LEVEL == 2
    if (thread.x < g.counts.seconds) q = g.pixels[g.scene->size.x * g.scene->size.y - 1 - thread.x], whole = surfaces(q, e, sky);
#else
    if (thread.x < g.counts.pixels) q = g.pixels[thread.x], whole = surfaces(q, e, sky);
#endif
    // One addition for a whole wave: single ones at one address wait for each other.
    const uint all = WaveActiveSum(whole), before = WavePrefixSum(whole);
    uint from = 0;
    if (WaveIsFirstLane() && all != 0) InterlockedAdd(*g.counter, all, from);
    from = WaveReadLaneFirst(from) + before;
    if (whole == 0) return;
    outMore[int2(q & 0xffff, q >> 16)] = from;
    uint n = 0;
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (any(e[j].mask) && from + n < g.capacity) {
        Rest r = { q, (n == 0 ? 1u : 0u) | (whole > 1 || sky ? 2u : 0u), 0, e[j].id, e[j].mask, whole, 0 };
        g.rest[from + n++] = r;
    }
}
float2 middleOf(uint2 mask) {
    float2 sum = 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.x >> k & 1) != 0 ? float2(kG2SampleX[k], kG2SampleY[k]) : 0;
    [ForceUnroll] for (uint k = 0; k < 32; ++k) sum += (mask.y >> k & 1) != 0 ? float2(kG2SampleX[k + 32], kG2SampleY[k + 32]) : 0;
    return sum / (128.0 * float(countbits(mask.x) + countbits(mask.y)));
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csFill(uint3 thread : SV_DispatchThreadID) {
    const uint at = g.counts.begin + thread.x;
    if (at >= g.counts.end) return;
    const Rest r = g.rest[at];
    if (r.places != 0) return;  // csDense's
    Scene* s = g.scene;
    const int2 p = int2(r.depth & 0xffff, r.depth >> 16);
    const Tri v = triangleOf(s, r.triangle, p);
    Seen f;
    f.place = middleOf(r.mask);
    const float3 w = v.shares(f.place);
    f.depth = depthOf(s, worldOf(v.r, v.point(w))), f.flat = flatOf(s, v), f.normal = (r.flat & 4) != 0 ? fromOctahedral(r.normal, 11) : shadingNormal(v, w), f.triangle = r.triangle;  // csCrowd knows the mean
    const uint3 o = packSurface(f);
    if ((r.flat & 1) != 0) outK[p] = uint2(asuint(f.depth), o.x | ((r.flat & 2) != 0 ? 2u : 1u) << 28), outS[p] = o.yz;
    Rest to = { asuint(f.depth), o.x, o.y, o.z, r.mask, r.count, 64 };
    g.rest[at] = to;
}
[shader("compute")]
[numthreads(1, 1, 1)]
void csArgs2() {  // what was listed since the last time
    g.counts.begin = g.counts.end, g.counts.end = min(g.counter[0], g.capacity);
    g.counts.fill = uint3((g.counts.end - g.counts.begin + 63) / 64, 1, 1), g.counts.second = uint3((g.counts.seconds + 63) / 64, 1, 1);
}
