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
// What the ways from a place have brought so far, kept by place, side and way in three finenesses, each half as wide as the one before in both: it says nothing of the picture,
// only which of a lobe's ways is worth a ray.
struct Ways { uint* keys; uint* sums; uint* counts; uint mask; float size; uint bins, tries; float least; };  // sums: 256ths, exposed; tries: ways of a lobe held against each other; least: lobes (GGX's alpha) from which on
struct Cells {
    uint* keys; Spot* spots; uint* filled; float4* light; float4* next; uint* list; uint* count;
    float* guide; Atomic<float>* seen;    // by tile and bin: the chance of a direction; light found there
    uint mask; float size; uint tile, across;
    float share;                          // of the samples that follow the guide
    float far;                            // a ray shorter than so many cells goes on: what lies that near is finer than a cell
    float4* other; float mix;             // the light at the next of the times it is kept at, and how far on towards that one
    float wide;                           // how much of a lobe's width widens the next one's (0: none; the chains of narrow lobes are then right and full of sparks)
    float blunt;                          // the same after a matte surface, as a width: what mirrored light it gets is blurred by so much
    uint steps;                           // so many rays follow what is mirrored, one after another; the light kept at the last thing met then stands for what it mirrors (0: as many as it takes)
    Ways* ways;                           // 0: a lobe's ways are taken as they come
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
    light = 0.0;
    int j = found(c, at.at + b.x * u.x + b.y * u.y, at.g);
    if (j < 0 || (c.light[j].w == 0.0 && c.mix == 0.0)) {
        Spot s;
        s.body = h.body, s.prim = h.prim, s.bary = h.bary, s.side = toOctahedral(at.g);
        j = made(c, at.at, at.g, s);
    }
    if (j < 0) return false;
    const float4 a = c.light[j];
    light = a.rgb;
    if (c.mix > 0.0) { const float4 b = c.other[j]; if (b.w > 0.0) light = a.w > 0.0 ? lerp(a.rgb, b.rgb, c.mix) : b.rgb; return a.w > 0.0 || b.w > 0.0; }
    return a.w > 0.0;
}
int wayAt(Ways w, uint level, float3 at, float3 n, float3 way, bool makes) {
    const uint bins = w.bins << level;
    const int3 q = int3(floor(at * (float(1u << level) / w.size) + n * 0.05));
    const float3 a = abs(n);
    const uint side = a.x > a.y && a.x > a.z ? (n.x > 0.0 ? 0u : 1u) : a.y > a.z ? (n.y > 0.0 ? 2u : 3u) : (n.z > 0.0 ? 4u : 5u);
    const uint2 b = min(uint2(onSquare(way) * float(bins)), bins - 1u);
    const uint h = pcg(uint(q.x) + pcg(uint(q.y) + pcg(uint(q.z) + pcg(side + 8u * (b.x + bins * b.y) + level * 0x9e3779b9u))));
    const uint key = pcg(h ^ (uint(q.x) * 73856093u) ^ (uint(q.y) * 19349663u) ^ (uint(q.z) * 83492791u) ^ (b.x * 2654435769u) ^ (b.y * 1597334677u)) | 1u;
    [loop] for (uint k = 0; k < 8u; ++k) {
        const uint j = (h + k) & w.mask;
        uint have = w.keys[j];
        if (have == 0u && !makes) return -1;
        if (have == 0u) InterlockedCompareExchange(w.keys[j], 0u, key, have);
        if (have == 0u || have == key) return int(j);
    }
    return -1;
}
void learned(Ways w, float3 at, float3 n, float3 way, float3 light, uint instant) {
    const float l = luminance(light) * S->cameras[instant].exposure;
    if (!(l < 1e9)) return;
    [loop] for (uint level = 0; level < 3u; ++level) {
        const int j = wayAt(w, level, at, n, way, true);
        if (j < 0 || w.counts[j] >= 4096u) continue;
        InterlockedAdd(w.counts[j], 1u), InterlockedAdd(w.sums[j], uint(min(l, 1000.0) * 256.0 + 0.5));
    }
}
float promised(Ways w, float3 at, float3 n, float3 way) {
    [loop] for (int level = 2; level >= 0; --level) { const int j = wayAt(w, uint(level), at, n, way, false); if (j >= 0 && w.counts[j] >= 4u) return float(w.sums[j]) / (256.0 * float(w.counts[j])); }
    return -1.0;
}
// A way along what a surface mirrors, with what it answers there; `density`: by which that way was come by. Of several by chance the one that promises most is taken, by its share
// (resampled importance sampling, Talbot and others 2005): a bright thing far aside in a lobe is found by what it brings, not by the few ways that lead there.
float3 wayAlong(Cells c, Surface m, float2 u, uint instant, inout Rng rng, out Answer a, out float density) {
    if (c.ways == nullptr || m.s.width < c.ways.least) {
        const float3 way = directionFrom(m, 0.0, u);
        a = answerOf(m, way), density = a.density;
        return way;
    }
    const Ways w = *c.ways;
    const uint tries = min(w.tries, 32u);
    float wants[32];
    float sum = 0.0, n = 0.0;
    [loop] for (uint k = 0; k < tries; ++k) {
        const float3 way = directionFrom(m, 0.0, frac(u + float(k) * float2(0.7548776662, 0.5698402910)));
        wants[k] = dot(way, m.g) > 0.0 ? promised(w, m.at, m.g, way) : 0.0;
        if (wants[k] >= 0.0) sum += wants[k], n += 1.0;
    }
    // What isn't known counts as the others' mean; and every way keeps a chance.
    const float mean = n > 0.0 ? sum / n : 1.0, floor_ = 0.25 * mean + 1e-6;
    float all_ = 0.0, pick = rng.one(), want = 0.0;
    uint which = 0u;
    [loop] for (uint k = 0; k < tries; ++k) {
        const float x = (wants[k] >= 0.0 ? wants[k] : mean) + floor_;
        all_ += x;
        if (pick * all_ < x) which = k, want = x, pick = pick * all_ / x; else pick = (pick * all_ - x) / max(all_ - x, 1e-30);
    }
    const float3 way = directionFrom(m, 0.0, frac(u + float(which) * float2(0.7548776662, 0.5698402910)));
    a = answerOf(m, way), density = a.density * want * float(tries) / all_;
    return way;
}
// What one ray brings back that starts off a surface: the light and how far off it was sent. Where it meets a cell without light it goes on.
struct Brought { float3 light; float reach; Vis met; };
Brought bringFrom(Cells c, float3 from, float3 g, float3 way, uint slot, uint instant, uint moment, inout Rng rng, float lobe = -1.0, bool bare = false, float3 absorbs = 0.0) {  // bare: it comes out of a clear thing, where no lamp was asked; absorbs: it runs inside one
    Brought o;
    float wide = lobe < 0.0 ? c.blunt : lobe * c.wide;
    o.light = 0.0, o.reach = 1e30, o.met.body = ~0u;
    uint followed = lobe < 0.0 ? 0u : 1u;
    // Lamps on the way of a mirrored ray, with their share beside lampRay's: counted if nothing stands before them.
    float3 met[2];
    float metAt[2] = { -1.0, -1.0 };
    float3 through = 1.0;
    // The ways taken off mirroring things, for what they turn out to bring.
    float3 froms[4], sides[4], ways[4], hads[4], throughs[4];
    uint taken = 0u;
    [loop] for (uint b = 0; b < 24u; ++b) {
        const float gl = dot(way, g);
        const float3 bent = gl > 0.0 || bare ? way : normalize(way - g * (gl - 1e-4));
        const Hit h = closest(S, slot, instant, moment, from, bent, 0.0, 1e30, false, rng);
        [ForceUnroll] for (uint k = 0; k < 2u; ++k) if (metAt[k] >= 0.0) { if (metAt[k] <= h.t) o.light += through * met[k]; metAt[k] = -1.0; }
        if (bare) {
            if (all(absorbs == 0.0)) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], from, bent, t) && t.reach <= h.t) o.light += through * t.light; }
            if (h.any()) through *= exp(-absorbs * h.t);
        }
        if (b == 0u) o.reach = h.t, o.met.body = h.body, o.met.prim = h.prim, o.met.bary = h.bary;
        if (!h.any()) { if ((S->choices & kSkyLight) != 0u) o.light += through * skyFrom(S->skies[instant], way); break; }
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -bent, wide);
        if (at.clear > 0.0) {
            const float2 u = rng.two();
            const Onward on = onward(at, u, rng.one());
            o.light += through * at.emitted;
            through *= on.through, way = on.way, from = leaving(at, way), g = at.g, bare = true, absorbs = on.inside ? at.absorbs : 0.0;
            continue;
        }
        bare = false;
        Answer how;
        Surface m = at;
        m.s.gloss = 1.0;
        const bool ends = c.steps > 0u && followed >= c.steps;
        float weight;
        const float which = rng.one();
        const float3 lamps = lampRay(m, slot, instant, moment, float3(which, rng.two()), how, weight, ends);
        o.light += through * (at.emitted + lamps * (how.matte + how.mirrored * (ends ? 1.0 : weight)));
        // The matte part gives back what the cell got; the mirrored part looks on, one of the two by chance.
        const float a = luminance(at.s.mirrored), whole = a + luminance(at.s.matte), gloss = whole > 0.0 ? a / whole : 0.0;
        if (whole <= 0.0) break;
        if (ends) { float3 even; aroundAt(c, at, h, rng, even); o.light += through * even * (at.s.matte + at.s.mirrored); break; }
        from = leaving(at, at.g), g = at.g;
        if (rng.one() < gloss) {
            ++followed;
            Answer r;
            float density;
            way = wayAlong(c, m, rng.two(), instant, rng, r, density);
            if (!(r.density > 0.0)) break;
            through *= r.mirrored / (density * gloss);
            if (c.ways != nullptr && taken < 4u && at.s.width >= c.ways.least) froms[taken] = at.at, sides[taken] = at.g, ways[taken] = way, hads[taken] = o.light, throughs[taken] = through, ++taken;
            uint found_ = 0u;
            [loop] for (uint j = 0; j < min(S->nlamps, kLamps) && found_ < 2u; ++j) {
                Towards w;
                if (meetsLamp(S->lamps[instant * S->nlamps + j], at.at, way, w)) met[found_] = w.light * (r.density / (r.density + chanceOf(j, at, instant) * w.density)), metAt[found_] = w.reach, ++found_;
            }
            wide = min(at.s.width, 1.0) * c.wide;
            continue;
        }
        through *= at.s.matte / (1.0 - gloss);
        float3 around;
        if (aroundAt(c, at, h, rng, around) && (h.t > c.far * c.size || b >= 15u)) { o.light += through * around; break; }
        const float2 d = disc(rng.two());
        way = basisOf(at.n).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
        wide = c.blunt;
    }
    [loop] for (uint k = 0; k < taken; ++k) learned(*c.ways, froms[k], sides[k], ways[k], (o.light - hads[k]) / max(throughs[k], 1e-6), instant);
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
        Rng rng = rngOf(px, p.seed + k, 0x5bd1e995u);  // the same ways at every time, so that only what moved makes new cells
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
        Rng rng = rngOf(uint2(i, p.y), p.seed + k, 0x2545f491u);  // by the cell, so that at every time its rays go the same ways
        const Spot s = c.spots[i * kSpots + k % max(n, 1u)];
        Surface q = surfaceOf(S, instant, s.body, s.prim, s.bary, octahedral(s.side));
        const float2 d = disc(evenly(k, pcg(i + pcg(p.seed))));
        const float3 way = basisOf(q.n).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
        const float3 l = bringFrom(c, leaving(q, q.g), q.g, way, p.slot, instant, p.moment, rng).light;
        if (all(l < 1e9)) sum += l;
    }
    c.next[i] = float4(sum / float(p.n), 1.0);
}

