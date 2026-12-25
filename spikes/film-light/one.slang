// One sharp view of a frame, and the picture read from it: no lens, one instant, light and depth of what each pixel shows, a second depth behind it, what is mirrored
// apart with where it stands. This is the engine's coming form. The view's files are what the lens study reads (spikes/3d-lens on scratch/3d-lens, whose csStands,
// csView, csRest and csShift these kernels follow).
// Its light is one of three: by whole paths (EXACT); by the engine's estimate, a few rays by chance along each lobe; or by the lobe's middle, nothing by chance.
#include "kept.slang"
namespace eng {
#include "engine_lamps.slang"
}

// What things send by mirroring, kept: a table by place, side and the way it is sent, each entry a mean over its cell and its bin of ways. A lobe that is wider than a bin,
// or a thing whose own lobe is, needs no more than that; so a chain ends at the first such thing, and what a few rays would find as sparks is a mean of many.
struct Sender { Spot at; uint to, bins; };
struct Glosses { uint* keys; Sender* from; uint* filled; float4* light; uint* list; uint* count; uint mask; float size; uint bins; float least; float4* lamps; uint arrives; uint looks; };  // size, bins: the coarsest, halved and doubled for narrower lobes and nearer things; least: lobes (GGX's alpha) from which on it serves

struct One {
    uint4* lobes;        // the engine's table of lobes
    uint rays;           // along the lobe, a pixel
    uint steps;          // so many things are followed, the last one's mirrored part an even light
    uint middle;         // 1: the lobe's middle alone
    uint lampRays;       // for the lamps' shadows on what the pixel shows
    float dulls;         // how much of the lobes before widens what a met thing mirrors of the lamps
    uint behind;         // rays for the light of what lies behind
    uint still;          // 1: the same numbers in every frame
    float least;         // a lobe wider than this isn't followed further: its even light stands for it
    float unit;          // px of the picture for a unit of slope
    uint held;           // 1: what a wide lobe mirrors stays with its surface
    uint aims;           // 2: by one sample of the lamp, weighed beside the lobe's (bringFrom); 1: a lamp is asked for what is mirrored where the lobe looks; 0: anywhere on it
    uint places;         // of a pixel, at which the lamps' closed forms are taken: a small bright mirror image has edges
    float cones;         // how much of the bend within a ray's foot widens what a polished thing sends; 0: none
    float soft;          // so much of the lens's disc a pixel's light may be a mean over
    float bound;         // the most that one ray may bring, exposed (0: anything): fewer sparks, and their light lost
    uint pad[3];
    Glosses* gloss;      // light kept by place and by the way it is sent; 0: none
};
One* one_() { return (One*)p.h; }
bool set_aims() { return one_().aims != 0u; }

// ---- the lamps in closed form ---------------------------------------------------------------------------------------------------
eng::Lamp engLamp(Lamp l) {
    eng::Lamp o = {};
    if (l.kind == 0.0) { o.kind = eng::kLampSun, o.at = l.at, o.size = 2.0 * sin(max(l.size, 1e-3) * 0.25), o.light = l.light; return o; }
    o.kind = eng::kLampRectangle, o.at = l.at, o.x = l.x, o.y = dot(cross(l.x, l.y), l.way) > 0.0 ? -l.y : l.y, o.light = l.light, o.flags = uint(l.flags) & 1u;
    return o;
}
struct Gives { float3 matte[kLamps], mirrored[kLamps]; float whole; };
void lampsGive(Surface at, float width, uint instant, out Gives o) {
    eng::Scattering s;
    s.position = at.at, s.normal = at.n, s.toEye = at.v, s.nv = max(dot(at.n, at.v), 1e-4), s.diffuse = any(at.s.matte > 0.0) ? 1.0 : 0.0, s.f0 = at.s.f0, s.width = width, s.emitted = 0.0;
    eng::LobeTableAt table = { one_().lobes };
    eng::Lobe lobe = eng::lobeOf(s, table);
    lobe.matte = at.s.matte;
    o.whole = 0.0;
    [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
        const eng::LampLight l = eng::lampLight<6u>(s, lobe, engLamp(S->lamps[instant * S->nlamps + k]));
        o.matte[k] = l.diffusePart(), o.mirrored[k] = l.mirroredPart();
        o.whole += luminance(o.matte[k] + o.mirrored[k]);
    }
}
float seesLamp(Lamp l, Surface at, float2 u, uint slot, uint instant, uint moment) {
    const Towards t = towardsLamp(l, at.at, u);
    if (dot(t.way, at.n) <= 0.0) return 0.0;
    const float gl = dot(t.way, at.g);
    return open(S, slot, instant, moment, leaving(at, at.g), gl > 0.0 ? t.way : normalize(t.way - at.g * (gl - 1e-4)), t.reach * 0.9999);
}
// The point of a lamp nearest to a way, as towardsLamp's two numbers.
float2 nearestOf(Lamp l, float3 at, float3 way) {
    if (l.kind == 0.0) return float2(0.0);
    const float c = dot(way, l.way);
    float3 q;
    const float t = abs(c) > 1e-6 ? dot(l.at - at, l.way) / c : -1.0;
    if (t > 0.0) q = at + way * t - l.at;
    else { const float3 to = l.at - at; q = at + way * length(to) - l.at; }
    return saturate(float2(dot(q, l.x) / dot(l.x, l.x), dot(q, l.y) / dot(l.y, l.y)) * 0.5 + 0.5);
}
struct Lamped { float3 matte, mirrored; };
// By `rays` of the lamps, each for one that is chosen by what it gives; or (`middle`) every lamp that gives something by one ray to the point nearest to where the lobe looks.
Lamped lampsAt(Surface at, float width, uint slot, uint instant, uint moment, uint rays, bool middle, inout Rng rng) {
    Gives g;
    lampsGive(at, width, instant, g);
    Lamped o = {};
    if (!(g.whole > 0.0)) return o;
    const uint n = min(S->nlamps, kLamps);
    if (middle) {
        const float3 way = reflect(-at.v, at.n);
        [loop] for (uint k = 0; k < n; ++k) {
            if (luminance(g.matte[k] + g.mirrored[k]) < 1e-3 * g.whole) continue;
            const Lamp l = S->lamps[instant * S->nlamps + k];
            if (any(g.mirrored[k] > 0.0)) o.mirrored += g.mirrored[k] * seesLamp(l, at, nearestOf(l, at.at, way), slot, instant, moment);
            if (any(g.matte[k] > 0.0)) o.matte += g.matte[k] * seesLamp(l, at, rng.two(), slot, instant, moment);
        }
        return o;
    }
    // One part of one lamp for each ray. For what is mirrored the lamp is asked where the lobe looks, by a way that chance takes from it: a mirror that looks past a
    // thing sees the lamp whole, however much of it that thing hides from the place.
    const float turn = rng.one();
    Surface m = at;
    m.s.gloss = 1.0, m.s.width = width;
    [loop] for (uint r = 0; r < rays; ++r) {
        float u = (float(r) + turn) / float(rays) * g.whole;
        uint k = 0u;
        float w = 0.0;
        bool shiny = false;
        [loop] for (; k < n; ++k) {
            w = luminance(g.matte[k]), u -= w;
            if (u < 0.0) break;
            w = luminance(g.mirrored[k]), u -= w;
            if (u < 0.0) { shiny = true; break; }
        }
        if (k >= n || w <= 0.0) continue;
        const Lamp l = S->lamps[instant * S->nlamps + k];
        const float2 v = rng.two();
        const float by = g.whole / (w * float(rays)) * seesLamp(l, at, shiny && set_aims() ? nearestOf(l, at.at, directionFrom(m, 0.0, v)) : v, slot, instant, moment);
        if (shiny) o.mirrored += g.mirrored[k] * by; else o.matte += g.matte[k] * by;
    }
    return o;
}

