// One sharp view of a frame, and the picture read from it: no lens, one instant, light and depth of what each pixel shows, a second depth behind it, what is mirrored
// apart with where it stands. This is the engine's coming form. The view's files are what the lens study reads (spikes/3d-lens on scratch/3d-lens, whose csStands,
// csView, csRest and csShift these kernels follow).
// Its light is one of three: by whole paths (EXACT); by the engine's estimate, a few rays by chance along each lobe; or by the lobe's middle, nothing by chance.
#include "kept.slang"
// Light that arrives, kept by place, side and way (see below).
struct Sender { Spot at; uint to, bins; };
struct Glosses {
    uint* keys;
    Sender* from;        // places of the entry, kSpots each
    uint* filled;        // how many of them
    float4* light;       // w: 0: none yet, 1: one light all over, 2: it differs within the entry
    float* opens;        // the share of the lamps on its ways that arrives; under 0: none stands there
    uint* list;
    uint* count;
    uint mask;
    float size;          // the coarsest entries: metres, bins along the side of the ways' square
    uint bins;
    float least;         // lobes (GGX's alpha) from which on it serves
    uint looks;          // ways along a lobe that a reader takes
    float even;          // by how much of its light an entry's parts may differ
};

struct One {
    uint4* lobes;        // the engine's table of lobes
    uint rays;           // along the lobe, a pixel
    uint steps;          // so many things are followed, the last one's mirrored part an even light
    uint still;          // 1: the same numbers in every frame; 2: each pixel's by themselves, not spread over the pixels about
    float unit;          // px of the picture for a unit of slope
    uint held;           // 1: what a wide lobe mirrors stays with its surface
    uint places;         // of a pixel, at which the lamps' closed forms are taken: a small bright mirror image has edges
    float cones;         // how much of the bend within a ray's foot widens what a polished thing sends; 0: none
    float soft;          // so much of the lens's disc a pixel's light may be a mean over
    uint owns;           // 1: a brushed thing that the pixel shows sees its lamps by what is kept too, not by its rays
    float blurs;         // how much of the cone that looks at a met thing widens the lamps in it: 1 all of it, 0 none
    uint nears;          // 1: where a pixel's own light isn't of the thing met, that of the pixel about it whose surface stands most alike
    uint guides;         // so many ways along a polished pixel's lobe are held against what is kept, and one of them gets the ray
    uint hard;           // 1: a pixel that shows more than one surface gets its light by each of the view's rays
    float cone;          // how much of a kept bin's width widens what its rays meet
    uint shades;         // rays a pixel, about, for the shadows of the lamps in what it mirrors, beside those of the lobe that go their way
    uint clears;         // whole paths for each of the view's samples that falls on a clear thing
    Glosses* gloss;      // light kept by place and way; 0: none: a ray goes on as the tracer's (bringFrom)
};
One* one_() { return (One*)p.h; }

float4 numbers(uint2 px, uint i, uint salt) { const uint f = (one_().still & 1u) != 0u ? 0u : p.frame; if ((one_().still & 2u) != 0u) { const uint own = pcg(px.x + pcg(px.y + pcg(f ^ salt))); return float4(evenly(i, own), evenly(i, own ^ 0x5bd1u)); } const uint at = alongZ(px) * max(one_().rays, 1u) + i; return float4(evenly(at, pcg(f ^ salt)), evenly(at, pcg(f ^ salt ^ 0x5bd1u))); }