// The cells' light at a time: a: float4, by few rays, changed; b: by the same rays at the first time; c: by many rays at the first time. a += c - b
[shader("compute")]
[numthreads(64, 1, 1)]
void csMoved(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + t.y * 4096u * 64u;
    if (i >= p.x) return;
    float4* a = (float4*)p.a + i;
    const float4 few = ((float4*)p.b)[i], many = ((float4*)p.c)[i];
    if ((*a).w > 0.0 && few.w > 0.0 && many.w > 0.0) (*a).rgb = max((*a).rgb + many.rgb - few.rgb, 0.0);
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
// LISTED: c: the pixels (uint), x of them, each by y >> 8 threads of n samples; their Sum lie in the threads' order
[shader("compute")]
#ifdef LISTED
[numthreads(64, 1, 1)]
#else
[numthreads(8, 8, 1)]
#endif
void csGather(uint3 t : SV_DispatchThreadID) {
#ifdef LISTED
    const uint at = t.x + t.y * 4096u * 64u;
    const uint threads = p.y >> 8;
    if (at >= p.x * threads) return;
    const uint i = ((uint*)p.c)[at / threads], from_ = p.seed + (at % threads) * p.n;
    const uint2 px = uint2(i % S->width, i / S->width);
#else
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint2 px = t.xy;
    const uint i = pixelOf(px), from_ = p.seed;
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
    const uint first = alongZ(px) * p.z + from_;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, from_ + k, p.frame ^ 0x1b873593u);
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
        if ((p.y & 1u) != 0u) c.seen[((px.y / c.tile) * c.across + px.x / c.tile) * kBins * kBins + bin].add(luminance(o.light) / density);
    }
