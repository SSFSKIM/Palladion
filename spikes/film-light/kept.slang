// Light that is kept in the scene, and views of it gathered from there.
//
// The cells: a table by place and side of the surfaces that rays meet, each with the light it gets from all round (the sky, and what other
// surfaces send back; not the lamps straight). A cell gathers with rays whose ends are lit by the lamps there and then and by the cells of
// the round before, so each round adds a bounce.
// A view then needs one ray and a lamp's ray a sample: its noise is only that of what a place sees around it, which is evenly spread
// (Sobol's points, scrambled, along the picture's Z curve, so neighbours fill each other's gaps) and drawn towards where light was found.
#include "film.slang"

struct Spot { uint body, prim; float2 bary; uint side; };
static const uint kSpots = 4u;
struct Cells {
    uint* keys; Spot* spots; uint* filled; float4* light; float4* next; uint* list; uint* count;
    float* guide; Atomic<float>* seen;    // by tile and bin: the chance of a direction; light found there
    uint mask; float size; uint tile, across;
    float share;                          // of the samples that follow the guide
    float far;                            // a ray shorter than so many cells goes on: what lies that near is finer than a cell
};
static const uint kBins = 16u;            // along each side of the square a sphere is laid out on

// ---- evenly spread points ----------------------------------------------------------------------------------------------------
uint scrambled(uint x, uint seed) {       // Laine and Karras 2011, the constants of Burley 2020
    x = reversebits(x); x += seed;
    x ^= x * 0x6c50b47cu; x ^= x * 0xb82f1e52u; x ^= x * 0xc7afe638u; x ^= x * 0x8d22f6e6u;
    return reversebits(x);
}
float2 evenly(uint i, uint seed) {
    i = scrambled(i, seed ^ 0x9e3779b9u);
    uint y = 0u, v = 1u << 31;
    [loop] for (uint k = i; k != 0u; k >>= 1, v ^= v >> 1) if ((k & 1u) != 0u) y ^= v;
    return float2(scrambled(reversebits(i), pcg(seed)) >> 8, scrambled(y, pcg(seed + 1u)) >> 8) * 0x1p-24;
}
uint spaced(uint x) { x &= 0xffffu; x = (x | x << 8) & 0xff00ffu; x = (x | x << 4) & 0xf0f0f0fu; x = (x | x << 2) & 0x33333333u; return (x | x << 1) & 0x55555555u; }
uint alongZ(uint2 px) { return spaced(px.x) | spaced(px.y) << 1; }

// ---- a sphere on a square, areas kept (Clarberg 2008) ---------------------------------------------------------------------------
float3 onSphere(float2 q) {
    const float u = 2.0 * q.x - 1.0, v = 2.0 * q.y - 1.0, a = abs(u), b = abs(v), s = 1.0 - (a + b), r = 1.0 - abs(s);
    const float phi = (r == 0.0 ? 1.0 : (b - a) / r + 1.0) * kPi / 4.0, z = (s < 0.0 ? -1.0 : 1.0) * (1.0 - r * r), k = r * sqrt(max(2.0 - r * r, 0.0));
    return float3((u < 0.0 ? -1.0 : 1.0) * cos(phi) * k, (v < 0.0 ? -1.0 : 1.0) * sin(phi) * k, z);
}
float2 onSquare(float3 d) {
    const float x = abs(d.x), y = abs(d.y), r = sqrt(max(1.0 - abs(d.z), 0.0)), a = max(x, y);
    float phi = a == 0.0 ? 0.0 : atan(min(x, y) / a) * 2.0 / kPi;
    if (x < y) phi = 1.0 - phi;
    float v = phi * r, u = r - v;
    if (d.z < 0.0) { const float t = u; u = 1.0 - v, v = 1.0 - t; }
    return 0.5 * float2((d.x < 0.0 ? -u : u) + 1.0, (d.y < 0.0 ? -v : v) + 1.0);
}
uint binOf(float3 d) { const uint2 b = min(uint2(onSquare(d) * float(kBins)), kBins - 1u); return b.y * kBins + b.x; }