// ---- light kept by the way it arrives -------------------------------------------------------------------------------------------------------------------------
// It doesn't depend on the eye. An entry is a cell of places, a side and a bin of ways that lead away from there; its light is a mean of what comes along them but for the
// lamps that stand on them, whose light the reader takes in closed form: of those the entry keeps the share that arrives. Coarse entries come first; one whose light differs
// from part to part says so, and is read by those half as wide in place and way, down to what the lobe that reads needs.
uint2 wayBin(uint bins, float3 way) { return min(uint2(onSquare(way) * float(bins)), bins - 1u); }
int sender(Glosses g, float size, uint bins, float3 at, float3 n, float3 way, bool makes, Sender from) {
    const int3 q = int3(floor(at / size + n * 0.05));
    const float3 a = abs(n);
    const uint side = a.x > a.y && a.x > a.z ? (n.x > 0.0 ? 0u : 1u) : a.y > a.z ? (n.y > 0.0 ? 2u : 3u) : (n.z > 0.0 ? 4u : 5u);
    const uint2 b = wayBin(bins, way);
    const uint h = pcg(uint(q.x) + pcg(uint(q.y) + pcg(uint(q.z) + pcg(side + 8u * (b.x + bins * b.y) + pcg(asuint(size) + bins)))));
    const uint key = pcg(h ^ (uint(q.x) * 73856093u) ^ (uint(q.y) * 19349663u) ^ (uint(q.z) * 83492791u) ^ (b.x * 2654435769u) ^ (b.y * 1597334677u)) | 1u;
    [loop] for (uint k = 0; k < 16u; ++k) {
        const uint j = (h + k) & g.mask;
        uint have = g.keys[j];
        if (have == 0u && !makes) return -1;
        if (have == 0u) InterlockedCompareExchange(g.keys[j], 0u, key, have);
        if (have == 0u || have == key) {
            if (makes && g.filled[j] < kSpots) { uint m; InterlockedAdd(g.filled[j], 1u, m); if (m < kSpots) g.from[j * kSpots + m] = from; }
            return int(j);
        }
    }
    return -1;
}
static const float kBinWide = 3.5;  // of a bin, times their number along the square's side
// The finest that a lobe can use: a bin and a cell no wider than twice what the lobe spreads.
float finestSize(Glosses g, float width, float far) { return g.size * exp2(-clamp(ceil(log2(g.size / max(2.0 * width * far, 1e-6))), 0.0, 4.0)); }
uint finestBins(Glosses g, float width) { return g.bins << uint(clamp(ceil(log2(kBinWide / float(g.bins) / (2.0 * width))), 0.0, 3.0)); }
bool arriving(Glosses g, Surface q, Vis v, float size, uint bins, float3 way, inout Rng rng, bool makes, out float3 light, out float opens) {
    const Basis b = basisOf(q.g);
    light = 0.0, opens = -1.0;
    bool have = false;
    [loop] for (uint l = 0; l < 5u; ++l) {
        const float s = max(g.size * exp2(-float(l)), size);
        const uint n = min(g.bins << l, bins);
        const float2 u = (rng.two() - 0.5) * s;
        const float3 aside = onSphere(clamp(onSquare(way) + (rng.two() - 0.5) / float(n), 0.0, 0.99999));
        Sender from;
        int j = dot(aside, q.g) > 0.0 ? sender(g, s, n, q.at + b.x * u.x + b.y * u.y, q.g, aside, false, from) : -1;
        if (j < 0 || g.light[j].w <= 0.0) j = sender(g, s, n, q.at, q.g, way, false, from);
        if (makes) {
            from.at.body = v.body, from.at.prim = v.prim, from.at.bary = v.bary, from.at.side = toOctahedral(q.g), from.to = toOctahedral(way), from.bins = n;
            sender(g, s, n, q.at, q.g, way, true, from);
        }
        if (j < 0 || g.light[j].w <= 0.0) return have;
        have = true, light = g.light[j].rgb;
        if (g.opens[j] >= 0.0) opens = g.opens[j];
        if (g.light[j].w < 1.5 || (s <= size && n >= bins)) return true;
    }
    return true;
}
// What a brushed thing mirrors, its colour of mirroring taken out, by what is kept: many ways along its lobe, since reading costs no ray (one alone would find its lamps as
// sparks); the lamps in closed form, times the share of them that arrives along those ways.
struct Lobed { float3 light, lamps; float n, square; };
// blunt, foot: how wide the ways are, and the places, over which who asks will take a mean: it needs no finer entries.
Lobed lobeRead(Glosses k_, Surface q, float width, Vis v, float far, uint first, uint seed, uint slot, uint instant, uint moment, bool makes, bool lamps, inout Rng rng, uint looks, float blunt = 0.0, float foot = 0.0) {
    const float fine = sqrt(width * width + blunt * blunt), size = max(finestSize(k_, fine, far), k_.size * exp2(-clamp(ceil(log2(k_.size / max(foot, 1e-6))), 0.0, 4.0)));
    const uint bins = finestBins(k_, fine), n = min(S->nlamps, kLamps);
    Surface m = q;
    // An entry's own width, and the chance by which its neighbour is read, blur the lobe: it is asked that much narrower (a lobe's ways spread by the square as twice its width's).
    const float bin = kBinWide / float(bins), cell = size / max(far, 1e-6);
    m.s.gloss = 1.0, m.s.width = sqrt(max(width * width - (bin * bin + min(cell * cell, bin * bin)) / 12.0, 0.1 * width * width));
    Lobed o = {};
    float3 whole = 0.0;
    float met[kLamps], arrives[kLamps];
    [loop] for (uint k = 0; k < n; ++k) met[k] = 0.0, arrives[k] = 0.0;
    [loop] for (uint k = 0; k < looks; ++k) {
        const float3 way = directionFrom(m, 0.0, evenly(first + k, seed));
        const Answer a = answerOf(m, way);
        float3 l;
        float opens;
        if (!(a.density > 0.0) || dot(way, q.g) <= 0.0 || !arriving(k_, q, v, size, bins, way, rng, makes, l, opens)) continue;
        const float3 share = a.mirrored / a.density;
        whole += share, o.light += share * l, o.n += 1.0, o.square += luminance(l) * luminance(l);
        if (lamps && opens >= 0.0) [loop] for (uint i = 0; i < n; ++i) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + i], q.at, way, t)) { const float x = luminance(share); met[i] += x, arrives[i] += x * opens; } }
    }
    if (o.n > 0.0) o.light /= max(whole, 1e-9), o.square /= o.n;
    if (!lamps) return o;
    Gives g;
    lampsGive(one_().lobes, q, width, instant, g);
    const float3 mid = reflect(-q.v, q.n);
    [loop] for (uint k = 0; k < n; ++k) {
        if (!(luminance(g.mirrored[k]) > 1e-3 * g.whole)) continue;
        float opens = met[k] > 0.0 ? arrives[k] / met[k] : -1.0;
        const Lamp l = S->lamps[instant * S->nlamps + k];
        if (opens < 0.0) {
            // None of the ways met it: what is kept of the way to its nearest point; else a ray there.
            const float2 u = nearestOf(l, q.at, mid);
            const Towards t = towardsLamp(l, q.at, u);
            float3 none;
            if (dot(t.way, q.g) > 0.0) arriving(k_, q, v, size, bins, t.way, rng, makes, none, opens);
            if (opens < 0.0) opens = seesLamp(l, q, u, slot, instant, moment);
        }
        o.lamps += without(g.mirrored[k], q.s.mirrored) * opens;
    }
    return o;
}
// Of a surface's lamps in closed form, those that a way from it says something of are seen or not by what that way met, at `far`; of the others one is asked, at its point nearest to the way.
float3 lampsBy(Gives g, Surface q, float3 way, float far, uint slot, uint instant, uint moment, inout Rng rng) {
    float3 light = 0.0;
    float rest = 0.0, pick = rng.one();
    uint which = ~0u;
    [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
        const float w = luminance(g.mirrored[k]);
        if (w <= 0.0) continue;
        Towards t;
        if (meetsLamp(S->lamps[instant * S->nlamps + k], q.at, way, t)) { if (t.reach <= far * 1.0001) light += g.mirrored[k]; continue; }
        rest += w;
        if (pick * rest < w) which = k, pick = pick * rest / w; else pick = (pick * rest - w) / max(rest - w, 1e-30);
    }
    if (which != ~0u) {
        const Lamp l = S->lamps[instant * S->nlamps + which];
        light += g.mirrored[which] * (rest / luminance(g.mirrored[which])) * seesLamp(l, q, nearestOf(l, q.at, way), slot, instant, moment);
    }
    return light;
}
// What comes along a way from a surface but for the lamps that stand on it. foot, cone: how wide what is asked for is here, and by how much more with the way. The chain ends at
// the first thing that is brushed, or that bends so much within the foot that it sends the mean of what it mirrors over as many ways: what arrives there is kept.
float3 broughtKept(Cells c, Surface at, float3 way, float foot, float cone, uint slot, uint instant, uint moment, bool makes, inout Rng rng, out float far, float wide = 0.0) {  // wide: over 0: it is asked for an entry, whose bin is that wide
    const One set = *one_();
    const Glosses g = *set.gloss;
    Surface q = at;
    float3 light = 0.0, through = 1.0, before = 1.0;
    Gives gives;                                   // of q, and what lies before it: from the second step on
    far = 1e30;
    [loop] for (uint step = 1u; ; ++step) {
        const float gl = dot(way, q.g);
        const float3 bent = gl > 0.0 ? way : normalize(way - q.g * (gl - 1e-4));
        const Hit h = closest(S, slot, instant, moment, leaving(q, q.g), bent, 0.0, 1e30, false, rng);
        if (step == 1u) far = h.t; else light += before * lampsBy(gives, q, bent, h.t, slot, instant, moment, rng);
        if (!h.any()) { if ((S->choices & kSkyLight) != 0u) light += through * skyFrom(S->skies[instant], way); return light; }
        const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, -bent);
        if (r.clear > 0.0) {
            const Onward on = onward(r, rng.two(), rng.one());
            return light + through * (r.emitted + on.through * bringFrom(c, leaving(r, on.way), r.g, on.way, slot, instant, moment, rng, r.s.width, true, on.inside ? r.absorbs : 0.0).light);
        }
        float3 round = 0.0;
        light += through * r.emitted;
        if (any(r.s.matte > 0.0)) {
            Surface m = r;
            m.s.gloss = 0.0;
            Answer how;
            float weight;
            const float which = rng.one();
            aroundAt(c, r, h, rng, round);
            light += through * (round * r.s.matte + lampRay(m, slot, instant, moment, float3(which, rng.two()), how, weight, true) * how.matte);
        }
        const float bend = set.cones > 0.0 ? bendOf(instant, h.body, h.prim) : 0.0, foot0 = foot + cone * h.t, spread = set.cones * bend * foot0, as_wide = min(sqrt(r.s.width * r.s.width + spread * spread), 1.0);
        const float looks = 0.5 * set.blurs * cone;
        foot = foot0, cone += 2.0 * bend * foot0 + 2.0 * r.s.width;
        if (as_wide >= g.least) {
            Vis v;
            v.body = h.body, v.prim = h.prim, v.bary = h.bary;
            const Lobed o = lobeRead(g, r, as_wide, v, h.t * 0.5, 0u, rng.word(), slot, instant, moment, makes, true, rng, wide > 0.0 ? max(g.looks / 4u, 4u) : g.looks, wide > 0.0 ? looks : 0.0, wide > 0.0 ? foot0 : 0.0);
            if (o.n > 0.0 || p.z != 0u) return light + through * r.s.mirrored * (o.light + o.lamps);  // else nothing is kept yet: one way goes on (z: 1: this only asks)
        }
        // The lamps in a polished thing, as wide as what looks at it blurs them.
        lampsGive(one_().lobes, r, min(sqrt(as_wide * as_wide + looks * looks), 1.0), instant, gives);
        before = through;
        if (step >= set.steps) {
            aroundAt(c, r, h, rng, round);
            return light + through * (round * r.s.mirrored + lampsBy(gives, r, reflect(bent, r.n), 0.0, slot, instant, moment, rng));
        }
        Surface m = r;
        m.s.gloss = 1.0;
        way = directionFrom(m, 0.0, rng.two());
        const Answer a = answerOf(m, way);
        if (!(a.density > 0.0)) return light;
        through *= a.mirrored / a.density, q = r;
    }
}
// The entries that have no light yet. h: One
[shader("compute")]
[numthreads(64, 1, 1)]
void csSenders(uint3 t : SV_DispatchThreadID) {
    const Glosses g = *one_().gloss;
    const uint i = t.x + t.y * 4096u * 64u;
    if (i > g.mask || g.keys[i] == 0u || g.light[i].w > 0.0) return;
    uint at;
    InterlockedAdd(g.count[0], 1u, at);
    g.list[at] = i;
}
// Their light: x of the list's from the seed-th on, by n rays each. d: Cells; h: One; y: 1: what those rays meet is asked for too. count: [1] uneven ones
[shader("compute")]
[numthreads(64, 1, 1)]
void csArrive(uint3 t : SV_DispatchThreadID) {
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.x) return;
    const One set = *one_();
    const Glosses g = *set.gloss;
    const Cells c = *(Cells*)p.d;
    const uint i = g.list[p.seed + which], instant = instantOf(p.frame), n = clamp(g.filled[i], 1u, kSpots);
    float3 sum = 0.0;
    float count = 0.0;
    float2 parts[8], lamps[8];                     // by the quarter of the bin, and by the place: light and how many; the lamps' light, all and what arrives
    [ForceUnroll] for (uint k = 0; k < 8u; ++k) parts[k] = lamps[k] = 0.0;
    const Sender s0 = g.from[i * kSpots];
    const float wide = kBinWide / float(s0.bins);
    const float2 bin = float2(wayBin(s0.bins, octahedral(s0.to)));
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(uint2(i, 0u), k, 0x4545f491u);
        const uint spot = (k >> 2) % n;
        const Sender s = g.from[i * kSpots + spot];
        const float2 u = evenly(k, pcg(i));
        const uint part = uint(u.x >= 0.5) + 2u * uint(u.y >= 0.5);
        const float3 way = onSphere(min((bin + u) / float(s0.bins), 0.99999));
        const Surface q = surfaceOf(S, instant, s.at.body, s.at.prim, s.at.bary, octahedral(s.at.side));
        if (dot(way, q.g) <= 0.0) continue;
        float far;
        const float3 l = set.cone < 0.0 ? wayBrings(c, q, way, instant, rng, far, 0.0, 0.0, 1.0) : broughtKept(c, q, way, 0.0, set.cone * wide, p.slot, instant, p.moment, p.y != 0u, rng, far, wide);
        if (!all(l < 1e9)) continue;
        const float b = luminance(l);
        sum += l, count += 1.0, parts[part] += float2(b, 1.0), parts[4u + spot] += float2(b, 1.0);
        [loop] for (uint m = 0; m < min(S->nlamps, kLamps); ++m) {
            Towards x;
            if (!meetsLamp(S->lamps[instant * S->nlamps + m], q.at, way, x)) continue;
            const float w = luminance(x.light);
            const float2 a = float2(w, x.reach <= far * 1.0001 ? w : 0.0);
            lamps[part] += a, lamps[4u + spot] += a;
        }
    }
    float2 all_ = lamps[0] + lamps[1] + lamps[2] + lamps[3];
    if (all_.x <= 0.0) {
        // Lamps too small for those rays to meet: a few to each that stands about these ways.
        const Surface q = surfaceOf(S, instant, s0.at.body, s0.at.prim, s0.at.bary, octahedral(s0.at.side));
        [loop] for (uint m = 0; m < min(S->nlamps, kLamps); ++m) [loop] for (uint k = 0; k < 8u; ++k) {
            const Lamp l = S->lamps[instant * S->nlamps + m];
            const float2 u = evenly(k, pcg(i + m));
            const Towards x = towardsLamp(l, q.at, u);
            if (dot(x.way, q.g) <= 0.0 || any(abs(onSquare(x.way) * float(s0.bins) - bin - 0.5) > 1.0)) continue;
            const float w = luminance(x.light);
            all_ += float2(w, w * seesLamp(l, q, u, p.slot, instant, p.moment));
        }
    }
    // Is it one light all over? By what the reader could tell; where chance alone makes the parts differ more, nobody can say so, and it counts as not.
    const float exposure = S->cameras[instant].exposure, mean = luminance(sum) / max(count, 1.0);
    const float slack = g.even * mean + 0.003 / exposure, opens = all_.x > 0.0 ? all_.y / all_.x : -1.0;
    bool even = true;
    [ForceUnroll] for (uint k = 0; k < 8u; ++k) {
        if (parts[k].y > 0.0 && abs(parts[k].x / parts[k].y - mean) > slack) even = false;
        if (lamps[k].x > 0.0 && abs(lamps[k].y / lamps[k].x - opens) > 0.2) even = false;
    }
    if (!even) { uint none; InterlockedAdd(g.count[1], 1u, none); }
    g.opens[i] = opens;
    g.light[i] = float4(sum / max(count, 1.0), even ? 1.0 : 2.0);
}