#ifdef LISTED
    Sum* o = (Sum*)p.b + at;
#else
    Sum* o = (Sum*)p.b + i;
#endif
    o.matte += s.matte, o.mattes += s.mattes, o.near += s.near, o.n += s.n;
}

// ---- what has changed between two views: the light of a sample now less the same sample's at the times of the views, by their weights -----------------
float3 changeOf(Cells c, Frame* frames, Pair two, Vis v, Surface q, Basis basis, bool about, uint2 px, uint s, uint all, out float reach) {
    const uint instant = instantOf(p.frame);
    const float2 d = disc(evenly(alongZ(px) * all + s, pcg(p.frame ^ 0x51f15e5u)));
    const float3 way = basis.outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
    const Rng rng = rngOf(px, p.seed + s, p.frame ^ 0x3c6ef372u);
    Rng same = rng;
    const Brought o = bringFrom(c, leaving(q, q.g), q.g, way, p.slot, instant, p.moment, same);
    reach = o.reach;
    float3 l = o.light * S->cameras[instant].exposure;
    [loop] for (uint k = 0; k < 2u; ++k) {
        const uint at_ = k == 0u ? two.ka : two.kb;
        if (at_ == ~0u) continue;
        const Frame f = frames[at_];
        const uint then = instantOf(f.frame);
        const float3 n = placeAt(v, then).n;
        // The place turns with its thing; the sample's way only as far as it must: the light around stays where it is.
        const float3 up = about ? -n : n, w = dot(way, up) > 0.0 ? way : reflect(way, up);
        const Surface r = surfaceOf(S, then, v.body, v.prim, v.bary, up);
        same = rng;
        c.mix = f.mix;
        if (f.cells != nullptr) c.light = f.cells, c.mix = 0.0;
        l -= bringFrom(c, leaving(r, r.g), r.g, w, f.slot, then, p.moment, same).light * S->cameras[then].exposure * (k == 0u ? two.wa : two.wb);
    }
    return l;
}
// a: this frame's Vis; b: its Geo; c: Frame[n], the views; d: Cells; e: Light out, the views' light laid on this frame as csWindow does; f: Light out, the change; x: as csWindow's; y: samples
[shader("compute")]
[numthreads(8, 8, 1)]
void csChange(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    const Geo own = ((Geo*)p.b)[i];
    Light change = {}, there = {};
    if (own.body != ~0u) {
        const bool about = turnedAt(v, own);
        const Pair two = pairOf((Frame*)p.c, p.n, v, t.xy, about, float(p.x) / 256.0);
        there = two.all().mean();
        if (float(there.n) > 0.0 && p.y > 0u) {
            const Surface q = seenAt(v, instant);
            const Basis basis = basisOf(q.n);
            const Cells c = *(Cells*)p.d;
            float3 sum = 0.0;
            float squares = 0.0, near = 0.0, reach;
            [loop] for (uint s = 0; s < p.y; ++s) {
                const float3 l = changeOf(c, (Frame*)p.c, two, v, q, basis, about, t.xy, s, p.y, reach);
                if (!all(abs(l) < 1e9)) continue;
                sum += l, squares += luminance(l) * luminance(l), near += 1.0 / max(reach, 1e-3);
            }
            const float by = 1.0 / float(p.y);
            change.matte = H3(clamp(sum * by, -6e4, 6e4)), change.mattes = H(min(sqrt(squares * by / float(p.y)), 6e4)), change.near = H(min(near * by, 6e4)), change.n = H(float(p.y));
        }
    }
    ((Light*)p.e)[i] = there;
    ((Light*)p.f)[i] = change;
}

// ---- which places a view between two others must light itself: those that neither shows, and those whose light has moved on otherwise than evenly.
// The second are found by tiles, from samples of the change; and asked only where the two views are the nearest there can be, since a wider pair was found good before.
struct Tested { Atomic<float> change, squares, light, n; };
// a, b, c, d, x as csChange; e: Tested by tile; f: uint a pixel out: 0 nothing sees it, 1 the pair will do, 2 to be judged by its tile, 3 none; y: samples; z: the gap that is asked; h: 1 in how many pixels is a sample
[shader("compute")]
[numthreads(8, 8, 1)]
void csTest(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    const Geo own = ((Geo*)p.b)[i];
    uint say = 0u;
    if (own.body != ~0u) {
        const bool about = turnedAt(v, own);
        const Pair two = pairOf((Frame*)p.c, p.n, v, t.xy, about, float(p.x) / 256.0);
        const Taken there = two.all();
        say = !(there.sum > 0.0) ? 3u : two.gap == p.z || two.gap == 0u ? 2u : 1u;
        if (say == 2u && p.y > 0u) {
            const Cells c = *(Cells*)p.d;
            const Surface q = seenAt(v, instant);
            const Basis basis = basisOf(q.n);
            Tested* tile = (Tested*)p.e + (t.y / c.tile) * c.across + t.x / c.tile;
            float reach;
            [loop] for (uint s = 0; s < p.y; ++s) {
                const float l = luminance(changeOf(c, (Frame*)p.c, two, v, q, basis, about, t.xy, s, p.y, reach));
                if (!(abs(l) < 1e9)) continue;
                tile.change.add(l), tile.squares.add(l * l), tile.light.add(luminance(there.matte / there.sum)), tile.n.add(1.0);
            }
        }
    }
    ((uint*)p.f)[i] = say;
}
// a: Tested; b: the pixels' words; c: the list out; d: Cells; e: its length; y: by how much light may differ, in 1024ths
[shader("compute")]
[numthreads(8, 8, 1)]
void csNeeds(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), say = ((uint*)p.b)[i];
    if (say < 2u) return;
    if (say == 2u) {
        const Cells c = *(Cells*)p.d;
        const int2 down = int2(int(c.across), int((S->height + c.tile - 1u) / c.tile)), at = int2(t.xy / c.tile);
        float change = 0.0, squares = 0.0, light = 0.0, n = 0.0;
        [loop] for (int y = -1; y <= 1; ++y)
            [loop] for (int x = -1; x <= 1; ++x) {
                const int2 q = at + int2(x, y);
                if (any(q < 0) || any(q >= down)) continue;
                Tested* o = (Tested*)p.a + q.y * c.across + q.x;
                const float w = x == 0 && y == 0 ? 2.0 : 1.0;
                change += o.change.load() * w, squares += o.squares.load() * w * w, light += o.light.load() * w, n += o.n.load() * w;
            }
        if (n <= 0.0 || abs(change) - 2.0 * sqrt(squares) < float(p.y) / 1024.0 * light) return;
    }
    uint k;
    InterlockedAdd(((uint*)p.e)[0], 1u, k);
    ((uint*)p.c)[k] = i;
}