// ---- the chain ------------------------------------------------------------------------------------------------------------------
// What comes along a surface's lobe but the lamps' light: of what the surface mirrors, its colour of mirroring taken out.
float3 alongLobe(Cells c, Surface at, float2 u, uint slot, uint instant, uint moment, inout Rng rng, out float reach) {
    const One set = *one_();
    const bool middle = set.middle != 0u;
    reach = 1e30;
    Surface q = at;
    float3 light = 0.0, through = 1.0;
    float wide2 = 0.0;                             // the lobes before, together, by the square
    [loop] for (uint step = 1u; ; ++step) {
        Surface m = q;
        m.s.gloss = 1.0;
        float3 way;
        if (middle) way = reflect(-q.v, q.n);
        else {
            way = directionFrom(m, 0.0, step == 1u ? u : rng.two());
            const Answer a = answerOf(m, way);
            if (!(a.density > 0.0)) return light;
            through *= without(a.mirrored / a.density, q.s.mirrored);
        }
        const float gl = dot(way, q.g);
        const float3 bent = gl > 0.0 ? way : normalize(way - q.g * (gl - 1e-4));
        const Hit h = closest(S, slot, instant, moment, leaving(q, q.g), bent, 0.0, 1e30, false, rng);
        if (step == 1u) {
            reach = h.t;
            // A lamp on the way is what one sees there.
            [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards w; if (meetsLamp(S->lamps[instant * S->nlamps + k], at.at, bent, w)) reach = min(reach, w.reach); }
        }
        if (!h.any()) { if ((S->choices & kSkyLight) != 0u) light += through * skyFrom(S->skies[instant], way); return light; }
        wide2 += q.s.width * q.s.width;
        const float3 eye = -bent;
        const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, eye);
        if (r.clear > 0.0) {
            const Onward on = onward(r, rng.two(), middle ? 1.0 : rng.one());
            return light + through * (r.emitted + on.through * bringFrom(c, leaving(r, on.way), r.g, on.way, slot, instant, moment, rng, r.s.width, true, on.inside ? r.absorbs : 0.0).light);
        }
        const float width = min(sqrt(r.s.width * r.s.width + set.dulls * wide2), 1.0);
        const Lamped l = lampsAt(r, width, slot, instant, moment, 1u, middle, rng);
        float3 round;
        aroundAt(c, r, h, rng, round);
        light += through * (r.emitted + l.matte + l.mirrored + round * r.s.matte);
        if (step >= set.steps || r.s.width >= set.least) return light + through * round * r.s.mirrored;
        through *= r.s.mirrored;
        q = r;
    }
}
float4 numbers(uint2 px, uint i, uint salt) { const uint f = one_().still != 0u ? 0u : p.frame; const uint at = alongZ(px) * max(one_().rays, 1u) + i; return float4(evenly(at, pcg(f ^ salt)), evenly(at, pcg(f ^ salt ^ 0x5bd1u))); }

// A pixel's light by few rays. a: Vis; b: Geo; d: Cells; e: Light out: matte: the lamps' on what is matte; mirrored: all that is mirrored, colours out; h: One. Rays begin at places of their own within the pixel.
[shader("compute")]
[numthreads(8, 8, 1)]
void csOneShine(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    Light o = {};
    if (((Geo*)p.b)[i].body != ~0u) {
        const One set = *one_();
        const Cells cells = *(Cells*)p.d;
        const Camera c = S->cameras[instant];
        const Surface mid = seenAt(v, instant);
        float3 matte = 0.0, mirrored = 0.0;
        float squares = 0.0, near = 0.0, n = 0.0;
        [loop] for (uint k = 0; k < set.rays; ++k) {
            Rng rng = rngOf(t.xy, p.seed + k, (set.still != 0u ? 0u : p.frame) ^ 0x11c1b3c6u);
            const float4 u = numbers(t.xy, k, 0x55u);
            Surface q = mid;
            if (set.rays > 1u) {
                const Eye e = eyeOf(c, float2(t.xy) + u.zw, float2(0.0));
                const float size = length(e.way);
                const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
                if (h.body == v.body) { const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size); if (dot(r.n, mid.n) > 0.7) q = r; }
            }
            const Lamped l = lampsAt(q, q.s.width, p.slot, instant, p.moment, set.lampRays, set.middle != 0u, rng);
            float reach;
            const float3 b = (without(l.mirrored, q.s.mirrored) + alongLobe(cells, q, u.xy, p.slot, instant, p.moment, rng, reach)) * c.exposure, a = without(l.matte, q.s.matte) * c.exposure;
            if (!all(a + b < 1e9)) continue;
            matte += a, mirrored += b, squares += luminance(b) * luminance(b), near += 1.0 / max(reach, 1e-3), n += 1.0;
        }
        if (n > 0.0) o.matte = H3(min(matte / n, 6e4)), o.mirrored = H3(min(mirrored / n, 6e4)), o.near = H(min(near / n, 6e4)), o.mirroreds = H(min(errorOf(luminance(mirrored), squares, n), 6e4)), o.n = H(n);
    }
    ((Light*)p.e)[i] = o;
}