// ---- the cells ----------------------------------------------------------------------------------------------------------------
uint keyOf(Cells c, float3 at, float3 n, out uint slot) {
    const int3 q = int3(floor(at / c.size + n * 0.05));
    const float3 a = abs(n);
    const uint side = a.x > a.y && a.x > a.z ? (n.x > 0.0 ? 0u : 1u) : a.y > a.z ? (n.y > 0.0 ? 2u : 3u) : (n.z > 0.0 ? 4u : 5u);
    const uint h = pcg(uint(q.x) + pcg(uint(q.y) + pcg(uint(q.z) + pcg(side))));
    slot = h & c.mask;
    return pcg(h ^ (uint(q.x) * 73856093u) ^ (uint(q.y) * 19349663u) ^ (uint(q.z) * 83492791u)) | 1u;
}
int found(Cells c, float3 at, float3 n) {
    uint slot;
    const uint key = keyOf(c, at, n, slot);
    [loop] for (uint k = 0; k < 16u; ++k) {
        const uint have = c.keys[(slot + k) & c.mask];
        if (have == key) return int((slot + k) & c.mask);
        if (have == 0u) return -1;
    }
    return -1;
}
int made(Cells c, float3 at, float3 n, Spot spot) {
    uint slot;
    const uint key = keyOf(c, at, n, slot);
    [loop] for (uint k = 0; k < 16u; ++k) {
        const uint j = (slot + k) & c.mask;
        uint have = c.keys[j];
        if (have == 0u) InterlockedCompareExchange(c.keys[j], 0u, key, have);
        if (have == 0u || have == key) {
            if (c.filled[j] < kSpots) {
                uint m;
                InterlockedAdd(c.filled[j], 1u, m);
                if (m < kSpots) c.spots[j * kSpots + m] = spot;
            }
            return int(j);
        }
    }
    return -1;
}
// The light from all round that a met place gets, by its cell: false where there is none yet (the cell is made then).
bool aroundAt(Cells c, Surface at, Hit h, inout Rng rng, out float3 light) {
    const Basis b = basisOf(at.g);
    const float2 u = (rng.two() - 0.5) * c.size;
    int j = found(c, at.at + b.x * u.x + b.y * u.y, at.g);
    if (j < 0 || c.light[j].w == 0.0) {
        Spot s;
        s.body = h.body, s.prim = h.prim, s.bary = h.bary, s.side = toOctahedral(at.g);
        j = made(c, at.at, at.g, s);
    }
    light = j < 0 ? 0.0 : c.light[j].rgb;
    return j >= 0 && c.light[j].w > 0.0;
}
// What one ray brings back that starts off a surface: the light and how far off it was sent. Where it meets a cell without light it goes on.
struct Brought { float3 light; float reach; };
Brought bringFrom(Cells c, float3 from, float3 g, float3 way, uint slot, uint instant, uint moment, inout Rng rng) {
    Brought o;
    o.light = 0.0, o.reach = 1e30;
    float3 through = 1.0;
    [loop] for (uint b = 0; b < 8u; ++b) {
        const float gl = dot(way, g);
        const float3 bent = gl > 0.0 ? way : normalize(way - g * (gl - 1e-4));
        const Hit h = closest(S, slot, instant, moment, from, bent, 0.0, 1e30, false, rng);
        if (b == 0u) o.reach = h.t;
        if (!h.any()) { if ((S->choices & kSkyLight) != 0u) o.light += through * skyFrom(S->skies[instant], way); break; }
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -bent);
        Answer how;
        const float3 lamps = fromLamps(at, slot, instant, moment, rng, how, true);
        o.light += through * (at.emitted + lamps * how.all());
        // The matte part gives back what the cell got; the mirrored part looks on, one of the two by chance.
        const float a = luminance(at.s.mirrored), whole = a + luminance(at.s.matte), gloss = whole > 0.0 ? a / whole : 0.0;
        if (whole <= 0.0) break;
        from = leaving(at, at.g), g = at.g;
        if (rng.one() < gloss) {
            Surface m = at;
            m.s.gloss = 1.0;
            way = directionFrom(m, 0.0, rng.two());
            const Answer r = answerOf(m, way);
            if (!(r.density > 0.0)) break;
            through *= r.mirrored / (r.density * gloss);
            continue;
        }
        through *= at.s.matte / (1.0 - gloss);
        float3 around;
        if (aroundAt(c, at, h, rng, around) && (h.t > c.far * c.size || b >= 7u)) { o.light += through * around; break; }
        const float2 d = disc(rng.two());
        way = basisOf(at.n).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
    }
    return o;
}