// ---- the same asked of the cells: over the time between the two views about a frame, does the light of the cells about a place go evenly from the one to the other?
struct Then { float4* light; uint frame, pad; };   // the cells' light at a frame
float brightnessOf(float3 l) { return 255.0 * luminance(encoded(agxFilm(l))); }
float3 lightAt(float3 light[17], uint first, uint every, uint last, uint frame) { const uint m = min((frame - first) / every, last); return lerp(light[m], light[min(m + 1u, last)], float((frame - first) % every) / float(every)); }
struct Asked { Frame* views; Then* times; uint nviews, ntimes; uint every, code; uint* words; };
// a: Vis; b: Geo; c: Asked: the views about this frame, the times at which the cells are lit about them (in order, `every` frames apart), and by how many 1024ths of a code the light may be off;
// d: Cells; e: Light, as the views have it (none: to be lit in any case); f: the list out; g: its length, and that of h; h: another list, or 0: the places that are held but uneven go there; x: as csWindow's.
// A place is asked about the two views it is read from: at a frame at which the cells are lit, for all such times between those, so that what is lit now serves the frames about it; else for this frame alone.
bool uneven(Cells c, Asked ask, Vis v, bool about, Pair two) {
    const uint first = ask.times[0].frame, now = p.frame;
    const uint ta = two.ka == ~0u ? ask.views[two.kb].frame : ask.views[two.ka].frame, tb = two.kb == ~0u ? ta : ask.views[two.kb].frame, lo = min(ta, now), hi = max(tb, now);
    const uint m0 = (lo - first) / ask.every, m1 = min((hi - first + ask.every - 1u) / ask.every, ask.ntimes - 1u);
    const bool all_times = (now - first) % ask.every == 0u && two.ka != ~0u && two.kb != ~0u;
    const float3 colour = seenAt(v, instantOf(p.frame)).s.matte;
    // The mean over the cells about the place, as far as two away: a cell's few rays say little by themselves.
    Rng rng = rngOf(uint2(0u), 0x5a11u, 0u);  // the same offsets for all pixels: places that lie together are asked for together, and filter each other
    float off[17], held = 0.0, off_now = 0.0;
    for (uint m = 0; m < 17u; ++m) off[m] = 0.0;
    [loop] for (uint k = 0; k < 12u; ++k) {
        const float2 u = (rng.two() - 0.5) * 4.0 * c.size;
        float3 light[17];
        bool all_ = true;
        [loop] for (uint m = m0; m <= m1 && all_; ++m) {
            const uint at_ = instantOf(ask.times[m].frame);
            Place q = placeAt(v, at_);
            if (about) q.n = -q.n;
            const Basis basis = basisOf(q.n);
            const int j = found(c, q.at + basis.x * u.x + basis.y * u.y, q.n);
            all_ = j >= 0 && ask.times[m].light[j].w > 0.0;
            if (all_) light[m] = ask.times[m].light[j].rgb * colour * S->cameras[at_].exposure;
        }
        if (!all_) continue;
        held += 1.0;
        const float3 la = lightAt(light, first, ask.every, m1, ta), lb = lightAt(light, first, ask.every, m1, tb);
        const float span = max(float(tb) - float(ta), 1.0);
        off_now += brightnessOf(lightAt(light, first, ask.every, m1, now)) - brightnessOf(lerp(la, lb, (float(now) - float(ta)) / span));
        if (all_times) [loop] for (uint m = m0; m <= m1; ++m) {
            const float at_ = float(ask.times[m].frame);
            if (at_ > float(ta) && at_ < float(tb)) off[m] += brightnessOf(light[m]) - brightnessOf(lerp(la, lb, (at_ - float(ta)) / span));
        }
    }
    bool asks = abs(off_now) * 1024.0 > float(ask.code) * held;
    [loop] for (uint m = m0; m <= m1; ++m) if (abs(off[m]) * 1024.0 > float(ask.code) * held) asks = true;
    return asks;
}
// First for a pixel of each 4 x 4 (BLOCKS; c.across: how many of them lie in a row; c.list: their words): the others that see the same thing in the same two views take its word.
[shader("compute")]
[numthreads(8, 8, 1)]
void csUneven(uint3 t : SV_DispatchThreadID) {
#ifdef BLOCKS
    t.xy = t.xy * 4u + 2u;
#endif
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
    const Cells c = *(Cells*)p.d;
    const Asked ask = *(Asked*)p.c;
    uint* word = ask.words + (t.y / 4u) * ((S->width + 3u) / 4u) + t.x / 4u;
    const Vis v = ((Vis*)p.a)[i];
    const Geo own = ((Geo*)p.b)[i];
    if (own.body == ~0u) return;
    bool asks = float(((Light*)p.e)[i].n) <= 0.0;
    if (!asks) {
        const bool about = turnedAt(v, own);
        const Pair two = pairOf(ask.views, ask.nviews, v, t.xy, about, float(p.x) / 256.0);
        const uint mark = 1u | (two.ka & 31u) << 2 | (two.kb & 31u) << 7 | own.body << 12;
#ifdef BLOCKS
        *word = mark | (uneven(c, ask, v, about, two) ? 2u : 0u);
        return;
#else
        asks = (*word & ~2u) == mark ? (*word & 2u) != 0u : uneven(c, ask, v, about, two);
#endif
    }
#ifndef BLOCKS
    if (!asks) return;
    const bool mends = p.h != nullptr && float(((Light*)p.e)[i].n) > 0.0;
    uint at;
    InterlockedAdd(((uint*)p.g)[mends ? 1 : 0], 1u, at);
    ((uint*)(mends ? p.h : p.f))[at] = i;
#endif
}
// What has changed at the places of a list since the views about them were lit. a, b, c, d, x as csChange's; e: Light out, the change; f: the list, z of it; y: samples; n: views
[shader("compute")]
[numthreads(64, 1, 1)]
void csMend(uint3 t : SV_DispatchThreadID) {
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.z) return;
    const uint i = ((uint*)p.f)[which], instant = instantOf(p.frame);
    const uint2 px = uint2(i % S->width, i / S->width);
    const Vis v = ((Vis*)p.a)[i];
    const bool about = turnedAt(v, ((Geo*)p.b)[i]);
    const Pair two = pairOf((Frame*)p.c, p.n, v, px, about, float(p.x) / 256.0);
    const Surface q = seenAt(v, instant);
    const Basis basis = basisOf(q.n);
    const Cells c = *(Cells*)p.d;
    float3 sum = 0.0;
    float squares = 0.0, near = 0.0, reach;
    [loop] for (uint s = 0; s < p.y; ++s) {
        const float3 l = changeOf(c, (Frame*)p.c, two, v, q, basis, about, px, s, p.y, reach);
        if (!all(abs(l) < 1e9)) continue;
        sum += l, squares += luminance(l) * luminance(l), near += 1.0 / max(reach, 1e-3);
    }
    const float by = 1.0 / float(p.y);
    Light o = {};
    o.matte = H3(clamp(sum * by, -6e4, 6e4)), o.mattes = H(min(errorOf(luminance(sum), squares, float(p.y)), 6e4)), o.near = H(min(near * by, 6e4)), o.n = H(float(p.y)), o.pair = H(two.ka == ~0u ? 2.0 : two.wb);
    ((Light*)p.e)[i] = o;
}
// d = a + b, both Light, at the pixels of the list c, x of them
[shader("compute")]
[numthreads(64, 1, 1)]
void csMended(uint3 t : SV_DispatchThreadID) {
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.x) return;
    const uint i = ((uint*)p.c)[which];
    Light o = ((Light*)p.a)[i];
    o.matte = H3(max(float3(o.matte) + float3(((Light*)p.b)[i].matte), 0.0));
    ((Light*)p.d)[i] = o;
}