// ---- light kept by the way it is sent -------------------------------------------------------------------------------------------------------------------------
uint2 wayBin(uint bins, float3 way) { return min(uint2(onSquare(way) * float(bins)), bins - 1u); }
int sender(Glosses g, float size, uint bins, float3 at, float3 n, float3 way, bool makes, Sender from) {
    const int3 q = int3(floor(at / size + n * 0.05));
    const float3 a = abs(n);
    const uint side = a.x > a.y && a.x > a.z ? (n.x > 0.0 ? 0u : 1u) : a.y > a.z ? (n.y > 0.0 ? 2u : 3u) : (n.z > 0.0 ? 4u : 5u);
    const uint2 b = wayBin(bins, way);
    const uint h = pcg(uint(q.x) + pcg(uint(q.y) + pcg(uint(q.z) + pcg(side + 8u * (b.x + bins * b.y) + pcg(asuint(size))))));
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
// One sample of what a surface sends to `v` by mirroring, lamps and all.
float3 mirroredBy(Cells c, Surface q, uint slot, uint instant, uint moment, inout Rng rng) {
    Surface m = q;
    m.s.gloss = 1.0;
    Answer how;
    float weight, reach;
    const float which = rng.one();
    const float3 l = lampRay(m, slot, instant, moment, float3(which, rng.two()), how, weight);
    const float3 r = l * how.mirrored * weight + q.s.mirrored * mirroredRay(c, q, slot, instant, moment, rng.two(), rng, reach);
    return all(r < 1e9) ? r : 0.0;
}
// Kept, if it is there; else it is asked for (the entry is made) and one sample stands for it. wide: of the lobes before; far: how far the ray came, whose foot is thus about wide * far.
float3 keptFrom(Cells c, Glosses g, Surface q, Hit h, float wide, uint slot, uint instant, uint moment, inout Rng rng) {
    const Basis b = basisOf(q.g);
    const float size = g.size * exp2(-clamp(ceil(log2(g.size / max(wide * h.t, 1e-6))), 0.0, 4.0));
    const uint bins = g.bins << uint(clamp(ceil(log2(3.5 / float(g.bins) / (2.0 * wide))), 0.0, 3.0));
    const float2 u = (rng.two() - 0.5) * size;
    const float3 way = onSphere(clamp(onSquare(q.v) + (rng.two() - 0.5) / float(bins), 0.0, 0.99999));
    Sender from;
    int j = sender(g, size, bins, q.at + b.x * u.x + b.y * u.y, q.g, way, false, from);
    if (j >= 0 && g.light[j].w > 0.0) return g.light[j].rgb;
    j = sender(g, size, bins, q.at, q.g, q.v, false, from);
    if (j >= 0 && g.light[j].w > 0.0) return g.light[j].rgb;
    from.at.body = h.body, from.at.prim = h.prim, from.at.bary = h.bary, from.at.side = toOctahedral(q.g), from.to = toOctahedral(q.v), from.bins = bins;
    sender(g, size, bins, q.at, q.g, q.v, true, from);
    return mirroredBy(c, q, slot, instant, moment, rng);
}
// How fast a surface's normal turns, by unit of length: over the edges of the triangle, their mean by the square.
float bendOf(uint instant, uint body, uint prim) {
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + body]];
    const Pose m = S->poses[instant * S->nbodies + body];
    uint* i = S->indices + sh.firstIndex + 3u * prim;
    float3 at[3], n[3];
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) { const Vertex v = S->vertices[sh.firstVertex + i[k]]; at[k] = placed(m, v.p), n[k] = normalize(turned(m, octahedral(v.normal))); }
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) { const float3 d = at[k] - at[(k + 1u) % 3u], e = n[k] - n[(k + 1u) % 3u]; sum += dot(e, e) / max(dot(d, d), 1e-12); }
    return sqrt(sum / 3.0);
}
// ---- light kept by the way it arrives: the same table, its ways those that lead away from the place. It doesn't depend on the eye. `lamps`: what the lamps that stand on a way add.
float arrivalSize(Glosses g, float width, float far) { return g.size * exp2(-clamp(ceil(log2(g.size / max(2.0 * width * far, 1e-6))), 0.0, 4.0)); }
uint arrivalBins(Glosses g, float width) { return g.bins << uint(clamp(ceil(log2(3.5 / float(g.bins) / (2.0 * width))), 0.0, 3.0)); }
bool arriving(Glosses g, Surface q, Vis v, float size, uint bins, float3 way, inout Rng rng, bool makes, out float3 light, out float3 lamps) {
    const Basis b = basisOf(q.g);
    const float2 u = (rng.two() - 0.5) * size;
    const float3 aside = onSphere(clamp(onSquare(way) + (rng.two() - 0.5) / float(bins), 0.0, 0.99999));
    Sender from;
    light = lamps = 0.0;
    int j = dot(aside, q.g) > 0.0 ? sender(g, size, bins, q.at + b.x * u.x + b.y * u.y, q.g, aside, false, from) : -1;
    if (j < 0 || g.light[j].w <= 0.0) j = sender(g, size, bins, q.at, q.g, way, false, from);
    if (makes) {
        from.at.body = v.body, from.at.prim = v.prim, from.at.bary = v.bary, from.at.side = toOctahedral(q.g), from.to = toOctahedral(way), from.bins = bins;
        sender(g, size, bins, q.at, q.g, way, true, from);
    }
    if (j < 0 || g.light[j].w <= 0.0) return false;
    light = g.light[j].rgb, lamps = g.lamps[j].rgb;
    return true;
}
// What arrives for the entries of the list. x of them, by n rays from the seed-th on, z in all. d: Cells; h: One
[shader("compute")]
[numthreads(64, 1, 1)]
void csArrive(uint3 t : SV_DispatchThreadID) {
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.x) return;
    const Glosses g = *one_().gloss;
    const Cells c = *(Cells*)p.d;
    const uint i = g.list[which], instant = instantOf(p.frame), n = min(g.filled[i], kSpots);
    float3 sum = 0.0, lamps = 0.0;
    float count = 0.0;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(uint2(i, 0u), p.seed + k, 0x4545f491u);
        const Sender s = g.from[i * kSpots + (p.seed + k) % max(n, 1u)];
        const float2 bin = float2(wayBin(s.bins, octahedral(s.to)));
        float3 way = onSphere(min((bin + evenly(p.seed + k, pcg(i))) / float(s.bins), 0.99999));
        const Surface q = surfaceOf(S, instant, s.at.body, s.at.prim, s.at.bary, octahedral(s.at.side));
        if (dot(way, q.g) <= 0.0) way = octahedral(s.to);
        if (dot(way, q.g) <= 0.0) continue;
        const Brought b = bringFrom(c, leaving(q, q.g), q.g, way, p.slot, instant, p.moment, rng, q.s.width);
        if (!all(b.light < 1e9)) continue;
        sum += b.light, count += 1.0;
        [loop] for (uint m = 0; m < min(S->nlamps, kLamps); ++m) { Towards l; if (meetsLamp(S->lamps[instant * S->nlamps + m], q.at, way, l) && l.reach <= b.reach) lamps += l.light; }
    }
    const float4 had = p.seed == 0u ? 0.0 : g.light[i], had_lamps = p.seed == 0u ? 0.0 : g.lamps[i];
    const bool ends = p.seed + p.n >= p.z;
    const float all_ = had.w + count, by = ends ? 1.0 / max(all_, 1.0) : 1.0;  // sums until the last
    g.light[i] = float4((had.rgb + sum) * by, all_ > 0.0 ? (ends ? 1.0 : all_) : (ends ? 1.0 : 0.0));
    g.lamps[i] = float4((had_lamps.rgb + lamps) * by, 0.0);
}