// The cells that rays from this view meet. a: Vis; d: Cells; n rays a pixel, of every x-th pixel both ways
[shader("compute")]
[numthreads(8, 8, 1)]
void csSow(uint3 t : SV_DispatchThreadID) {
    const uint2 px = t.xy * p.x;
    if (any(px >= uint2(S->width, S->height))) return;
    const Cells c = *(Cells*)p.d;
    const uint instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[pixelOf(px)];
    if (v.body == ~0u || (S->bodies[v.body].flags & 4u) != 0u) return;
    const Surface q = seenAt(v, instant);
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, p.seed + k, p.frame ^ 0x5bd1e995u);
        const float2 d = disc(rng.two());
        const float3 way = basisOf(q.g).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
        const Hit h = closest(S, p.slot, instant, p.moment, leaving(q, q.g), way, 0.0, 1e30, false, rng);
        if (!h.any()) continue;
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -way);
        Spot s;
        s.body = h.body, s.prim = h.prim, s.bary = h.bary, s.side = toOctahedral(at.g);
        made(c, at.at, at.g, s);
    }
}
// d: Cells: the slots in use, listed
[shader("compute")]
[numthreads(64, 1, 1)]
void csCells(uint3 t : SV_DispatchThreadID) {
    const Cells c = *(Cells*)p.d;
    const uint i = t.x + t.y * 4096u * 64u;
    if (i > c.mask || c.keys[i] == 0u) return;
    uint at;
    InterlockedAdd(c.count[0], 1u, at);
    c.list[at] = i;
}
// One round: d: Cells; x: how many are listed; n rays each
[shader("compute")]
[numthreads(64, 1, 1)]
void csGrow(uint3 t : SV_DispatchThreadID) {
    const uint at = t.x + t.y * 4096u * 64u;
    if (at >= p.x) return;
    const Cells c = *(Cells*)p.d;
    const uint i = c.list[at], instant = instantOf(p.frame), n = min(c.filled[i], kSpots);
    float3 sum = 0.0;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(uint2(at, p.y), p.seed + k, 0x2545f491u);
        const Spot s = c.spots[i * kSpots + k % max(n, 1u)];
        Surface q = surfaceOf(S, instant, s.body, s.prim, s.bary, octahedral(s.side));
        const float2 d = disc(evenly(k, pcg(i + pcg(p.seed))));
        const float3 way = basisOf(q.n).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
        const float3 l = bringFrom(c, leaving(q, q.g), q.g, way, p.slot, instant, p.moment, rng).light;
        if (all(l < 1e9)) sum += l;
    }
    c.next[i] = float4(sum / float(p.n), 1.0);
}

// The guide: what was found by direction in each tile, with its neighbours', as chances. d: Cells
[shader("compute")]
[numthreads(kBins * kBins, 1, 1)]
void csGuide(uint3 t : SV_DispatchThreadID, uint3 g : SV_GroupID) {
    const Cells c = *(Cells*)p.d;
    const uint down = (S->height + c.tile - 1u) / c.tile, bin = t.x - g.x * kBins * kBins;
    if (g.x >= c.across * down) return;
    const int2 at = int2(int(g.x % c.across), int(g.x / c.across));
    float all = 0.0;
    [loop] for (int y = -1; y <= 1; ++y)
        [loop] for (int x = -1; x <= 1; ++x) {
            const int2 q = clamp(at + int2(x, y), int2(0), int2(int(c.across), int(down)) - 1);
            all += c.seen[(uint(q.y) * c.across + uint(q.x)) * kBins * kBins + bin].load() * (x == 0 && y == 0 ? 4.0 : 1.0);
        }
    c.guide[g.x * kBins * kBins + bin] = all;
}