float3 lightOf(float3 l) { const float b = luminance(l); return float3(b, b * b, 1.0); }
float3 brightness(float3 shown) { const float b = 255.0 * luminance(encoded(shown)); return float3(b, b * b, 1.0); }
// The pixels whose error is over y 1024ths of a code: b as csFilm's; e: the list out; f: its length. The error is that of the 3 x 3 about a pixel.
[shader("compute")]
[numthreads(8, 8, 1)]
void csAsk(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    // Of the 7 x 7 about it, since a pixel's own few samples may all have missed what is rare; told in codes at its own brightness.
    float error2 = 0.0, light = 0.0, n = 0.0;
    [loop] for (int y = -3; y <= 3; ++y)
        [loop] for (int x = -3; x <= 3; ++x) {
            const float3 s = ((float3*)p.b)[pixelOf(uint2(clamp(int2(t.xy) + int2(x, y), int2(0), int2(S->width, S->height) - 1)))];
            const float w = exp(-0.15 * float(x * x + y * y));
            error2 += w * max(s.y / s.z - (s.x / s.z) * (s.x / s.z), 0.0) / max(s.z - 1.0, 1.0), light += w * s.x / s.z, n += w;
        }
    light /= n;
    const float code = 255.0 * (encoded(agxFilm(light + sqrt(error2 / n))).g - encoded(agxFilm(light)).g);
    if (code * 1024.0 <= float(p.y)) return;
    uint at;
    InterlockedAdd(((uint*)p.f)[0], 1u, at);
    ((uint*)p.e)[at] = pixelOf(t.xy);
}

// What one ray brings the way a surface mirrors, its own colour of mirroring taken out; the lamps that the ray meets with their share beside lampRay's.
// moves: in: how the place itself moves in a frame; out: by how much what the ray met shifts in it, seen from the place.
float3 shiftOf(Vis v, uint instant) { const uint next = instant + S->moments < S->frames * S->moments ? instant + S->moments : instant - S->moments; return placeAt(v, next).at - placeAt(v, instant).at; }
float3 mirroredRay(Cells c, Surface at, uint slot, uint instant, uint moment, float2 u, inout Rng rng, out float reach) { float3 none = 0.0; float moves; return mirroredRay(c, at, slot, instant, moment, u, rng, reach, false, none, moves); }
float3 mirroredRay(Cells c, Surface at, uint slot, uint instant, uint moment, float2 u, inout Rng rng, out float reach, bool follows, float3 shift, out float moves) {
    reach = 1e30, moves = 0.0;
    Surface m = at;
    m.s.gloss = 1.0;
    Answer a;
    float density;
    const float3 way = wayAlong(c, m, u, instant, rng, a, density);
    if (!(a.density > 0.0) || !(luminance(at.s.mirrored) > 0.0)) return 0.0;
    const Brought o = bringFrom(c, leaving(at, at.g), at.g, way, slot, instant, moment, rng, at.s.width);
    reach = o.reach;
    if (follows && o.met.body != ~0u) { const float3 d = shiftOf(o.met, instant) - shift; moves = length(d - way * dot(d, way)) / max(o.reach, 1e-3); }
    float3 l = o.light;
    [loop] for (uint j = 0; j < min(S->nlamps, kLamps); ++j) {
        Towards w;
        if (!meetsLamp(S->lamps[instant * S->nlamps + j], at.at, way, w) || w.reach > o.reach) continue;
        l += w.light * (a.density / (a.density + chanceOf(j, at, instant) * w.density));
    }
    if (c.ways != nullptr && at.s.width >= c.ways.least) learned(*c.ways, at.at, at.g, way, l, instant);
    return l * without(a.mirrored / density, at.s.mirrored);
}

// What a denoiser is told of a pixel: the colour of what its samples see and which way that faces, each a mean over them. f: float3[2 a pixel], added to; or 0.
void told(uint i, float3 colour, float3 n) { if (p.f == nullptr) return; float3* o = (float3*)p.f + 2u * i; o[0] += saturate(colour); o[1] += n; }

float3 lampChance(uint i) { return float3(evenly(i, pcg(p.frame ^ 0x77u)).x, evenly(i, pcg(p.frame ^ 0x99u))); }