float3 broughtKept(Cells c, Surface at, float3 way, float foot, float cone, uint slot, uint instant, uint moment, inout Rng rng, out float far) {  // foot, cone: how wide what is asked for is here, and by how much more with the way
    const One set = *one_();
    const Glosses g = *set.gloss;
    Surface q = at;
    float3 light = 0.0, through = 1.0;
    float wide2 = at.s.width * at.s.width, density = 1.0;
    far = 1e30;
    [loop] for (uint step = 1u; ; ++step) {
        const float gl = dot(way, q.g);
        const float3 bent = gl > 0.0 ? way : normalize(way - q.g * (gl - 1e-4));
        const Hit h = closest(S, slot, instant, moment, leaving(q, q.g), bent, 0.0, 1e30, false, rng);
        if (step == 1u) far = h.t;
        else [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) { Towards t; if (meetsLamp(S->lamps[instant * S->nlamps + k], q.at, way, t) && t.reach <= h.t) light += through * t.light * (density / (density + chanceOf(k, q, instant) * t.density)); }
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
        if (g.arrives != 0u) {
            // What comes here is a cone: as wide as the lobes and the bends before made it. A polished thing that bends within the cone's foot sends the mean of what it mirrors
            // over all those ways, as a brushed one would.
            const float bend = set.cones > 0.0 ? bendOf(instant, h.body, h.prim) : 0.0, foot0 = foot + cone * h.t, spread = set.cones * bend * foot0, as_wide = min(sqrt(r.s.width * r.s.width + spread * spread), 1.0);
            foot = foot0, cone += 2.0 * bend * foot0 + 2.0 * r.s.width;
            if (as_wide >= g.least) {
                // The first brushed thing ends the chain: what arrives there is kept, its lamps with it.
                Surface m = r;
                m.s.gloss = 1.0, m.s.width = as_wide;
                Vis v;
                v.body = h.body, v.prim = h.prim, v.bary = h.bary;
                const float size = arrivalSize(g, as_wide, h.t * 0.5);
                const uint bins = arrivalBins(g, as_wide), turn = rng.word();
                // Many ways along its lobe, since reading costs no ray: one alone would find its lamps as sparks.
                float3 sum = 0.0;
                float count = 0.0;
                [loop] for (uint k = 0; k < g.looks; ++k) {
                    const float3 to = directionFrom(m, 0.0, evenly(k, turn));
                    const Answer a = answerOf(m, to);
                    float3 l, lamps;
                    count += 1.0;
                    if (!(a.density > 0.0) || dot(to, r.g) <= 0.0) continue;
                    if (arriving(g, r, v, size, bins, to, rng, p.y != 0u, l, lamps)) sum += (l + lamps) * a.mirrored / a.density; else count -= 1.0;
                }
                if (count > 0.0) return light + through * sum / count;
                return light + through * mirroredBy(c, r, slot, instant, moment, rng);
            }
        } else if (wide2 >= g.least * g.least) return light + through * keptFrom(c, g, r, h, sqrt(wide2), slot, instant, moment, rng);
        if (step >= set.steps) { aroundAt(c, r, h, rng, round); return light + through * round * r.s.mirrored; }
        Surface m = r;
        m.s.gloss = 1.0;
        Answer how;
        float weight;
        const float which = rng.one();
        const float3 lamp = lampRay(m, slot, instant, moment, float3(which, rng.two()), how, weight);
        light += through * lamp * how.mirrored * weight;
        way = directionFrom(m, 0.0, rng.two());
        const Answer a = answerOf(m, way);
        if (!(a.density > 0.0)) return light;
        density = a.density;
        through *= a.mirrored / a.density, wide2 += r.s.width * r.s.width, q = r;
    }
}
// The entries that have no light yet, or (x: 1) all. h: One
[shader("compute")]
[numthreads(64, 1, 1)]
void csSenders(uint3 t : SV_DispatchThreadID) {
    const Glosses g = *one_().gloss;
    const uint i = t.x + t.y * 4096u * 64u;
    if (i > g.mask || g.keys[i] == 0u || (p.x == 0u && g.light[i].w > 0.0)) return;
    uint at;
    InterlockedAdd(g.count[0], 1u, at);
    g.list[at] = i;
}
// Their light: x of them, by n samples from the seed-th on, z in all. d: Cells; h: One
[shader("compute")]
[numthreads(64, 1, 1)]
void csSend(uint3 t : SV_DispatchThreadID) {
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.x) return;
    const Glosses g = *one_().gloss;
    const Cells c = *(Cells*)p.d;
    const uint i = g.list[which], instant = instantOf(p.frame), n = min(g.filled[i], kSpots);
    float3 sum = 0.0;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(uint2(i, 0u), p.seed + k, 0x3545f491u);
        const Sender s = g.from[i * kSpots + (p.seed + k) % max(n, 1u)];
        const float2 bin = float2(wayBin(s.bins, octahedral(s.to)));
        const float3 v = onSphere(min((bin + rng.two()) / float(s.bins), 0.99999));
        const Surface q = surfaceOf(S, instant, s.at.body, s.at.prim, s.at.bary, v);
        if (dot(q.g, octahedral(s.at.side)) < 0.0 || dot(q.n, v) <= 0.0) { const Surface r = surfaceOf(S, instant, s.at.body, s.at.prim, s.at.bary, octahedral(s.to)); sum += mirroredBy(c, r, p.slot, instant, p.moment, rng); continue; }
        sum += mirroredBy(c, q, p.slot, instant, p.moment, rng);
    }
    const float4 had = p.seed == 0u ? 0.0 : g.light[i];
    g.light[i] = float4((had.rgb * float(p.seed) + sum) / float(p.seed + p.n), p.seed + p.n >= p.z ? 1.0 : 0.0);
}