// A way along a polished surface's lobe for a ray: of several by chance the one that promises most by what is kept, so that a bright thing far aside in the lobe is found by the
// share it has in the light and not by the few ways that lead there. density: by which it lies there, as if chance had chosen it alone.
float3 guided(Glosses g, Surface q, Vis v, float2 u, uint many, bool makes, inout Rng rng, out float density) {
    Surface m = q;
    m.s.gloss = 1.0;
    const float size = g.size * 0.125;
    const uint bins = g.bins << 3u;
    float2 us[32];
    float seen[32], share[32], dens[32];
    float sum = 0.0, n = 0.0;
    many = min(many, 32u);
    [loop] for (uint k = 0; k < many; ++k) {
        us[k] = frac(u + float(k) * float2(0.7548776662, 0.5698402910));
        const float3 way = directionFrom(m, 0.0, us[k]);
        const Answer a = answerOf(m, way);
        dens[k] = a.density, share[k] = a.density > 0.0 ? luminance(a.mirrored) : 0.0, seen[k] = -1.0;
        float3 l;
        float opens;
        if (share[k] > 0.0 && dot(way, q.g) > 0.0 && arriving(g, q, v, size, bins, way, rng, makes, l, opens)) seen[k] = luminance(l), sum += seen[k], n += 1.0;
    }
    const float mean = n > 0.0 ? sum / n : 1.0;
    float all_ = 0.0, pick = rng.one();
    uint which = 0u;
    float wants = 0.0;
    [loop] for (uint k = 0; k < many; ++k) {
        if (!(share[k] > 0.0)) continue;
        const float want = share[k] * ((seen[k] >= 0.0 ? seen[k] : mean) + 0.3 * mean + 1e-9), w = want / dens[k];
        all_ += w;
        if (pick * all_ < w) which = k, wants = want, pick = pick * all_ / w; else pick = (pick * all_ - w) / max(all_ - w, 1e-30);
    }
    density = wants > 0.0 ? wants * float(many) / all_ : 0.0;
    return directionFrom(m, 0.0, us[which]);
}

// ---- rays that a pixel's neighbours use too, as the engine's (shaders/view3d/mirror.slang) ----------------------------------------------------------------
// The ray along a lobe also says whether the lamps on its way are seen: a lamp's light on what mirrors is the closed form's, times the share of the rays towards it that arrive.
// FOURS: of what is mirrored the lamps' part, which is in closed form and so has no noise, is kept for each quarter of a pixel: a lamp's image on chrome is as thin as that, and what is averaged
// before the look can't be brought back after it. The rest is one mean for all four.
uint quarterOf(float2 within) { return (within.x >= 0.5 ? 1u : 0u) + (within.y >= 0.5 ? 2u : 0u); }
struct Fours { float4 of[4]; };  // w: 1: there
struct Sent { uint way; float far, density; H3 light; H pad; };   // where it went; how far to what it met; how thickly its surface's ways lie there (under 0: no ray); what comes along it but the lamps' own light
// foot, cone: as alongClosed's, whole; rays: how many share them
float3 wayBrings(Cells c, Surface q, float3 way, uint instant, inout Rng rng, out float far, float foot, float cone, float rays) {
    if (c.lobes != nullptr) { const float share = c.blurs / sqrt(max(rays, 1.0)); return alongClosed(c, q, way, false, 0.0, foot * share, cone * share, share, p.slot, instant, p.moment, rng, far); }
    const Brought b = bringFrom(c, leaving(q, q.g), q.g, way, p.slot, instant, p.moment, rng, q.s.width);
    far = b.reach;
    return b.light;
}
// How wide a pixel is on the thing it shows, half of it; as much more as the lens will blur it.
float footOf(Camera c, Geo g) { const float disc_ = one_().unit * 0.5 * c.aperture * abs(1.0 / g.z - 1.0 / max(c.focus, c.near)); return max(0.5, one_().soft * disc_) * g.z / one_().unit; }
float widthFor(Surface q, Vis v, uint instant, float foot) { if (one_().cones <= 0.0) return q.s.width; const float spread = one_().cones * bendOf(instant, v.body, v.prim) * foot; return min(sqrt(q.s.width * q.s.width + spread * spread), 1.0); }
// a: Vis; b: Geo; c: Sent[rays a pixel] out; d: Cells; h: One
[shader("compute")]
[numthreads(8, 8, 1)]
void csOneRays(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    const One set = *one_();
    Sent* o = (Sent*)p.c + i * set.rays;
    if (((Geo*)p.b)[i].body == ~0u) { [loop] for (uint k = 0; k < set.rays; ++k) o[k].density = -1.0; return; }
    const Cells cells = *(Cells*)p.d;
    const Camera c = S->cameras[instant];
    const Surface mid = seenAt(v, instant);
    const float foot = footOf(c, ((Geo*)p.b)[i]), as_wide = widthFor(mid, v, instant, foot);
    [loop] for (uint k = 0; k < set.rays; ++k) {
        Rng rng = rngOf(t.xy, p.seed + k, ((set.still & 1u) != 0u ? 0u : p.frame) ^ 0x11c1b3c6u);
        const float4 u = numbers(t.xy, k, 0x55u);
        Surface q = mid;
        const Eye e = eyeOf(c, float2(t.xy) + u.zw, float2(0.0));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
        if (h.body == v.body) { const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size); if (dot(r.n, mid.n) > 0.7) q = r; }
        q.s.gloss = 1.0;
        const bool by_guide = set.guides > 1u && as_wide < set.gloss.least;
        float density;
        const float3 way = by_guide ? guided(*set.gloss, q, v, u.xy, set.guides, p.y != 0u, rng, density) : directionFrom(q, 0.0, u.xy);
        const Answer a = answerOf(q, way);
        if (!by_guide) density = a.density;
        Sent s = {};
        s.density = density > 0.0 && a.density > 0.0 ? density : -1.0, s.way = toOctahedral(way), s.far = 1e30;
        if (a.density > 0.0 && q.clear <= 0.0) { 
            float3 l;
            if (set.gloss != nullptr && as_wide >= set.gloss.least) l = 0.0, s.far = closest(S, p.slot, instant, p.moment, leaving(q, q.g), dot(way, q.g) > 0.0 ? way : normalize(way - q.g * (dot(way, q.g) - 1e-4)), 0.0, 1e30, false, rng).t;
            else if (set.gloss != nullptr) l = broughtKept(cells, q, way, foot, 2.0 * as_wide, p.slot, instant, p.moment, p.y != 0u, rng, s.far) * c.exposure;
            else l = wayBrings(cells, q, way, instant, rng, s.far, foot, 2.0 * bendOf(instant, v.body, v.prim) * foot + 2.0 * q.s.width, float(set.rays)) * c.exposure;
 s.light = H3(all(l < 6e4) ? l : 0.0); }
        o[k] = s;
    }
}
// What a pixel's rays and those of the pixels about it say. a, b, c, h as csOneRays'; f: Fours out (FOURS), colours out; e: Light out: matte: the lamps' on what is matte; mirrored: all that is mirrored, colours out; x: how far the pixels lie whose rays are used
[shader("compute")]
[numthreads(8, 8, 1)]
void csOneJoin(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame), n = min(S->nlamps, kLamps);
    const Vis v = ((Vis*)p.a)[i];
    const Geo own = ((Geo*)p.b)[i];
    Light o = {};
    if (own.body != ~0u) {
        const One set = *one_();
        const Camera c = S->cameras[instant];
        Surface q = seenAt(v, instant);
        q.s.gloss = 1.0;
        Rng rng = rngOf(t.xy, p.seed, ((set.still & 1u) != 0u ? 0u : p.frame) ^ 0x71c1b3c6u);
        const float pixel = length(c.down) / float(S->height) * own.z;
        // How far off things are, by the rays about: the further aside a pixel lies beside that, the less its rays say here.
        float near = 0.0, some = 0.0;
        const int reach = int(p.x);
        [loop] for (int y = -reach; y <= reach; ++y)
            [loop] for (int x = -reach; x <= reach; ++x) {
                const int2 xy = int2(t.xy) + int2(x, y);
                if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
                const Sent s = ((Sent*)p.c)[pixelOf(uint2(xy)) * set.rays];
                if (s.density > 0.0) near += 1.0 / max(s.far, 1e-4), some += 1.0;
            }
        near /= max(some, 1.0);
        float3 sum = 0.0, whole = 0.0;
        float weights = 0.0, squares = 0.0, light = 0.0, lights = 0.0;
        // Of each lamp's light the share that arrives: by ways along the lobe that meet it, its own rays' among them, and by points spread over it, the more of these the more it brings.
        // Each is weighed by what it would bring over how thickly both together lie there; so half a lamp that is hidden counts by its light and not by its size.
        const float lobes = float(set.rays + set.places);
        float seen[kLamps], asked[kLamps], asks[kLamps];
        float3 brings[kLamps];
        [loop] for (uint k = 0; k < n; ++k) seen[k] = 0.0, asked[k] = 0.0, asks[k] = 0.0, brings[k] = 0.0;
#ifdef FOURS
        float3 parts[kLamps * 4u];
        float4 fallen = 0.0;
        [loop] for (uint k = 0; k < n * 4u; ++k) parts[k] = 0.0;
#endif
        const float turns = (*(Cells*)p.d).blurs * bendOf(instant, v.body, v.prim) * 0.5 * pixel / sqrt(float(set.places));
        float3 lamps = 0.0, matte = 0.0;
        [loop] for (uint at = 0; at < set.places; ++at) {
            Surface r = q;
            const float2 within = evenly(alongZ(t.xy) * set.places + at, 0x2f1u);
#ifdef FOURS
            const uint part = quarterOf(within);
            fallen[part] += 1.0;
#endif
            if (set.places > 1u) {
                const Eye e = eyeOf(c, float2(t.xy) + within, float2(0.0));
                const float size = length(e.way);
                const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
                if (h.body == v.body) { const Surface x = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size); if (dot(x.n, q.n) > 0.7) r = x; }
            }
            r.s.gloss = 1.0;
            // Each of the places stands for a part of the pixel, over which a thing that bends turns.
            Gives g;
            lampsGive(one_().lobes, r, min(sqrt(r.s.width * r.s.width + turns * turns), 1.0), instant, g);
            const float3 way = directionFrom(r, 0.0, rng.two());
            const Answer lobe = answerOf(r, way);
            [loop] for (uint k = 0; k < n; ++k) {
                const Lamp l = S->lamps[instant * S->nlamps + k];
                brings[k] += without(g.mirrored[k], r.s.mirrored);
#ifdef FOURS
                parts[k * 4u + part] += without(g.mirrored[k], r.s.mirrored);
#endif
                if (any(g.matte[k] > 1e-3 * g.whole)) matte += without(g.matte[k], r.s.matte) * seesLamp(l, r, pointOf(l, r, r.s.width, false, evenly(alongZ(t.xy) * set.places + at, pcg(k)), rng), p.slot, instant, p.moment);
                if (luminance(g.mirrored[k]) <= 1e-3 * g.whole) continue;
                if (asks[k] == 0.0) asks[k] = clamp(ceil(float(set.shades) * luminance(g.mirrored[k]) / g.whole), 1.0, float(set.places));
                [loop] for (uint by = 0; by < 2u; ++by) {
                    Towards x;
                    Answer a = lobe;
                    if (by == 0u) { if (!(a.density > 0.0) || !meetsLamp(l, r.at, way, x)) continue; }
                    else { if (float(at) >= asks[k] && asked[k] > 0.0) continue; x = towardsLamp(l, r.at, evenly(alongZ(t.xy) * set.places + at, pcg(k + 77u))), a = answerOf(r, x.way); }
                    const float w = luminance(a.mirrored) / (lobes * a.density + asks[k] * x.density);
                    if (!(w > 0.0)) continue;
                    const float gl = dot(x.way, r.g);
                    asked[k] += w, seen[k] += w * open(S, p.slot, instant, p.moment, leaving(r, r.g), gl > 0.0 ? x.way : normalize(x.way - r.g * (gl - 1e-4)), x.reach * 0.9999);
                }
            }
        }
        [loop] for (int y = -reach; y <= reach; ++y)
            [loop] for (int x = -reach; x <= reach; ++x) {
                const int2 xy = int2(t.xy) + int2(x, y);
                if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
                const uint j = pixelOf(uint2(xy));
                const Geo g = ((Geo*)p.b)[j];
                if (g.body != own.body) continue;
                const float3 there = whereOf(c, float2(xy) + 0.5, g.z);
                if (abs(dot(there - q.at, q.g)) > 4.0 * pixel) continue;
                const float3 aside = (there - q.at) * near * 4.0;
                const float beside = (abs(x) == reach && reach > 0 ? 0.5 : 1.0) * (abs(y) == reach && reach > 0 ? 0.5 : 1.0) / (1.0 + dot(aside, aside));
                [loop] for (uint k = 0; k < set.rays; ++k) {
                    const Sent s = ((Sent*)p.c)[j * set.rays + k];
                    if (s.density <= 0.0) continue;
                    float3 way = octahedral(s.way);
                    float far = s.far;
                    // The pixel's own rays began along lobes of places all over it, which on a thing that bends stand further apart than the lobe is wide: each counts whole.
                    const bool mine = x == 0 && y == 0;
                    if (far < 1e29 && !mine) { const float3 to = there + way * far - q.at; far = length(to), way = to / far; }
                    const Answer a = answerOf(q, way);
                    if (!(a.density > 0.0) && !mine) continue;
                    const float w = mine && set.guides <= 1u ? beside : beside * min(a.density / s.density, set.guides > 1u ? 8.0 : 2.0);
                    if (w < 1e-3) continue;
                    const float3 share = mine ? q.s.mirrored * w : a.mirrored / a.density * w;
                    whole += share, sum += share * float3(s.light), weights += w, squares += w * w;
                    const float b = luminance(float3(s.light));
                    light += b * w, lights += b * b * w;
                    // Of each lamp on its way: what it brings over how thickly the lobe's rays and the points of the lamp together lie there.
                    const float thick = mine ? s.density : a.density, gives = luminance(share) * thick;
                    [loop] for (uint m = 0; m < n; ++m) {
                        Towards l;
                        if (!meetsLamp(S->lamps[instant * S->nlamps + m], q.at, way, l)) continue;
                        const float x_ = gives / (lobes * thick + asks[m] * l.density);
                        asked[m] += x_, seen[m] += l.reach <= far * 1.001 ? x_ : 0.0;
                    }
                }
            }
        const float as_wide = widthFor(q, v, instant, footOf(c, own));
        Lobed kept_ = {};
        bool by_kept = false;
        if (set.gloss != nullptr && as_wide >= set.gloss.least) {
            kept_ = lobeRead(*set.gloss, q, as_wide, v, 1.0 / max(near, 1e-6), alongZ(t.xy) * set.gloss.looks, 0x3a1u, p.slot, instant, p.moment, p.y != 0u, set.owns != 0u, rng, set.gloss.looks);
            by_kept = kept_.n > 0.0;
            if (by_kept) whole = 1.0, sum = kept_.light * c.exposure, weights = squares = kept_.n, light = luminance(sum) * weights, lights = kept_.square * c.exposure * c.exposure * weights;
        }
        [loop] for (uint k = 0; k < n; ++k) if (asked[k] > 0.0) lamps += brings[k] * (seen[k] / asked[k]);
        lamps /= float(set.places), matte /= float(set.places);