// ---- the picture, whole: every sample its own place in the pixel, on the lens and in the shutter; what it sees is lit by a lamp's ray, by a ray the way it
// mirrors, and for the rest by the light that is kept. a: float4[2 a pixel], as csTruth's; b, c, d, x as csWindow's and csChange's (b: unused); n samples, z of them in all;
// b: float3 a pixel, added to: how bright each sample is as shown, its square, 1. LISTED: e: the pixels, y of them
[shader("compute")]
#ifdef LISTED
[numthreads(64, 1, 1)]
#else
[numthreads(8, 8, 1)]
#endif
void csFilm(uint3 t : SV_DispatchThreadID) {
#ifdef LISTED
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.y) return;
    const uint i = ((uint*)p.e)[which];
    t.xy = uint2(i % S->width, i / S->width);
#else
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
#endif
    float3 asShown = 0.0;
    const Cells cells = *(Cells*)p.d;
    const uint first = alongZ(t.xy) * p.z + p.seed;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(t.xy, p.seed + k, p.frame ^ 0x7f4a7c15u);
        // The moments follow each other through a pixel's samples, so each is met as often as another.
        const uint moment = (first + k + pcg(p.frame)) % S->moments, instant = p.frame * S->moments + moment;
        const Camera c = S->cameras[instant];
        const float2 within = evenly(first + k, pcg(p.frame));
        float4* sum = (float4*)p.a + sumOf(i, within);
        const Eye e = eyeOf(c, float2(t.xy) + within, evenly(first + k, pcg(p.frame ^ 0x33u)));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
        if (!h.any()) { sum[1] += float4(S->skies[instant].background.rgb, 1.0); asShown += brightness(S->skies[instant].background.rgb); continue; }
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
        told(i, at.clear > 0.0 ? 1.0 : at.s.matte + at.s.mirrored, at.n);
        if (at.unlit) { sum[1] += float4(at.base, 1.0); asShown += brightness(at.base); continue; }
        if (at.clear > 0.0) {
            const float2 u = evenly(first + k, pcg(p.frame ^ 0x55u));
            const Onward on = onward(at, u, rng.one());
            const float3 whole = (at.emitted + on.through * bringFrom(cells, leaving(at, on.way), at.g, on.way, p.slot, instant, moment, rng, at.s.width, true, on.inside ? at.absorbs : 0.0).light) * c.exposure;
            if (all(whole == whole)) sum[0] += float4(whole, 1.0), asShown += lightOf(whole);
            sum[1].w += 1.0;
            continue;
        }
        Surface m = at;
        m.s.gloss = 1.0;
        Answer how;
        float weight;
        const float3 lamp = lampRay(m, p.slot, instant, moment, lampChance(first + k), how, weight);
        float3 whole = at.emitted + lamp * (how.matte + how.mirrored * weight);
        float reach;
        whole += at.s.mirrored * mirroredRay(cells, at, p.slot, instant, moment, evenly(first + k, pcg(p.frame ^ 0x55u)), rng, reach);
        // The light from all round: as the views about this frame hold it; where none does, the cell's.
        Vis v;
        v.body = h.body, v.prim = h.prim, v.bary = h.bary;
        const bool about = dot(placeAt(v, instant).n, at.n) < 0.0;
        const Taken r = pairOf((Frame*)p.c, p.x, v, uint2(~0u), about, 2.0).all();
        float3 round = 0.0;
        if (r.sum > 0.0) round = r.matte / r.sum / c.exposure;
        else aroundAt(cells, at, h, rng, round);
        whole += round * at.s.matte;
        if (all(whole == whole)) sum[0] += float4(whole * c.exposure, 1.0), asShown += lightOf(whole * c.exposure);
        sum[1].w += 1.0;
    }
    ((float3*)p.b)[i] += asShown;
}

// ==== the same picture with its light found apart from its samples ==========================================================================================
// A frame's light is found once, for what the pixels' middles see at one instant through the middle of the lens: from all round (the views, csWindow), from the lamps
// and by mirroring (csShine), and is shared with the frames about it and over the picture. The picture's samples, over the pixel, the lens and the shutter, then only see: each takes
// the light of the place it meets. What mirrors more sharply than `sharp` (GGX's alpha) keeps its own rays, since its picture changes within a pixel.
float widthOf(uint body, uint instant) { const float r = S->materials[(instant / S->moments) * S->nbodies + S->bodies[body].material].rough; return max(r * r, 0.002); }
float sharpest() { return float(p.y >> 16) / 65536.0; }
bool lampsAsked() { return (p.y & 1u) != 0u; }  // by each of the picture's samples, for the edges of shadows: csShine then leaves their rays out

// a: Vis; b: Geo; d: Cells; e: Light out: `matte` the lamps' light on what is matte, `mirrored` all that is mirrored, `near` of the latter; n samples; y: sharp in its upper half.
// LISTED: c: the pixels, x of them: n samples from the z-th on, joined with what e holds
[shader("compute")]
#ifdef LISTED
[numthreads(64, 1, 1)]
#else
[numthreads(8, 8, 1)]
#endif
void csShine(uint3 t : SV_DispatchThreadID) {
#ifdef LISTED
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.x) return;
    const uint i = ((uint*)p.c)[which], from_ = p.z;
    t.xy = uint2(i % S->width, i / S->width);