// ---- rays that a pixel's neighbours use too, as the engine's (shaders/view3d/mirror.slang) ----------------------------------------------------------------
// The ray along a lobe also says whether the lamps on its way are seen: a lamp's light on what mirrors is the closed form's, times the share of the rays towards it that arrive.
struct Sent { uint way; float far, density; H3 light; H pad; };   // where it went; how far to what it met; how thickly its surface's ways lie there (under 0: no ray); what comes along it but the lamps' own light
// What comes along a way from a surface but for the lamps that stand on it: the things met, each with its lamps, as far as `steps`.
float3 broughtAlong(Cells c, Surface at, float3 way, uint slot, uint instant, uint moment, inout Rng rng, out float far) {
    const One set = *one_();
    const uint n = min(S->nlamps, kLamps);
    Surface q = at;
    float3 light = 0.0, through = 1.0;
    float wide2 = 0.0;
    Gives g;                                       // of q, from the second step on
    far = 1e30;
    [loop] for (uint step = 1u; ; ++step) {
        const float gl = dot(way, q.g);
        const float3 bent = gl > 0.0 ? way : normalize(way - q.g * (gl - 1e-4));
        const Hit h = closest(S, slot, instant, moment, leaving(q, q.g), bent, 0.0, 1e30, false, rng);
        if (step == 1u) far = h.t;
        else {
            // The lamps on what was met last: those on this way are seen or not by it; of the others one is asked, at its point nearest to the way.
            float rest = 0.0, pick = rng.one();
            uint which = ~0u;
            [loop] for (uint k = 0; k < n; ++k) {
                const float w = luminance(g.mirrored[k]);
                if (w <= 0.0) continue;
                Towards t;
                if (meetsLamp(S->lamps[instant * S->nlamps + k], q.at, bent, t)) { if (t.reach <= h.t * 1.0001) light += through * g.mirrored[k]; continue; }
                rest += w;
                if (pick * rest < w) which = k, pick = pick * rest / w; else pick = (pick * rest - w) / max(rest - w, 1e-30);
            }
            if (which != ~0u) {
                const Lamp l = S->lamps[instant * S->nlamps + which];
                light += through * g.mirrored[which] * (rest / luminance(g.mirrored[which])) * seesLamp(l, q, nearestOf(l, q.at, bent), slot, instant, moment);
            }
            through *= q.s.mirrored;               // of what lies on: the share of the way itself is in `turn` below
        }
        if (!h.any()) { if ((S->choices & kSkyLight) != 0u) light += through * skyFrom(S->skies[instant], way); return light; }
        wide2 += q.s.width * q.s.width;
        const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, -bent);
        if (r.clear > 0.0) {
            const Onward on = onward(r, rng.two(), rng.one());
            return light + through * (r.emitted + on.through * bringFrom(c, leaving(r, on.way), r.g, on.way, slot, instant, moment, rng, r.s.width, true, on.inside ? r.absorbs : 0.0).light);
        }
        lampsGive(r, min(sqrt(r.s.width * r.s.width + set.dulls * wide2), 1.0), instant, g);
        float3 round;
        aroundAt(c, r, h, rng, round);
        light += through * (r.emitted + round * r.s.matte);
        if (any(r.s.matte > 0.0)) {
            float whole = 0.0, pick = rng.one();
            uint which = 0u;
            [loop] for (uint k = 0; k < n; ++k) whole += luminance(g.matte[k]);
            float u = pick * whole;
            [loop] for (; which < n - 1u; ++which) { u -= luminance(g.matte[which]); if (u < 0.0) break; }
            const float w = luminance(g.matte[which]);
            if (w > 0.0) light += through * g.matte[which] * (whole / w) * seesLamp(S->lamps[instant * S->nlamps + which], r, rng.two(), slot, instant, moment);
        }
        Surface m = r;
        m.s.gloss = 1.0;
        way = directionFrom(m, 0.0, rng.two());
        const Answer a = answerOf(m, way);
        if (step >= set.steps || r.s.width >= set.least || !(a.density > 0.0)) {
            // The end: an even light stands for what this one mirrors; one of its lamps is asked.
            light += through * round * r.s.mirrored;
            float whole = 0.0;
            [loop] for (uint k = 0; k < n; ++k) whole += luminance(g.mirrored[k]);
            float u = rng.one() * whole;
            uint which = 0u;
            [loop] for (; which < n - 1u; ++which) { u -= luminance(g.mirrored[which]); if (u < 0.0) break; }
            const float w = luminance(g.mirrored[which]);
            const Lamp l = S->lamps[instant * S->nlamps + which];
            if (w > 0.0) light += through * g.mirrored[which] * (whole / w) * seesLamp(l, r, nearestOf(l, r.at, way), slot, instant, moment);
            return light;
        }
        q = r;
        // The share that this way has beside the others' mean.
        const float3 turn = without(a.mirrored / a.density, q.s.mirrored);
        [loop] for (uint k = 0; k < n; ++k) g.mirrored[k] /= max(turn, 1e-3);
        through *= turn;
    }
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
        Rng rng = rngOf(t.xy, p.seed + k, (set.still != 0u ? 0u : p.frame) ^ 0x11c1b3c6u);
        const float4 u = numbers(t.xy, k, 0x55u);
        Surface q = mid;
        const Eye e = eyeOf(c, float2(t.xy) + u.zw, float2(0.0));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
        if (h.body == v.body) { const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size); if (dot(r.n, mid.n) > 0.7) q = r; }
        q.s.gloss = 1.0;
        const float3 way = directionFrom(q, 0.0, u.xy);
        const Answer a = answerOf(q, way);
        Sent s = {};
        s.density = a.density > 0.0 ? a.density : -1.0, s.way = toOctahedral(way), s.far = 1e30;
        if (a.density > 0.0 && q.clear <= 0.0) { 
            float3 l;
            if (set.gloss != nullptr && set.gloss.arrives != 0u && as_wide >= set.gloss.least) l = 0.0, s.far = closest(S, p.slot, instant, p.moment, leaving(q, q.g), dot(way, q.g) > 0.0 ? way : normalize(way - q.g * (dot(way, q.g) - 1e-4)), 0.0, 1e30, false, rng).t;
            else if (set.gloss != nullptr) l = broughtKept(cells, q, way, foot, 2.0 * as_wide, p.slot, instant, p.moment, rng, s.far) * c.exposure;
            else if (set.aims == 2u) { const Brought b = bringFrom(cells, leaving(q, q.g), q.g, way, p.slot, instant, p.moment, rng, q.s.width); l = b.light * c.exposure, s.far = b.reach; }
            else l = broughtAlong(cells, q, way, p.slot, instant, p.moment, rng, s.far) * c.exposure;
             if (set.bound > 0.0) l *= min(1.0, set.bound / max(max(l.r, max(l.g, l.b)), 1e-9)); s.light = H3(all(l < 6e4) ? l : 0.0); }
        o[k] = s;
    }
}
// What a pixel's rays and those of the pixels about it say. a, b, c, h as csOneRays'; e: Light out, as csOneShine's; x: how far the pixels lie whose rays are used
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
        Rng rng = rngOf(t.xy, p.seed, (set.still != 0u ? 0u : p.frame) ^ 0x71c1b3c6u);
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
        float met[kLamps], arrives[kLamps];
        [loop] for (uint k = 0; k < n; ++k) met[k] = 0.0, arrives[k] = 0.0;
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
                    if (far < 1e29) { const float3 to = there + way * far - q.at; far = length(to), way = to / far; }
                    const Answer a = answerOf(q, way);
                    if (!(a.density > 0.0)) continue;
                    const float w = beside * min(a.density / s.density, 2.0);
                    if (w < 1e-3) continue;
                    const float3 share = a.mirrored / a.density * w;
                    whole += share, sum += share * float3(s.light), weights += w, squares += w * w;
                    const float b = luminance(float3(s.light));
                    light += b * w, lights += b * b * w;
                    [loop] for (uint m = 0; m < n; ++m) { Towards l; if (meetsLamp(S->lamps[instant * S->nlamps + m], q.at, way, l)) { const float x_ = luminance(share); met[m] += x_, arrives[m] += l.reach <= far * 1.001 ? x_ : 0.0; } }
                }
            }
        const float as_wide = widthFor(q, v, instant, footOf(c, own));
        if (set.gloss != nullptr && set.gloss.arrives != 0u && as_wide >= set.gloss.least) {
            const Glosses k_ = *set.gloss;
            const float size = arrivalSize(k_, as_wide, 1.0 / max(near, 1e-6));
            const uint bins = arrivalBins(k_, as_wide);
            Surface m = q;
            m.s.width = as_wide;
            sum = whole = 0.0, light = lights = weights = squares = 0.0;
            [loop] for (uint k = 0; k < k_.looks; ++k) {
                const float3 way = directionFrom(m, 0.0, evenly(alongZ(t.xy) * k_.looks + k, 0x3a1u));
                const Answer a = answerOf(m, way);
                float3 l, none;
                if (!(a.density > 0.0) || dot(way, q.g) <= 0.0 || !arriving(k_, q, v, size, bins, way, rng, p.y != 0u, l, none)) continue;
                const float3 share = a.mirrored / a.density;
                l *= c.exposure, whole += share, sum += share * l, weights += 1.0, squares += 1.0, light += luminance(l), lights += luminance(l) * luminance(l);
            }
        }
        float opens[kLamps];
        [loop] for (uint k = 0; k < n; ++k) opens[k] = met[k] > 0.0 ? arrives[k] / met[k] : -1.0;
        float3 lamps = 0.0, matte = 0.0;
        [loop] for (uint at = 0; at < set.places; ++at) {
            Surface r = q;
            if (set.places > 1u) {
                const Eye e = eyeOf(c, float2(t.xy) + evenly(alongZ(t.xy) * set.places + at, 0x2f1u), float2(0.0));
                const float size = length(e.way);
                const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
                if (h.body == v.body) { const Surface x = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size); if (dot(x.n, q.n) > 0.7) r = x; }
            }
            Gives g;
            lampsGive(r, r.s.width, instant, g);
            const float3 mid = reflect(-r.v, r.n);
            [loop] for (uint k = 0; k < n; ++k) {
                const Lamp l = S->lamps[instant * S->nlamps + k];
                // A lamp that no ray went to, beside the lobe: one ray to its point nearest to the lobe's middle, if it is worth one.
                if (luminance(g.mirrored[k]) > 1e-3 * g.whole) {
                    if (opens[k] < 0.0) opens[k] = seesLamp(l, r, nearestOf(l, r.at, mid), p.slot, instant, p.moment);
                    lamps += without(g.mirrored[k], r.s.mirrored) * opens[k];
                }
                if (any(g.matte[k] > 1e-3 * g.whole)) matte += without(g.matte[k], r.s.matte) * seesLamp(l, r, evenly(alongZ(t.xy) * set.places + at, pcg(k)), p.slot, instant, p.moment);
            }
        }
        lamps /= float(set.places), matte /= float(set.places);
        const float3 mirrored = lamps * c.exposure + sum / max(whole, 1e-9);
        o.matte = H3(min(matte * c.exposure, 6e4)), o.mirrored = H3(min(mirrored, 6e4)), o.near = H(min(near, 6e4));
        const float worth = max(weights * weights / max(squares, 1e-9), 1.0), mean = light / max(weights, 1e-9);
        o.n = H(max(worth, 1e-3)), o.mirroreds = H(min(sqrt(max(lights / max(weights, 1e-9) - mean * mean, 0.0) / worth + mean * mean / (worth * worth) * 0.25), 6e4));
    }
    ((Light*)p.e)[i] = o;
}