#ifdef FOURS
        Fours apart;
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
            float3 l = 0.0;
            [loop] for (uint k = 0; k < n; ++k) if (asked[k] > 0.0) l += parts[k * 4u + j] * (seen[k] / asked[k]);
            apart.of[j] = fallen[j] > 0.0 ? float4(min(l * c.exposure / fallen[j], 6e4), 1.0) : float4(min(lamps * c.exposure, 6e4), 1.0);
        }
        ((Fours*)p.f)[i] = apart;
#endif
        const float3 mirrored = (by_kept && set.owns != 0u ? kept_.lamps : lamps) * c.exposure + sum / max(whole, 1e-9);
        o.matte = H3(min(matte * c.exposure, 6e4)), o.mirrored = H3(min(mirrored, 6e4)), o.near = H(min(near, 6e4));
        const float worth = max(weights * weights / max(squares, 1e-9), 1.0), mean = light / max(weights, 1e-9);
        o.n = H(max(worth, 1e-3)), o.mirroreds = H(min(sqrt(max(lights / max(weights, 1e-9) - mean * mean, 0.0) / worth + mean * mean / (worth * worth) * 0.25), 6e4));
    }
    ((Light*)p.e)[i] = o;
}

// ---- the view -------------------------------------------------------------------------------------------------------------------
float discOf(Camera c, float z) { return one_().unit * 0.5 * c.aperture * (1.0 / z - 1.0 / max(c.focus, c.near)); }
static const float kAway = 1e6;
// a: float4 a pixel out: the nearest and the farthest disc of 64 places, where the near part ends, the gap there; b: uint a pixel out: 1: it shows more than one surface; h: One
[shader("compute")]
[numthreads(8, 8, 1)]
void csStands(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint instant = instantOf(p.frame);
    const Camera cam = S->cameras[instant];
    Rng rng = rngOf(t.xy, 0u, 0u);
    float c[64];
    uint body = ~0u, others = 0u;
    float3 n = 0.0;
    [loop] for (uint k = 0; k < 64u; ++k) {
        const Eye e = eyeOf(cam, float2(t.xy) + (float2(k % 8u, k / 8u) + 0.5) / 8.0, float2(0.0));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, cam.near * size, 1e30, true, rng);
        const float x = discOf(cam, h.any() ? h.t / size : kAway);
        if (h.any()) {
            const float3 m = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size).n;
            if (body == ~0u) body = h.body, n = m; else if (h.body != body || dot(m, n) < 0.9) ++others;
        }
        uint j = k;
        [loop] for (; j > 0u && c[j - 1u] < x; --j) c[j] = c[j - 1u];
        c[j] = x;
    }
    float gap = 0.0, cut = -1e9;
    [loop] for (uint k = 1; k < 64u; ++k) if (c[k - 1u] - c[k] > gap) gap = c[k - 1u] - c[k], cut = (c[k - 1u] + c[k]) * 0.5;
    if (gap < 0.35 * S->height / 1080.0) cut = -1e9;
    ((float4*)p.a)[pixelOf(t.xy)] = float4(c[0], c[63], cut, gap);
    if (p.b != nullptr) ((uint*)p.b)[pixelOf(t.xy)] = others > 1u ? 1u : 0u;
}
// Where the lens can look behind what a pixel shows: where something farther off is seen no farther away than the two are blurred apart, and a little more for what moves.
// a: csStands'; b: csStands' other, to which 2 is added there; f: uint, added to: how many. x: the farthest that is looked, px
[shader("compute")]
[numthreads(8, 8, 1)]
void csBehind(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
    float4* stands = (float4*)p.a;
    const float own = stands[i].x;
    if (stands[i].z >= -1e8) return;                 // two things in the pixel: it has its far part already
    const int most = int(p.x), by = max(most / 12, 1);
    [loop] for (int y = -most; y <= most; y += by) [loop] for (int x = -most; x <= most; x += by) {
        const int2 xy = int2(t.xy) + int2(x, y);
        if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
        const float apart = own - stands[pixelOf(uint2(xy))].y;
        if (apart > S->height / 1080.0 && length(float2(x, y)) <= apart + 3.0 + float(by)) { ((uint*)p.b)[i] |= 2u; InterlockedAdd(((uint*)p.f)[0], 1u); return; }
    }
}
struct Part {
    float4 near, far, discs, mirror, paint;  // paint: the near part's colours, for a denoiser
#ifdef FOURS
    float4 lamps[4];                         // the near part's in each quarter of the pixel: what is mirrored of the lamps
#endif
};
// A place's light, exposed, and the mirrored part of it; lamp: how much of that is the lamps' own (FOURS), as its quarter of the pixel has it.
float3 lightThere(Hit h, Eye e, float size, uint instant, uint k, uint2 px, uint quarter, inout Rng rng, bool shown, out float3 mirror, out float3 paint, out float3 lamp) {
    const Camera c = S->cameras[instant];
    mirror = 0.0, paint = 0.0, lamp = 0.0;
    if (!h.any()) return S->skies[instant].background.rgb;
    const Surface q = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
    paint = q.clear > 0.0 ? 1.0 : saturate(q.s.matte + q.s.mirrored);
    if (q.unlit) return q.base;
#ifdef EXACT
    const Parts o = pathFrom(q, p.slot, instant, p.moment, S->bounces, rng);
    if (q.clear <= 0.0) mirror = (o.lampMirrored + o.roundMirrored) * c.exposure, lamp = o.lampMirrored * c.exposure;
    const float3 l = (q.emitted + o.lampMatte + o.lampMirrored + o.roundMatte + o.roundMirrored) * c.exposure;
    if (!all(l < 1e9)) { mirror = lamp = 0.0; return 0.0; }
    return l;
#else
    const Cells cells = *(Cells*)p.d;
    if (q.clear > 0.0) {  // no one's form yet: whole paths
        float3 sum = 0.0;
        [loop] for (uint j = 0; j < one_().clears; ++j) {
            const Parts o = pathFrom(q, p.slot, instant, p.moment, S->bounces, rng);
            const float3 l = (q.emitted + o.lampMatte + o.lampMirrored + o.roundMatte + o.roundMirrored) * c.exposure;
            if (all(l < 1e9)) sum += l;
        }
        return sum / float(one_().clears);
    }
    Vis v;
    v.body = h.body, v.prim = h.prim, v.bary = h.bary;
    const bool about = dot(placeAt(v, instant).n, q.n) < 0.0;
    float3 round;
    const Taken r = takenFrom(((Frame*)p.c)[0], v, uint2(~0u), about, 2.0);
    if (r.sum > 0.0) round = r.matte / r.sum;
    else { aroundAt(cells, q, h, rng, round); round *= c.exposure; }
    // The pixel's own light where it is of this thing; else what those about it have.
    const uint own = pixelOf(px);
    const Frame lit_ = ((Frame*)p.c)[1];
    const bool hard = one_().hard != 0u && one_().gloss != nullptr && (((uint*)p.f)[own] & 1u) != 0u;
    const bool mine = !hard && shown && lit_.geo[own].body == h.body && dot(octahedral(lit_.geo[own].normal), q.n) > 0.7;
    const Taken s = takenFrom(lit_, v, uint2(~0u), about, 2.0);
    float3 matte, mirrored;
    uint most = ~0u;
    if (!mine && !hard && shown && one_().nears != 0u) {
        float best = 0.5;
        [loop] for (int k_ = 0; k_ < 9; ++k_) {
            const int2 xy = int2(px) + int2(k_ % 3, k_ / 3) - 1;
            if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
            const uint j = pixelOf(uint2(xy));
            const float alike = lit_.geo[j].body == h.body ? dot(octahedral(lit_.geo[j].normal), q.n) : 0.0;
            if (alike > best) best = alike, most = j;
        }
    }
    if (mine) {
        matte = float3(lit_.light[own].matte), mirrored = float3(lit_.light[own].mirrored);
#ifdef FOURS
        const Fours f = ((Fours*)p.e)[own];
        const float3 l = f.of[quarter].rgb;
        mirrored += l - 0.25 * (f.of[0].rgb + f.of[1].rgb + f.of[2].rgb + f.of[3].rgb), lamp = l * q.s.mirrored;
#endif
    }
    else if (!hard && shown && s.sum > 0.0) matte = s.matte / s.sum, mirrored = s.mirrored / s.sum;
    else if (most != ~0u) matte = float3(lit_.light[most].matte), mirrored = float3(lit_.light[most].mirrored);
    else {
        const One set = *one_();
        Gives g;
        lampsGive(one_().lobes, q, q.s.width, instant, g);
        matte = 0.0;
        [loop] for (uint j = 0; j < min(S->nlamps, kLamps); ++j) if (any(g.matte[j] > 1e-3 * g.whole)) matte += without(g.matte[j], q.s.matte) * seesLamp(S->lamps[instant * S->nlamps + j], q, pointOf(S->lamps[instant * S->nlamps + j], q, q.s.width, false, evenly(k, pcg(own + j)), rng), p.slot, instant, p.moment);
        const float foot = 0.5 * h.t / size / set.unit, wide = widthFor(q, v, instant, foot);
        if (set.gloss != nullptr && wide >= set.gloss.least) {
            const Lobed o = lobeRead(*set.gloss, q, wide, v, h.t * 0.1, k * 4u, pcg(own), p.slot, instant, p.moment, true, true, rng, 4u);
            mirrored = o.light + o.lamps;
        } else {
            Surface m = q;
            m.s.gloss = 1.0;
            float density;
            const float2 u = evenly(k, pcg(own ^ 0x91u));
            const float3 way = set.guides > 1u ? guided(*set.gloss, q, v, u, set.guides, true, rng, density) : directionFrom(m, 0.0, u);
            const Answer a = answerOf(m, way);
            if (set.guides <= 1u) density = a.density;
            mirrored = 0.0;
            if (a.density > 0.0 && density > 0.0) {
                float far;
                mirrored = (set.gloss != nullptr ? broughtKept(cells, q, way, foot, 2.0 * wide, p.slot, instant, p.moment, true, rng, far) : wayBrings(cells, q, way, instant, rng, far, foot, 2.0 * q.s.width, 16.0)) * without(a.mirrored / density, q.s.mirrored);
                mirrored += without(lampsBy(g, q, way, far, p.slot, instant, p.moment, rng), q.s.mirrored);
            }
        }
        matte *= c.exposure, mirrored *= c.exposure;
        if (!all(matte + mirrored < 1e9)) matte = mirrored = 0.0;
    }
    mirror = mirrored * q.s.mirrored;
    return q.emitted * c.exposure + (matte + round) * q.s.matte + mirror;
#endif
}
// a: csStands'; b: Part, added to; n rays a pixel. c: Frame[2]: the light from all round, csOneJoin's; d: Cells; f: csStands' other; e: csOneJoin's Fours (FOURS); h: One
[shader("compute")]
[numthreads(8, 8, 1)]
void csView(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Camera cam = S->cameras[instant];
    const float cut = ((float4*)p.a)[i].z;
    Part o = {};
    [loop] for (uint k = 0; k < p.n; ++k) {
        const uint at = p.seed + k;
        Rng rng = rngOf(t.xy, at, p.frame ^ 0x3d1u);
        const float2 within = evenly(at, pcg(i));
        const uint quarter = quarterOf(within);
        const Eye e = eyeOf(cam, float2(t.xy) + within, float2(0.0));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, cam.near * size, 1e30, true, rng);
        const float c = discOf(cam, h.any() ? h.t / size : kAway);
        // What it meets, and now and then what lies behind that; one call for both, since all of it is compiled in line.
        const bool looks = cut < -1e8 && h.any() && (at & 3u) == 0u && (p.f == nullptr || (((uint*)p.f)[i] & 2u) != 0u);
        [loop] for (uint turn = 0u; turn < (looks ? 2u : 1u); ++turn) {
            Hit b = h;
            float d = c;
            bool found_ = true;
            if (turn == 1u) {
                float from = h.t;
                found_ = false;
                [loop] for (uint j = 0; j < 24u; ++j) {
                    b = closest(S, p.slot, instant, p.moment, e.from, e.way / size, from * 1.00001 + 1e-5, 1e30, false, rng);
                    if (!b.any()) break;
                    from = b.t;
                    const Surface x = surfaceOf(S, instant, b.body, b.prim, b.bary, -e.way / size);
                    if (c - discOf(cam, from / size) > S->height / 1080.0 && !x.within) { found_ = true; break; }
                }
                d = discOf(cam, found_ ? from / size : kAway);
            }
            float3 mirror = 0.0, paint = 0.0, lamp = 0.0;
            const float3 l = found_ ? lightThere(b, e, size, instant, at, t.xy, quarter, rng, turn == 0u, mirror, paint, lamp) : S->skies[instant].background.rgb;
            if (turn == 0u && c > cut) {
                o.near += float4(l, 1.0), o.mirror += float4(mirror, 1.0), o.paint += float4(paint, 1.0), o.discs.xy += float2(c, 1.0);
#ifdef FOURS
                o.lamps[quarter] += float4(lamp, 1.0);
#endif
            } else o.far += float4(l, 1.0), o.discs.zw += float2(d, 1.0);
        }
    }
    Part* to = (Part*)p.b + i;
    to.near += o.near, to.far += o.far, to.discs += o.discs, to.mirror += o.mirror, to.paint += o.paint;