#else
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), from_ = 0u;
#endif
    const uint instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    Light o = {};
    if (((Geo*)p.b)[i].body != ~0u) {
        const Cells cells = *(Cells*)p.d;
        const Surface q = seenAt(v, instant);
        const float exposure = S->cameras[instant].exposure;
        const bool own = q.s.width < sharpest();
        Surface m = q;
        m.s.gloss = 1.0;
        float3 matte = 0.0, mirrored = 0.0;
        float2 squares = 0.0;
        float near = 0.0, moved = 0.0;
        const float3 shift = shiftOf(v, instant);
        const uint first = alongZ(t.xy) * p.n;
        [loop] for (uint k = 0; k < p.n; ++k) {
            Rng rng = rngOf(t.xy, p.seed + from_ + k, p.frame ^ 0x2c1b3c6du);
            Answer how;
            float weight, reach, moves;
            float3 lamp = 0.0;
            how = {}, weight = 0.0;
            if (!lampsAsked()) lamp = lampRay(m, p.slot, instant, p.moment, lampChance(first + k), how, weight) * exposure;
            const float3 a = lamp * without(how.matte, q.s.matte);
            float3 b = 0.0;
            if (!own) {
                b = lamp * weight * without(how.mirrored, q.s.mirrored) + mirroredRay(cells, q, p.slot, instant, p.moment, evenly(first + k, pcg(p.frame ^ 0x55u ^ from_ << 16)), rng, reach, true, shift, moves) * exposure;
                near += 1.0 / max(reach, 1e-3), moved += min(moves, 1e3);
            }
            if (!all(a + b < 1e9)) continue;
            matte += a, mirrored += b, squares += float2(luminance(a) * luminance(a), luminance(b) * luminance(b));
        }
        const float n = float(p.n);
        o.matte = H3(min(matte / n, 6e4)), o.mirrored = H3(min(mirrored / n, 6e4)), o.near = H(min(near / n, 6e4)), o.moves = H(moved / n), o.n = H(n);
        o.mattes = H(min(errorOf(luminance(matte), squares.x, n), 6e4)), o.mirroreds = H(min(errorOf(luminance(mirrored), squares.y, n), 6e4));
#ifdef LISTED
        const Light had = ((Light*)p.e)[i];
        const float a = float(had.n) / (float(had.n) + n), b = 1.0 - a;
        o.matte = H3(float3(had.matte) * a + float3(o.matte) * b), o.mirrored = H3(float3(had.mirrored) * a + float3(o.mirrored) * b), o.near = H(float(had.near) * a + float(o.near) * b), o.moves = H(float(had.moves) * a + float(o.moves) * b);
        o.mattes = H(length(float2(float(had.mattes) * a, float(o.mattes) * b))), o.mirroreds = H(length(float2(float(had.mirroreds) * a, float(o.mirroreds) * b))), o.n = H(float(had.n) + n);
#endif
    }
    ((Light*)p.e)[i] = o;
}
// The pixels whose mirrored light would show an error over y 1024ths of a code. a: Vis; b: Geo; c: Light, csShine's; d: Light, from all round; e: the list out; f: its length.
// The error is that of the 5 x 5 about a pixel on its thing, so a spark that one pixel missed is known from its neighbours.
[shader("compute")]
[numthreads(8, 8, 1)]
void csDim(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame), body = ((Geo*)p.b)[i].body;
    if (body == ~0u) return;
    float3 mirrored = 0.0;
    float error2 = 0.0, n = 0.0;
    [loop] for (int y = -2; y <= 2; ++y)
        [loop] for (int x = -2; x <= 2; ++x) {
            const uint j = pixelOf(uint2(clamp(int2(t.xy) + int2(x, y), int2(0), int2(S->width, S->height) - 1)));
            if (((Geo*)p.b)[j].body != body) continue;
            const Light l = ((Light*)p.c)[j];
            mirrored += float3(l.mirrored), error2 += float(l.mirroreds) * float(l.mirroreds), n += 1.0;
        }
    if (error2 <= 0.0) return;
    const Surface q = seenAt(((Vis*)p.a)[i], instant);
    const float3 rest = q.emitted * S->cameras[instant].exposure + float3(((Light*)p.d)[i].matte) * q.s.matte, whole = rest + mirrored / n * q.s.mirrored;
    const float code = brightness(agxFilm(whole + sqrt(error2 / n) * q.s.mirrored)).x - brightness(agxFilm(whole)).x;
    if (code * 1024.0 <= float(p.y)) return;
    uint at;
    InterlockedAdd(((uint*)p.f)[0], 1u, at);
    ((uint*)p.e)[at] = i;
}
// As csWindow, but what is mirrored is taken from another frame only as far as the lobe looks the same way there. a: Vis; b: Geo; c: Frame[n]; d: Light out; x: as csWindow's
[shader("compute")]
[numthreads(8, 8, 1)]
void csShineWindow(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    const Geo own = ((Geo*)p.b)[i];
    Taken l = {}, m = {};
    if (own.body != ~0u) {
        const bool about = turnedAt(v, own);
        const float width = widthOf(v.body, instant);
        const Place here = placeAt(v, instant);
        const float3 back = reflect(-toEye(S->cameras[instant], here.at), here.n);
        // How what is mirrored here shifts in a frame, from the 3 x 3 about it (one pixel's few rays may have missed the thing that moves).
        float moves = 0.0, seen = 0.0;
        [loop] for (int y = -1; y <= 1; ++y)
            [loop] for (int x = -1; x <= 1; ++x) {
                const uint j = pixelOf(uint2(clamp(int2(t.xy) + int2(x, y), int2(0), int2(S->width, S->height) - 1)));
                if (((Geo*)p.b)[j].body == own.body) moves += float(((Frame*)p.c)[0].light[j].moves), seen += 1.0;
            }
        moves /= max(seen, 1.0);
        [loop] for (uint k = 0; k < p.n; ++k) {  // the first is this frame's own
            const Frame f = ((Frame*)p.c)[k];
            const Taken o = takenFrom(f, v, t.xy, about, float(p.x) / 256.0);
            l.add(o);
            const Place there = placeAt(v, instantOf(f.frame));
            const float off = length(reflect(-toEye(S->cameras[instantOf(f.frame)], there.at), there.n) - back) / (0.35 * width);
            const float gone = p.y == 0u ? 0.0 : max(moves, o.sum > 0.0 ? o.moves / o.sum : 0.0) * abs(float(f.frame) - float(p.frame)) / (0.35 * width);
            const float w = exp(-off * off - gone * gone);
            if (w < 0.01) continue;
            Taken s = o;
            s.matte *= w, s.mirrored *= w, s.errors *= w * w, s.near *= w, s.moves *= w, s.sum *= w, s.squares *= w * w;
            m.add(s);
        }
    }
    Light o = l.mean();
    const Light r = m.mean();
    o.mirrored = r.mirrored, o.mirroreds = r.mirroreds, o.near = r.near, o.moves = r.moves;
    ((Light*)p.d)[i] = o;
}
// Over the picture. a: Geo; b: Light in; c: Light out; n: pixels between taps; x: how much of its lobe's width what is mirrored may shift from tap to tap, in 256ths; y: how far apart in light, in 16ths of the error
[shader("compute")]
[numthreads(8, 8, 1)]
void csShineOver(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Geo own = ((Geo*)p.a)[i];
    const Light mid = ((Light*)p.b)[i];
    Light o = mid;
    if (own.body != ~0u) {
        const Camera c = S->cameras[instant];
        const float3 at = whereOf(c, float2(t.xy) + 0.5, own.z), n = octahedral(own.normal);
        const float pixel = length(c.down) / float(S->height) * own.z, lobe = float(p.x) / 256.0 * widthOf(own.body, instant);
        float2 error2 = 0.0;
        float near = 0.0, seen = 0.0;
        [loop] for (int y = -1; y <= 1; ++y)
            [loop] for (int x = -1; x <= 1; ++x) {
                const uint j = pixelOf(uint2(clamp(int2(t.xy) + int2(x, y), int2(0), int2(S->width, S->height) - 1)));
                if (((Geo*)p.a)[j].body != own.body) continue;
                const Light l = ((Light*)p.b)[j];
                error2 += float2(l.mattes, l.mirroreds) * float2(l.mattes, l.mirroreds), near += float(l.near), seen += 1.0;
            }
        const float2 light = float2(luminance(float3(mid.matte)), luminance(float3(mid.mirrored)));
        const float2 apart = float(p.y) / 16.0 * (sqrt(error2 / seen) + 0.002 * light + 1e-6);
        const float nearest = max(near / seen, 1e-3);
        static const float spread[3] = { 0.375, 0.25, 0.0625 };
        float3 matte = 0.0, mirrored = 0.0;
        float2 errors = 0.0, sum = 0.0;
        near = 0.0;
        [loop] for (int y = -2; y <= 2; ++y)
            [loop] for (int x = -2; x <= 2; ++x) {
                const int2 xy = int2(t.xy) + int2(x, y) * int(p.n);
                if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
                const uint j = pixelOf(uint2(xy));
                const Geo g = ((Geo*)p.a)[j];
                if (g.body != own.body) continue;
                const float3 way = whereOf(c, float2(xy) + 0.5, g.z) - at;
                const float bend = max(1.0 - dot(octahedral(g.normal), n), 0.0);
                const float base = spread[abs(x)] * spread[abs(y)] * exp(-abs(dot(way, n)) / (pixel * (0.5 + 0.5 * float(p.n)) + 1e-6));
                if (base < 1e-4) continue;
                const Light l = ((Light*)p.b)[j];
                const float2 value = float2(luminance(float3(l.matte)), luminance(float3(l.mirrored)));
                float2 w = base * float(l.n) * exp(-abs(value - light) / apart);
                // The lamps' light turns with the surface slowly; a lobe's picture by twice the bend, and with the place by what is near.
                const float turned2 = 8.0 * bend, off = length(way) * nearest;
                w.x *= exp(-bend * 40.0), w.y *= exp(-(turned2 + off * off) / (lobe * lobe));
                matte += float3(l.matte) * w.x, mirrored += float3(l.mirrored) * w.y, near += float(l.near) * w.y, sum += w;
                errors += float2(l.mattes, l.mirroreds) * float2(l.mattes, l.mirroreds) * w * w;
            }
        if (sum.x > 0.0) o.matte = H3(matte / sum.x), o.mattes = H(sqrt(errors.x) / sum.x);
        if (sum.y > 0.0) o.mirrored = H3(mirrored / sum.y), o.mirroreds = H(sqrt(errors.y) / sum.y), o.near = H(near / sum.y);
    }
    ((Light*)p.c)[i] = o;
}
// The picture's samples. a: float4[2 a pixel], as csTruth's; b: float3 a pixel, as csFilm's; c: Frame[2]: this frame's round light, its lamps' and mirrored; d: Cells; n samples, z of them in all;
// x: how near in pixels two places must lie, in 256ths; y: sharp in its upper half; h: uint: samples that found no light and asked for themselves
[shader("compute")]
[numthreads(8, 8, 1)]
void csResolve(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
    const Cells cells = *(Cells*)p.d;
    const Frame around = ((Frame*)p.c)[0], shine = ((Frame*)p.c)[1];
    uint missed = 0u;
    const uint first = alongZ(t.xy) * p.z + p.seed;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(t.xy, p.seed + k, p.frame ^ 0x7f4a7c15u);
        const uint moment = (first + k + pcg(p.frame)) % S->moments, instant = p.frame * S->moments + moment;
        const Camera c = S->cameras[instant];
        const float2 within = evenly(first + k, pcg(p.frame));
        float4* sum = (float4*)p.a + sumOf(i, within);
        const Eye e = eyeOf(c, float2(t.xy) + within, evenly(first + k, pcg(p.frame ^ 0x33u)));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
        if (!h.any()) { sum[1] += float4(S->skies[instant].background.rgb, 1.0); continue; }
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
        told(i, at.clear > 0.0 ? 1.0 : at.s.matte + at.s.mirrored, at.n);
        if (at.unlit) { sum[1] += float4(at.base, 1.0); continue; }
        Vis v;
        v.body = h.body, v.prim = h.prim, v.bary = h.bary;
        if (at.clear > 0.0) {
            const float2 u = evenly(first + k, pcg(p.frame ^ 0x55u));
            const Onward on = onward(at, u, rng.one());
            const float3 whole = (at.emitted + on.through * bringFrom(cells, leaving(at, on.way), at.g, on.way, p.slot, instant, moment, rng, at.s.width, true, on.inside ? at.absorbs : 0.0).light) * c.exposure;
            if (all(whole == whole)) sum[0] += float4(whole, 1.0);
            sum[1].w += 1.0;
            continue;
        }
        const bool about = dot(placeAt(v, instant).n, at.n) < 0.0, own = at.s.width < sharpest();
        const Taken r = takenFrom(around, v, uint2(~0u), about, float(p.x) / 256.0), s = takenFrom(shine, v, uint2(~0u), about, float(p.x) / 256.0);
        float3 whole = at.emitted * c.exposure;
        float reach;
        if (r.sum > 0.0) whole += r.matte / r.sum * at.s.matte;
        else { float3 l; aroundAt(cells, at, h, rng, l); whole += l * at.s.matte * c.exposure; }
        const bool found_ = s.sum > 0.0;
        if (found_ && !lampsAsked()) whole += s.matte / s.sum * at.s.matte;
        if (found_ && !own) whole += s.mirrored / s.sum * at.s.mirrored;
        missed += found_ ? 0u : 1u;
        if (lampsAsked() || own || !found_) {
            Surface m = at;
            m.s.gloss = 1.0;
            Answer how;
            float weight;
            const float3 lamp = lampRay(m, p.slot, instant, moment, lampChance(first + k), how, weight);
            if (lampsAsked() || !found_) whole += lamp * how.matte * c.exposure;
            if (lampsAsked() || !found_ || own) whole += lamp * how.mirrored * weight * c.exposure;
        }
        if (own || !found_) whole += at.s.mirrored * mirroredRay(cells, at, p.slot, instant, moment, evenly(first + k, pcg(p.frame ^ 0x55u)), rng, reach) * c.exposure;
        if (all(whole == whole)) sum[0] += float4(whole, 1.0);
        sum[1].w += 1.0;
    }
    if (missed > 0u) InterlockedAdd(((uint*)p.h)[0], missed);
}