// ---- the view -------------------------------------------------------------------------------------------------------------------
float discOf(Camera c, float z) { return one_().unit * 0.5 * c.aperture * (1.0 / z - 1.0 / max(c.focus, c.near)); }
static const float kAway = 1e6;
// a: float4 a pixel out: the nearest and the farthest disc of 64 places, where the near part ends, the gap there. h: One
[shader("compute")]
[numthreads(8, 8, 1)]
void csStands(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint instant = instantOf(p.frame);
    const Camera cam = S->cameras[instant];
    Rng rng = rngOf(t.xy, 0u, 0u);
    float c[64];
    [loop] for (uint k = 0; k < 64u; ++k) {
        const Eye e = eyeOf(cam, float2(t.xy) + (float2(k % 8u, k / 8u) + 0.5) / 8.0, float2(0.0));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, cam.near * size, 1e30, true, rng);
        const float x = discOf(cam, h.any() ? h.t / size : kAway);
        uint j = k;
        [loop] for (; j > 0u && c[j - 1u] < x; --j) c[j] = c[j - 1u];
        c[j] = x;
    }
    float gap = 0.0, cut = -1e9;
    [loop] for (uint k = 1; k < 64u; ++k) if (c[k - 1u] - c[k] > gap) gap = c[k - 1u] - c[k], cut = (c[k - 1u] + c[k]) * 0.5;
    if (gap < 0.35 * S->height / 1080.0) cut = -1e9;
    ((float4*)p.a)[pixelOf(t.xy)] = float4(c[0], c[63], cut, gap);
}
struct Part { float4 near, far, discs, mirror, paint; };  // paint: the near part's colours, for a denoiser
// A place's light, exposed, and the mirrored part of it.
float3 lightThere(Hit h, Eye e, float size, uint instant, uint k, uint2 px, inout Rng rng, bool shown, out float3 mirror, out float3 paint) {
    const Camera c = S->cameras[instant];
    mirror = 0.0, paint = 0.0;
    if (!h.any()) return S->skies[instant].background.rgb;
    const Surface q = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
    paint = q.clear > 0.0 ? 1.0 : saturate(q.s.matte + q.s.mirrored);
    if (q.unlit) return q.base;
#ifdef EXACT
    const Parts o = pathFrom(q, p.slot, instant, p.moment, S->bounces, rng);
    if (q.clear <= 0.0) mirror = (o.lampMirrored + o.roundMirrored) * c.exposure;
    const float3 l = (q.emitted + o.lampMatte + o.lampMirrored + o.roundMatte + o.roundMirrored) * c.exposure;
    if (!all(l < 1e9)) { mirror = 0.0; return 0.0; }
    return l;
#else
    const Cells cells = *(Cells*)p.d;
    if (q.clear > 0.0) {  // no one's form yet: whole paths
        float3 sum = 0.0;
        [loop] for (uint j = 0; j < 16u; ++j) {
            const Parts o = pathFrom(q, p.slot, instant, p.moment, S->bounces, rng);
            const float3 l = (q.emitted + o.lampMatte + o.lampMirrored + o.roundMatte + o.roundMirrored) * c.exposure;
            if (all(l < 1e9)) sum += l;
        }
        return sum / 16.0;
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
    const bool mine = shown && lit_.geo[own].body == h.body && dot(octahedral(lit_.geo[own].normal), q.n) > 0.7;
    const Taken s = takenFrom(lit_, v, uint2(~0u), about, 2.0);
    float3 matte, mirrored;
    if (mine) matte = float3(lit_.light[own].matte), mirrored = float3(lit_.light[own].mirrored);
    else if (shown && s.sum > 0.0) matte = s.matte / s.sum, mirrored = s.mirrored / s.sum;
    else {
        float reach;
        const Lamped l = lampsAt(q, q.s.width, p.slot, instant, p.moment, 4u, one_().middle != 0u, rng);
        matte = without(l.matte, q.s.matte) * c.exposure, mirrored = (without(l.mirrored, q.s.mirrored) + alongLobe(cells, q, evenly(alongZ(px) * 64u + k, 0x91u), p.slot, instant, p.moment, rng, reach)) * c.exposure;
    }
    mirror = mirrored * q.s.mirrored;
    return q.emitted * c.exposure + (matte + round) * q.s.matte + mirror;
#endif
}
// a: csStands'; b: Part, added to; n rays a pixel. c: Frame[2]: the light from all round, csOneShine's; d: Cells; h: One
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
        const Eye e = eyeOf(cam, float2(t.xy) + evenly(at, pcg(i)), float2(0.0));
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, cam.near * size, 1e30, true, rng);
        const float c = discOf(cam, h.any() ? h.t / size : kAway);
        float3 mirror, paint, none;
        const float3 l = lightThere(h, e, size, instant, at, t.xy, rng, true, mirror, paint);
        if (c > cut) o.near += float4(l, 1.0), o.mirror += float4(mirror, 1.0), o.paint += float4(paint, 1.0), o.discs.xy += float2(c, 1.0);
        else o.far += float4(l, 1.0), o.discs.zw += float2(c, 1.0);
        if (cut < -1e8 && h.any() && (at & 3u) == 0u) {
            float from = h.t;
            Hit b = h;
            bool found_ = false;
            [loop] for (uint j = 0; j < 24u; ++j) {
                b = closest(S, p.slot, instant, p.moment, e.from, e.way / size, from * 1.00001 + 1e-5, 1e30, false, rng);
                if (!b.any()) break;
                from = b.t;
                const Surface x = surfaceOf(S, instant, b.body, b.prim, b.bary, -e.way / size);
                if (c - discOf(cam, from / size) > S->height / 1080.0 && !x.within) { found_ = true; break; }
            }
            o.far += float4(found_ ? lightThere(b, e, size, instant, at, t.xy, rng, false, none, none) : S->skies[instant].background.rgb, 1.0), o.discs.zw += float2(discOf(cam, found_ ? from / size : kAway), 1.0);
        }
    }
    Part* to = (Part*)p.b + i;
    to.near += o.near, to.far += o.far, to.discs += o.discs, to.mirror += o.mirror, to.paint += o.paint;
}
// a: csStands'; b: Part; e: float4 out, eight pictures one after another: near, far, discs, mirror, shift, own, under, paint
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
}
// Where what is mirrored stands: see the lens study's csShift.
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