// A view's light: a: Vis; b: Sum, added to (its matte part alone); d: Cells; n samples a pixel of z in all, from the seed-th on. y: 1: also counts what it finds.
// LISTED: c: the pixels (uint), x of them
[shader("compute")]
#ifdef LISTED
[numthreads(64, 1, 1)]
#else
[numthreads(8, 8, 1)]
#endif
void csGather(uint3 t : SV_DispatchThreadID) {
#ifdef LISTED
    const uint at = t.x + t.y * 4096u * 64u;
    if (at >= p.x) return;
    const uint i = ((uint*)p.c)[at];
    const uint2 px = uint2(i % S->width, i / S->width);
#else
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint2 px = t.xy;
    const uint i = pixelOf(px);
#endif
    const uint instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    if (v.body == ~0u || (S->bodies[v.body].flags & 4u) != 0u) return;
    const Cells c = *(Cells*)p.d;
    const Surface q = seenAt(v, instant);
    const Basis basis = basisOf(q.n);
    const float exposure = S->cameras[instant].exposure;
    const float3 from = leaving(q, q.g);
    // The tile whose guide this pixel follows is chosen with chance about it, so tiles don't show.
    Rng own = rngOf(px, 0x7ed55d16u, p.frame);
    float chance[kBins * kBins];
    float whole = 0.0;
    const bool guided = c.share > 0.0;
    if (guided) {
        const uint down = (S->height + c.tile - 1u) / c.tile;
        const uint2 tile = uint2(clamp(int2((float2(px) + (own.two() - 0.5) * float(c.tile)) / float(c.tile)), int2(0), int2(int(c.across), int(down)) - 1));
        float* g = c.guide + (tile.y * c.across + tile.x) * kBins * kBins;
        [loop] for (uint k = 0; k < kBins * kBins; ++k) {
            const float3 d = onSphere((float2(k % kBins, k / kBins) + 0.5) / float(kBins));
            whole += g[k] * max(dot(d, q.n) + 0.1, 0.0);
            chance[k] = whole;
        }
    }
    const float share = whole > 0.0 ? c.share : 0.0;
    Sum s = {};
    const uint first = alongZ(px) * p.z + p.seed;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, p.seed + k, p.frame ^ 0x1b873593u);
        float2 u = evenly(first + k, pcg(p.frame));
        float3 way;
        if (u.x < share) {
            const float want = u.x / share * whole;
            uint lo = 0u, hi = kBins * kBins - 1u;
            [loop] while (lo < hi) { const uint m = (lo + hi) / 2u; if (chance[m] > want) hi = m; else lo = m + 1u; }
            const float before = lo > 0u ? chance[lo - 1u] : 0.0;
            const float2 in = float2(saturate((want - before) / max(chance[lo] - before, 1e-20)), u.y);
            way = onSphere((float2(lo % kBins, lo / kBins) + min(in, 0.99999)) / float(kBins));
        } else {
            const float2 d = disc(float2((u.x - share) / (1.0 - share), u.y));
            way = basis.outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
        }
        s.n += 1.0;
        const float nl = dot(way, q.n);
        if (nl <= 0.0) continue;
        float density = (1.0 - share) * nl / kPi;
        const uint bin = binOf(way);
        if (share > 0.0) density += share * (chance[bin] - (bin > 0u ? chance[bin - 1u] : 0.0)) / whole * float(kBins * kBins) / (4.0 * kPi);
        const Brought o = bringFrom(c, from, q.g, way, p.slot, instant, p.moment, rng);
        const float3 a = o.light * (nl / kPi / density) * exposure;
        if (!all(a < 1e9)) continue;
        const float la = luminance(a);
        s.matte += a, s.mattes += la * la, s.near += nl / kPi / density / max(o.reach, 1e-3);
        if (p.y != 0u) c.seen[((px.y / c.tile) * c.across + px.x / c.tile) * kBins * kBins + bin].add(luminance(o.light) / density);
    }
    Sum* o = (Sum*)p.b + i;
    o.matte += s.matte, o.mattes += s.mattes, o.near += s.near, o.n += s.n;
}