#ifdef FOURS
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) to.lamps[j] += o.lamps[j];
#endif
}
// a: csStands'; b: Part; e: float4 out, eight pictures one after another: near, far, discs, mirror, shift, own, under, paint; and four more (FOURS), the quarters' lamps, mirrored, with how many samples
[shader("compute")]
[numthreads(8, 8, 1)]
void csRest(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), all = S->width * S->height;
    const Part s = ((Part*)p.b)[i];
    const bool whole = ((float4*)p.a)[i].z < -1e8;
    const float n = whole ? s.near.w : s.near.w + s.far.w;
    float4* o = (float4*)p.e;
    o[i] = s.near / n, o[all + i] = float4(s.far.rgb / max(s.far.w, 1.0), 1.0), o[2u * all + i] = float4(s.discs.x / max(s.discs.y, 1.0), s.discs.w > 0.0 ? s.discs.z / s.discs.w : -1e6, 0.0, 0.0), o[3u * all + i] = s.mirror / n, o[7u * all + i] = s.paint / max(s.paint.w, 1.0);
#ifdef FOURS
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) o[(8u + j) * all + i] = float4(s.lamps[j].rgb / max(s.lamps[j].w, 1.0), s.lamps[j].w);
#endif
}
// How a surface's normal turns with a move over it.
float3 turnOf(uint instant, Hit h, float3 n, float3 by) {
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + h.body]];
    const Pose m = S->poses[instant * S->nbodies + h.body];
    uint* i = S->indices + sh.firstIndex + 3u * h.prim;
    float3 a[3], k[3];
    [ForceUnroll] for (uint j = 0; j < 3u; ++j) { const Vertex v = S->vertices[sh.firstVertex + i[j]]; a[j] = placed(m, v.p), k[j] = normalize(turned(m, octahedral(v.normal))); }
    const float3 e = a[1] - a[0], f = a[2] - a[0], c = cross(e, f), sum = k[0] * (1.0 - h.bary.x - h.bary.y) + k[1] * h.bary.x + k[2] * h.bary.y;
    const float all_ = max(dot(c, c), 1e-30);
    const float3 d = (k[1] - k[0]) * (dot(cross(by, f), c) / all_) + (k[2] - k[0]) * (dot(cross(e, by), c) / all_), u = normalize(sum), o = (d - u * dot(u, d)) / length(sum);
    return dot(u, n) < 0.0 ? -o : o;
}
struct Moves { float3 p, d; };  // of a ray's beginning and of its way
Moves onto(Moves x, float3 way, float t, float3 g) { const float3 q = x.p + t * x.d; x.p = q - way * (dot(q, g) / dot(way, g)); return x; }
Moves mirroredMoves(Moves x, uint instant, Hit h, float3 way, float3 n) { const float3 dn = turnOf(instant, h, n, x.p); x.d = x.d - 2.0 * ((dot(x.d, n) + dot(way, dn)) * n + dot(way, n) * dn); return x; }
// One ray of a pixel's lobe, followed from mirror to mirror to what isn't one, with how its end moves (the lens study's chain): with the place in the picture, with the way it leaves
// the first surface, with that surface's own place. D: columns for the lens's two axes; turns: 1 over how far off what it shows stands, below 0 where a hollow mirror turns it over.
bool chainOf(Surface x, Hit h, float3 d, float3 n, float3 way, Moves onX, Moves onY, float3 lensX, float3 lensY, float radius, float z, uint instant, inout Rng rng, out float4 D, out float turns, out float light) {
    const Basis across = basisOf(way);
    Moves by[6];
    D = 0.0, turns = 0.0, light = 0.0;
    float3 kept = 1.0;
    by[0] = mirroredMoves(onX, instant, h, d, n), by[1] = mirroredMoves(onY, instant, h, d, n);
    by[2] = { float3(0.0), across.x }, by[3] = { float3(0.0), across.y }, by[4] = { across.x, float3(0.0) }, by[5] = { across.y, float3(0.0) };
    float3 from = leaving(x, x.g);
    float gone = z;
    [loop] for (uint m = 0; m < 7u; ++m) {
        const Hit o = closest(S, p.slot, instant, p.moment, from, way, 0.0, 1e30, false, rng);
        float t = min(o.t, 1e5);
        bool ends = !o.any() || m >= 6u;
        float3 lamp = -1.0;
        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards w; if (meetsLamp(S->lamps[instant * S->nlamps + k], from, way, w) && w.reach < t) t = w.reach, ends = true, lamp = w.light; }
        gone += t;
        Surface y;
        if (o.any() && lamp.x < 0.0) {
            y = surfaceOf(S, instant, o.body, o.prim, o.bary, -way);
            // A lobe wider than the lens looks from there shows the lens all the same light.
            if (!ends && !(luminance(y.s.matte) > 0.1 * luminance(y.s.mirrored)) && y.clear <= 0.0 && radius / gone >= 1.2 * y.s.width) {
                [ForceUnroll] for (uint k = 0; k < 6u; ++k) by[k] = mirroredMoves(onto(by[k], way, t, y.g), instant, o, way, y.n);
                way = reflect(way, y.n), from = leaving(y, y.g), kept *= y.s.mirrored;
                continue;
            }
        }
        if (lamp.x >= 0.0) kept *= lamp; else if (o.any()) kept *= pathClosed(*(Cells*)p.d, y, 0.0, 0.0, 1.0, rng.two(), p.slot, instant, p.moment, rng); else kept = 0.0;
        light = luminance(kept);
        [ForceUnroll] for (uint k = 0; k < 6u; ++k) by[k].p += t * by[k].d;
        break;
    }
    const Basis f = basisOf(way);
    float2 v[6];
    [ForceUnroll] for (uint k = 0; k < 6u; ++k) v[k] = f.into(by[k].p).xy;
    turns = (dot(v[2], v[4]) + dot(v[3], v[5])) / max(dot(v[2], v[2]) + dot(v[3], v[3]), 1e-20);
    const float det = v[0].x * v[1].y - v[1].x * v[0].y;
    if (abs(det) < 1e-12 * dot(v[0], v[0]) + 1e-30) return false;
    float2 c[2];
    const float3 l[2] = { reflect(lensX, n), reflect(lensY, n) };
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) { const float2 o = across.into(l[k]).xy, y = v[2] * o.x + v[3] * o.y; c[k] = float2(v[1].y * y.x - v[1].x * y.y, v[0].x * y.y - v[0].y * y.x) / det; }
    D = float4(c[0], c[1]);
    return true;
}
// Where what is mirrored stands: see the lens study's csShift. x: rays along the lobe whose mean by light it is (CHAIN; d: Cells), 0: one, to the first thing it meets.
[shader("compute")]
[numthreads(8, 8, 1)]
void csShift(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), all = S->width * S->height, instant = instantOf(p.frame);
    float4* o = (float4*)p.e;
    o[4u * all + i] = 0.0, o[5u * all + i] = 0.0, o[6u * all + i] = 0.0;
    const Camera cam = S->cameras[instant];
    const float cut = ((float4*)p.a)[i].z;
    Rng rng = rngOf(t.xy, 0u, 0u);
    float2 at = 0.0;
    Hit h;
    Eye e;
    float size = 1.0;
    bool found_ = false;
    [loop] for (uint k = 0; k < 9u && !found_; ++k) {
        at = float2(t.xy) + 0.5 + (k == 0u ? float2(0.0) : (float2((k - 1u) % 3u, (k - 1u) / 3u) - 1.0) * 0.4);
        e = eyeOf(cam, at, float2(0.0)), size = length(e.way);
        h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, cam.near * size, 1e30, true, rng);
        found_ = h.any() && discOf(cam, h.t / size) > cut;
    }
    // What the far part is of: where there are two in the pixel, the other; else the next behind that faces the eye.
    {
        Hit b = h;
        bool under = false;
        const float3 way = e.way / size;
        if (cut > -1e8) {
            [loop] for (uint k = 0; k < 64u && !under; ++k) {
                const Eye f = eyeOf(cam, float2(t.xy) + (float2(k % 8u, k / 8u) + 0.5) / 8.0, float2(0.0));
                const float fs = length(f.way);
                b = closest(S, p.slot, instant, p.moment, f.from, f.way / fs, cam.near * fs, 1e30, true, rng);
                under = b.any() && discOf(cam, b.t / fs) <= cut;
            }
        } else if (h.any()) {
            const float c = discOf(cam, h.t / size);
            [loop] for (uint j = 0; j < 24u && !under; ++j) {
                b = closest(S, p.slot, instant, p.moment, e.from, way, b.t * 1.00001 + 1e-5, 1e30, false, rng);
                if (!b.any()) break;
                under = c - discOf(cam, b.t / size) > S->height / 1080.0 && !surfaceOf(S, instant, b.body, b.prim, b.bary, -way).within;
            }
        }
        if (under) o[6u * all + i] = float4(float(b.body + 1u), 0.0, 0.0, 0.0);
    }
    if (!found_) return;
    const float3 d = e.way / size;
    const Surface x = surfaceOf(S, instant, h.body, h.prim, h.bary, -d);
    o[5u * all + i] = float4(float(h.body + 1u), x.n);