// ---- the picture that the one view can give: true rays through the pixel, the lens and the shutter, whose light is read from the view. a: float4[2 a pixel], as csTruth's;
// b: Vis; e: csRest's; x: 1: what is mirrored stays on what mirrors it, 2: whole paths for what the view doesn't show, things and what they mirror; y: 1: no lens or shutter; z: 1: only the shutter's middle; f: uint[2], added to: samples, those that the view doesn't show, and those whose mirrored light it doesn't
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
        float whole = 0.0, on_near = 0.0, far = 0.0;
        float4 D = 0.0;
        if (q.z > 0.0) [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
            const int2 xy = low + int2(int(s & 1u), int(s >> 1));
            if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
            const uint j = pixelOf(uint2(xy));
            const float w = ((s & 1u) != 0u ? part.x : 1.0 - part.x) * ((s >> 1) != 0u ? part.y : 1.0 - part.y) + 1e-4;
            const float4 near = view[j], discs = view[2u * plane + j], own = view[5u * plane + j];
            // Along a slanted surface a pixel's disc changes; what another thing's lies nearer than that is taken for this one.
            if (uint(own.x) == h.body + 1u && near.w > 0.0 && abs(discs.x - disc_) < slack * 4.0) { light += (near.rgb - (stuck ? 0.0 : view[3u * plane + j].rgb)) / near.w * w, far += discs.z * w, D += view[4u * plane + j] * w, whole += w, on_near += w; }
            else if (abs(discs.y - disc_) < slack && uint(own.x) != h.body + 1u) light += view[plane + j].rgb * w, whole += w;
        }
        if (whole <= 0.0) {
            ++missed;
            if ((p.x & 2u) == 0u) continue;
            const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
            const Parts o = pathFrom(at, p.slot, instant, moment, S->bounces, rng);
            const float3 l = (at.emitted + o.lampMatte + o.lampMirrored + o.roundMatte + o.roundMirrored) * c.exposure;
            if (all(l < 1e9)) sum[0] += float4(l, 1.0), sum[1].w += 1.0;
            continue;
        }
        light /= whole;
        if (on_near > 0.0 && !stuck) {
            D /= on_near, far /= on_near;
            // What is mirrored stood at Y = X + far r in the middle of the shutter, seen from the middle of the lens. For this point of the lens and this moment, with the
            // thing where it is then, it stands elsewhere; the view shows it at another place of the surface, and D says where, as if the eye had moved over the lens.
            const Place then = placeAt(v, instant);
            const float side = dot(there.n, eye.origin - there.at) < 0.0 ? -1.0 : 1.0;
            const float3 n0 = there.n * side, n1 = then.n * side, d0 = normalize(there.at - eye.origin), r0 = reflect(d0, n0), r1 = reflect(e.way / size, n1);
            const float dist = length(there.at - eye.origin);
            const Basis f = basisOf(r0);
            const float2 moved = f.into((then.at - there.at) / far + r1 - r0).xy;
            const float2 b0 = f.into(reflect(-normalize(eye.across) * radius / dist, n0)).xy, b1 = f.into(reflect(-normalize(eye.down) * radius / dist, n0)).xy;
            const float det = b0.x * b1.y - b1.x * b0.y;
            float2 of = abs(det) > 1e-3 * dot(b0, b0) ? float2(b1.y * moved.x - b1.x * moved.y, b0.x * moved.y - b0.y * moved.x) / det : float2(0.0);
            // A lobe wider than that sees the same: what it mirrors stays with the surface.
            const float width = widthOf(h.body, mid);
            of *= smoothstep(0.25, 1.0, length(moved) / (2.0 * width));
            float3 mirror = 0.0;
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
                }
                if (got > 0.0) break;
            }
            if (turn >= 2u) ++outside;
            if (got > 0.0) light += mirror / got * (on_near / whole);
            else {
                const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
                const Parts o = pathFrom(at, p.slot, instant, moment, S->bounces, rng);
                const float3 l = (o.lampMirrored + o.roundMirrored) * c.exposure;
                if (at.clear <= 0.0 && all(l < 1e9)) light += l * (on_near / whole);
            }
        }
        if (all(light == light)) sum[0] += float4(light, 1.0);
        sum[1].w += 1.0;
    }
    InterlockedAdd(((uint*)p.f)[0], p.n), InterlockedAdd(((uint*)p.f)[1], missed), InterlockedAdd(((uint*)p.f)[2], outside);
}