#ifdef CHAIN
    {
        const float r = 0.5 * cam.aperture;
        const float3 lensX = -normalize(cam.across) * r / h.t, lensY = -normalize(cam.down) * r / h.t, right = cam.across / float(S->width) / size, down = cam.down / float(S->height) / size;
        const Moves onX = onto({ float3(0.0), right - d * dot(d, right) }, d, h.t, x.g), onY = onto({ float3(0.0), down - d * dot(d, down) }, d, h.t, x.g);
        Surface one = x;
        one.s.gloss = 1.0;
        float4 sum = 0.0;
        float turns = 0.0, all_ = 0.0;
        [loop] for (uint k = 0; k < p.x; ++k) {
            const float3 way = directionFrom(one, 0.0, evenly(k, pcg(i)));
            if (dot(way, x.g) <= 0.0) continue;
            float4 D;
            float turn, light;
            if (!chainOf(x, h, d, normalize(way - d), way, onX, onY, lensX, lensY, r, h.t, instant, rng, D, turn, light)) continue;
            const float big = max(length(D.xy), length(D.zw)), most = 200.0 * S->height / 1080.0, by = light + 1e-4;
            if (!(light < 1e9)) continue;
            sum += (big > most ? D * (most / big) : D) * by, turns += turn * by, all_ += by;
        }
        if (all_ > 0.0) o[4u * all + i] = sum / all_, o[6u * all + i].y = turns / all_;
        return;
    }
#endif
    const float3 m = reflect(d, x.n);
    float far = min(closest(S, p.slot, instant, p.moment, leaving(x, x.g), m, 0.0, 1e30, false, rng).t, 1e5);
    [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards w; if (meetsLamp(S->lamps[instant * S->nlamps + k], x.at, m, w)) far = min(far, w.reach); }
    float3 dx[2];
    [loop] for (uint a = 0; a < 2u; ++a) {
        float3 sum = 0.0;
        float n = 0.0;
        [loop] for (uint b = 0; b < 2u; ++b) {
            const float s = b == 0u ? 0.35 : -0.35;
            const Eye f = eyeOf(cam, at + (a == 0u ? float2(s, 0.0) : float2(0.0, s)), float2(0.0));
            const float fs = length(f.way);
            const Hit g = closest(S, p.slot, instant, p.moment, f.from, f.way / fs, cam.near * fs, 1e30, true, rng);
            if (g.body != h.body || abs(discOf(cam, g.t / fs) - discOf(cam, h.t / size)) > 0.5) continue;
            const Surface y = surfaceOf(S, instant, g.body, g.prim, g.bary, -f.way / fs);
            if (dot(y.n, x.n) < 0.7) continue;
            sum += (y.at - x.at) / s + far * (reflect(f.way / fs, y.n) - m) / s, n += 1.0;
        }
        if (n == 0.0) return;
        dx[a] = sum / n;
    }
    const Basis f = basisOf(m);
    const float2 a0 = f.into(dx[0]).xy, a1 = f.into(dx[1]).xy;
    const float r = 0.5 * cam.aperture;
    const float2 b0 = f.into(far * reflect(-normalize(cam.across) * r / h.t, x.n)).xy, b1 = f.into(far * reflect(-normalize(cam.down) * r / h.t, x.n)).xy;
    const float det = a0.x * a1.y - a1.x * a0.y;
    o[2u * all + i].z = far, o[6u * all + i].y = 1.0 / far;
    if (abs(det) < 1e-12 * dot(a0, a0) + 1e-30) return;
    float4 D = float4(float2(a1.y * b0.x - a1.x * b0.y, a0.x * b0.y - a0.y * b0.x) / det, float2(a1.y * b1.x - a1.x * b1.y, a0.x * b1.y - a0.y * b1.x) / det);
    const float big = max(length(D.xy), length(D.zw)), most = 200.0 * S->height / 1080.0;
    // Where the lobe is wider than the lens looks from the surface, what is mirrored stays with the surface.
    const float held = one_().held == 0u ? 1.0 : smoothstep(0.25, 1.0, r / h.t * size / (2.0 * x.s.width));
    o[4u * all + i] = (big > most ? D * (most / big) : D) * held;
}

// ---- the light of the frames about, laid on a view ----------------------------------------------------------------------------------------------------------------
// Each pixel's place, where that frame's view shows it, gives the light that stays on the surface; the place there whose mirrored image is the one seen here gives the mirrored
// light (as csLook finds it for the lens and the shutter). Each counts as far as the two views, both cleaned, agree there. The nearest pixel is read: noise that is mixed between
// pixels would be taken for a drawing. a: float4[2 a pixel], added to: what stays, what is mirrored, with their weights; b: this frame's cleaned view, c: the other's (near, far,
// discs, mirror); e: the other's view, all of it; x: the other frame; y: how far they may lie apart, 256ths of a code; z: 1: what it mirrors moves by itself too
[shader("compute")]
[numthreads(8, 8, 1)]
void csCarry(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), plane = S->width * S->height, instant = instantOf(p.frame), mid = instantOf(p.x);
    const Camera eye = S->cameras[mid], c = S->cameras[instant];
    float4* view = (float4*)p.e; float4* mine = (float4*)p.b; float4* other = (float4*)p.c; float4* sum = (float4*)p.a + 2u * i;
    Rng rng = rngOf(t.xy, 0u, 0u);
    const Eye e = eyeOf(c, float2(t.xy) + 0.5, float2(0.0));
    const float size = length(e.way);
    const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
    if (!h.any() || !(mine[i].w > 0.0)) return;
    Vis v;
    v.body = h.body, v.prim = h.prim, v.bary = h.bary;
    const Place there = placeAt(v, mid), then = placeAt(v, instant);
    const float3 q = pixelAndDepth(eye, there.at);
    const int2 at = int2(floor(q.xy));
    if (q.z <= 0.0 || any(at < 0) || any(at >= int2(S->width, S->height))) return;
    const float near2 = float(p.y) * float(p.y) / 65536.0;
    const float3 m0 = mine[3u * plane + i].rgb / mine[i].w, r0 = max(mine[i].rgb - mine[3u * plane + i].rgb, 0.0) / mine[i].w, seen = encoded(agxFilm(r0 + m0));
    const uint j = pixelOf(uint2(at));
    const float slack = 2.4 * S->height / 1080.0;
    if (uint(view[5u * plane + j].x) != h.body + 1u || !(view[j].w > 0.0) || abs(view[2u * plane + j].x - discOf(eye, q.z)) > slack) return;
    const float3 r1 = max(other[j].rgb - other[3u * plane + j].rgb, 0.0) / max(other[j].w, 1e-6), apart = 255.0 * (encoded(agxFilm(r1 + m0)) - seen);
    const float w = exp(-dot(apart, apart) / 3.0 / near2);
    sum[0] += float4(max(view[j].rgb - view[3u * plane + j].rgb, 0.0) / view[j].w, 1.0) * w;
    // Where what is mirrored here stood in the other view.
    const float turns = view[6u * plane + j].y;
    const float side = dot(there.n, eye.origin - there.at) < 0.0 ? -1.0 : 1.0;
    const float3 n0 = there.n * side, n1 = then.n * side, d0 = normalize(there.at - eye.origin), way0 = reflect(d0, n0), way1 = reflect(e.way / size, n1);
    const float dist = length(there.at - eye.origin), radius = max(0.5 * eye.aperture, 1e-9);
    const Basis f = basisOf(way0);
    // What it mirrors may have moved by itself.
    float3 went = then.at - there.at;
    if (p.z != 0u) {
        Surface x = {};
        x.at = then.at, x.g = then.n * side;
        const Hit y = closest(S, p.slot, instant, p.moment, leaving(x, x.g), way1, 0.0, 1e30, false, rng);
        if (y.any()) { Vis b; b.body = y.body, b.prim = y.prim, b.bary = y.bary; went -= placeAt(b, instant).at - placeAt(b, mid).at; }
    }
    const float2 moved = f.into(went * turns + way1 - way0).xy;
    const float2 b0 = f.into(reflect(-normalize(eye.across) * radius / dist, n0)).xy, b1 = f.into(reflect(-normalize(eye.down) * radius / dist, n0)).xy;
    const float det = b0.x * b1.y - b1.x * b0.y;
    float2 of = abs(det) > 1e-3 * dot(b0, b0) ? float2(b1.y * moved.x - b1.x * moved.y, b0.x * moved.y - b0.y * moved.x) / det : float2(0.0);
    of *= smoothstep(0.25, 1.0, length(moved) / (2.0 * widthOf(h.body, mid)));
    float2 to = q.xy + view[4u * plane + j].xy * of.x + view[4u * plane + j].zw * of.y;
    bool stands = false;
    [loop] for (uint k = 0; k < 8u && !stands; ++k) {
        const int2 xy = int2(floor(to));
        if (any(xy < 0) || any(xy >= int2(S->width, S->height)) || uint(view[5u * plane + pixelOf(uint2(xy))].x) != h.body + 1u) return;
        const float4 E = view[4u * plane + pixelOf(uint2(xy))];
        const float2 next = q.xy + E.xy * of.x + E.zw * of.y;
        stands = length(next - to) < 0.75 + 0.05 * length(next - q.xy);
        to = k < 3u ? next : 0.5 * (next + to);
    }
    const int2 xy = int2(floor(to));
    if (!stands || any(xy < 0) || any(xy >= int2(S->width, S->height))) return;
    const uint l = pixelOf(uint2(xy));
    if (uint(view[5u * plane + l].x) != h.body + 1u || !(view[l].w > 0.0) || dot(view[5u * plane + l].yzw, n0) < 0.5) return;
    const float3 m1 = other[3u * plane + l].rgb / max(other[l].w, 1e-6), wide = 255.0 * (encoded(agxFilm(r0 + m1)) - seen);
    const float x = exp(-dot(wide, wide) / 3.0 / near2);
    sum[1] += float4(view[3u * plane + l].rgb / view[l].w, 1.0) * x;
}
// The view's own light joined with that. a: csCarry's; e: the view; f: float[2], added to; y: 1: its own counts for nothing where there is other
[shader("compute")]
[numthreads(8, 8, 1)]
void csCarried(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), plane = S->width * S->height;
    float4* view = (float4*)p.e; float4* sum = (float4*)p.a + 2u * i;
    const float a = view[i].w;
    if (!(a > 0.0)) return;
    const float3 m = view[3u * plane + i].rgb / a, r = max(view[i].rgb / a - m, 0.0);
    const float own = p.y != 0u ? 1e-3 : 1.0;
    const float3 m1 = (m * own + sum[1].rgb) / (own + sum[1].w), r1 = (r * own + sum[0].rgb) / (own + sum[0].w);
    view[i].rgb = (m1 + r1) * a, view[3u * plane + i].rgb = m1 * a;
    InterlockedAdd(((uint*)p.f)[0], uint(sum[0].w * 16.0)), InterlockedAdd(((uint*)p.f)[1], uint(sum[1].w * 16.0));
}

bool lets(uint body) { return S->materials[p.frame * S->nbodies + S->bodies[body].material].opacity < 1.0; }
// A whole path from a place that the view doesn't show; mirrored: only what is mirrored there. CLOSED: the lamps in closed form at everything it meets, what is matte by d: Cells.
float3 pathSeen(Surface at, Hit h, uint instant, uint moment, bool mirrored, inout Rng rng) {
#ifdef CLOSED
    if (mirrored) at.emitted = 0.0, at.s.matte = 0.0;
    return pathClosed(*(Cells*)p.d, at, 0.0, 0.0, 1.0, rng.two(), p.slot, instant, moment, rng);
#else
    const Parts o = pathFrom(at, p.slot, instant, moment, S->bounces, rng);
    return mirrored ? o.lampMirrored + o.roundMirrored : at.emitted + o.lampMatte + o.lampMirrored + o.roundMatte + o.roundMirrored;
#endif
}

// ---- the picture that the one view can give: true rays through the pixel, the lens and the shutter, whose light is read from the view. a: float4[2 a pixel], as csTruth's;
// b: Vis; d: Cells (CLOSED); e: csRest's; x: 1: what is mirrored stays on what mirrors it, 2: whole paths for what the view doesn't show, things and what they mirror; y: 1: no lens or shutter; z: 1: only the shutter's middle; f: uint[2], added to: samples, those that the view doesn't show, and those whose mirrored light it doesn't
[shader("compute")]
[numthreads(8, 8, 1)]
void csLook(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), plane = S->width * S->height, mid = instantOf(p.frame);
    float4* view = (float4*)p.e;
    const Camera eye = S->cameras[mid];
    const float radius = max(0.5 * eye.aperture, 1e-9);
    const float slack = 0.6 * S->height / 1080.0;
    const bool stuck = (p.x & 1u) != 0u;
    uint missed = 0u, outside = 0u;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(t.xy, p.seed + k, p.frame ^ 0x7f4a7c15u);
        const uint first = p.seed + k, moment = p.z != 0u ? p.moment : (first + pcg(i)) % S->moments, instant = p.frame * S->moments + moment;
        const Camera c = S->cameras[instant];
        const float2 within = evenly(first, pcg(i ^ 0x9d2cu)), on_lens = p.y != 0u ? float2(0.0) : evenly(first, pcg(i ^ 0x33u));
        float4* sum = (float4*)p.a + sumOf(i, within);
        const Eye e = eyeOf(c, float2(t.xy) + within, on_lens);
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
        if (!h.any()) { sum[1] += float4(S->skies[instant].background.rgb, 1.0); continue; }
        Vis v;
        v.body = h.body, v.prim = h.prim, v.bary = h.bary;
        const Place there = placeAt(v, mid);
        const float3 q = pixelAndDepth(eye, there.at);
        const float2 from = q.xy - 0.5;
        const int2 low = int2(floor(from));
        const float2 part = from - float2(low);
        const float disc_ = discOf(eye, q.z);
        float3 light = 0.0;
        float whole = 0.0, on_near = 0.0, turns = 0.0;
        float4 D = 0.0;
        // A thing that lets a share of the light through and what lies behind it are one picture in the view: whichever of them this ray met reads that.
        const bool through = lets(h.body);
        if (q.z > 0.0) [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
            const int2 xy = low + int2(int(s & 1u), int(s >> 1));
            if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
            const uint j = pixelOf(uint2(xy));
            const float w = ((s & 1u) != 0u ? part.x : 1.0 - part.x) * ((s >> 1) != 0u ? part.y : 1.0 - part.y) + 1e-4;
            const float4 near = view[j], discs = view[2u * plane + j], own = view[5u * plane + j];
            // Along a slanted surface a pixel's disc changes; what another thing's lies nearer than that is taken for this one.
            if ((uint(own.x) == h.body + 1u || through || (own.x > 0.0 && lets(uint(own.x) - 1u))) && near.w > 0.0 && abs(discs.x - disc_) < slack * 4.0) { light += (near.rgb - (stuck ? 0.0 : view[3u * plane + j].rgb)) / near.w * w, turns += view[6u * plane + j].y * w, D += view[4u * plane + j] * w, whole += w, on_near += w; }
            else if (abs(discs.y - disc_) < slack && uint(own.x) != h.body + 1u) light += view[plane + j].rgb * w, whole += w;
        }
        if (whole <= 0.0) {
            ++missed;
            if ((p.x & 2u) == 0u) continue;
            const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
            const float3 l = pathSeen(at, h, instant, moment, false, rng) * c.exposure;
            if (all(l < 1e9)) sum[0] += float4(l, 1.0), sum[1].w += 1.0;
            continue;
        }
        light /= whole;
        if (on_near > 0.0 && !stuck) {
            D /= on_near, turns /= on_near;
            // What is mirrored stood at Y = X + r / turns in the middle of the shutter, seen from the middle of the lens. For this point of the lens and this moment, with the
            // thing where it is then, it stands elsewhere; the view shows it at another place of the surface, and D says where, as if the eye had moved over the lens.
            const Place then = placeAt(v, instant);
            const float side = dot(there.n, eye.origin - there.at) < 0.0 ? -1.0 : 1.0;
            const float3 n0 = there.n * side, n1 = then.n * side, d0 = normalize(there.at - eye.origin), r0 = reflect(d0, n0), r1 = reflect(e.way / size, n1);
            const float dist = length(there.at - eye.origin);
            const Basis f = basisOf(r0);
            const float2 moved = f.into((then.at - there.at) * turns + r1 - r0).xy;
            const float2 b0 = f.into(reflect(-normalize(eye.across) * radius / dist, n0)).xy, b1 = f.into(reflect(-normalize(eye.down) * radius / dist, n0)).xy;
            const float det = b0.x * b1.y - b1.x * b0.y;
            float2 of = abs(det) > 1e-3 * dot(b0, b0) ? float2(b1.y * moved.x - b1.x * moved.y, b0.x * moved.y - b0.y * moved.x) / det : float2(0.0);
            // A lobe wider than that sees the same: what it mirrors stays with the surface.
            const float width = widthOf(h.body, mid);
            of *= smoothstep(0.25, 1.0, length(moved) / (2.0 * width));
            float3 mirror = 0.0, lamp_mean = 0.0;
            float got = 0.0;
            // The place that this point of the lens sees there: one whose own matrix leads to it. Where none does, nothing that the view shows is seen.
            float2 to = q.xy + D.xy * of.x + D.zw * of.y;
            bool stands = false;
            [loop] for (uint k = 0; k < 6u && !stands; ++k) {
                const int2 xy = int2(floor(to));
                if (any(xy < 0) || any(xy >= int2(S->width, S->height)) || uint(view[5u * plane + pixelOf(uint2(xy))].x) != h.body + 1u) break;
                const float4 E = view[4u * plane + pixelOf(uint2(xy))];
                const float2 next = q.xy + E.xy * of.x + E.zw * of.y;
                stands = length(next - to) < 0.75 + 0.05 * length(next - q.xy);
                to = k < 3u ? next : 0.5 * (next + to);
            }
            uint turn = stands ? 1u : 2u;
            [loop] for (; turn < 3u; ++turn) {
                if (turn == 2u) {
                    if ((p.x & 2u) != 0u) break;
                    to = q.xy;
                }
                const float2 g = to - 0.5;
                const int2 l = int2(floor(g));
                const float2 r = g - float2(l);
                [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
                    const int2 xy = l + int2(int(s & 1u), int(s >> 1));
                    if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
                    const uint j = pixelOf(uint2(xy));
                    const float4 near = view[j], own = view[5u * plane + j];
                    if (uint(own.x) != h.body + 1u || near.w <= 0.0) continue;
                    // Round a bend lies the same thing and another mirror.
                    if (dot(own.yzw, n0) < 0.5) continue;
                    const float w = ((s & 1u) != 0u ? r.x : 1.0 - r.x) * ((s >> 1) != 0u ? r.y : 1.0 - r.y) + 1e-4;
                    mirror += view[3u * plane + j].rgb / near.w * w, got += w;
#ifdef FOURS
                    float4 four = 0.0;
                    [ForceUnroll] for (uint m = 0; m < 4u; ++m) { const float4 x = view[(8u + m) * plane + j]; four += float4(x.rgb, 1.0) * x.w; }
                    lamp_mean += four.rgb / max(four.w, 1.0) * w;
#endif
                }
#ifdef FOURS
                // The lamps' part once more, from the quarters about that place, in the stead of the mean over whole pixels.
                if (got > 0.0) {
                    const float2 g2 = to * 2.0 - 0.5;
                    const int2 l2 = int2(floor(g2));
                    const float2 r2 = g2 - float2(l2);
                    float3 fine = 0.0;
                    float has = 0.0;
                    [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
                        const int2 at4 = l2 + int2(int(s & 1u), int(s >> 1)), xy = at4 >> 1;
                        if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
                        const uint j = pixelOf(uint2(xy));
                        const float4 own = view[5u * plane + j], x = view[(8u + uint(at4.x & 1) + 2u * uint(at4.y & 1)) * plane + j];
                        if (uint(own.x) != h.body + 1u || !(x.w > 0.0) || dot(own.yzw, n0) < 0.5) continue;
                        const float w = ((s & 1u) != 0u ? r2.x : 1.0 - r2.x) * ((s >> 1) != 0u ? r2.y : 1.0 - r2.y) + 1e-4;
                        fine += x.rgb * w, has += w;
                    }
                    if (has > 0.0) mirror += (fine / has - lamp_mean / got) * got;
                }
#endif
                if (got > 0.0) break;
            }
            if (turn >= 2u) ++outside;
            if (got > 0.0) light += mirror / got * (on_near / whole);
            else {
                const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
                const float3 l = pathSeen(at, h, instant, moment, true, rng) * c.exposure;
                if (at.clear <= 0.0 && all(l < 1e9)) light += l * (on_near / whole);
            }
        }
        if (all(light == light)) sum[0] += float4(max(light, 0.0), 1.0);
        sum[1].w += 1.0;
    }
    InterlockedAdd(((uint*)p.f)[0], p.n), InterlockedAdd(((uint*)p.f)[1], missed), InterlockedAdd(((uint*)p.f)[2], outside);
}
