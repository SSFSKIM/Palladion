// The kernels of pld-film-light (light.cpp).
#include "scene.slang"
#ifndef KIND
#define KIND 0
#endif

struct Vis { uint body, prim; float2 bary; };             // what the middle of a pixel sees at the frame's own instant
struct Push {
    Scene* s;
    void* a; void* b; void* c; void* d; void* e; void* f; void* g; void* h;  // what the kernel says
    uint slot, frame, moment, seed;   // moment: ~0 for one by chance for each path
    uint n, x, y, z;
};
[[vk::push_constant]] ConstantBuffer<Push> p;
#define S p.s

uint pixelOf(uint2 xy) { return xy.y * S->width + xy.x; }
// A pixel's area is averaged after the look, the lens and the shutter before it: a pixel's sums are kept for places() x places() parts of it.
uint places() { return max(S->choices >> 8, 1u); }
uint sumOf(uint i, float2 within) { const uint n = places(); const uint2 q = min(uint2(within * float(n)), n - 1u); return 2u * (i * n * n + q.y * n + q.x); }

struct Eye { float3 from, way; };
Eye eyeOf(Camera c, float2 px, float2 lens) {
    const float2 q = px / float2(S->width, S->height) - 0.5;
    const float3 aside = c.across * q.x + c.down * q.y;
    Eye o;
    if (c.perspective == 0.0) { o.from = c.origin + aside, o.way = c.ahead; return o; }
    o.from = c.origin, o.way = c.ahead + aside;
    if (c.aperture > 0.0) {
        const float3 sharp = o.from + o.way * max(c.focus, c.near);
        const float2 d = disc(lens) * (0.5 * c.aperture);
        o.from += normalize(c.across) * d.x + normalize(c.down) * d.y;
        o.way = (sharp - o.from) / max(c.focus, c.near);
    }
    return o;
}

#ifdef COUNT
void counted(uint which) { InterlockedAdd(((uint*)p.h)[which], 1u); }
#else
void counted(uint which) {}
#endif

static const uint kLamps = 32u;            // at most

// ---- a path from a surface --------------------------------------------------------------------------------------------------
struct Parts {
    float3 lampMatte, lampMirrored;      // from the lamps straight
    float3 roundMatte, roundMirrored;    // from the sky and from what other surfaces send back
    float reach;                         // how far off the first thing lies that the path met
};
// Of a thing that only mirrors, and narrowly, no lamp is asked: the ray that goes the way it mirrors finds them better, and then counts them whole. `always`: where no such ray goes out.
bool asksLamps(Surface at) { return at.s.width >= 0.025 || luminance(at.s.matte) > 1e-3; }
// One lamp's light by one ray; `weight`: its share beside a scattered ray that could meet the lamp too, by the density of `how`.
float3 lampRay(Surface at, uint slot, uint instant, uint moment, float3 chance_, out Answer how, out float weight, bool always = false) {
    weight = 0.0;
    how = {};
    if (!always && !asksLamps(at)) return 0.0;
    Lamp* lamps = S->lamps + instant * S->nlamps;
    if (S->nlamps == 0u) return 0.0;
    float sum = 0.0, wants[kLamps];
    const uint n = min(S->nlamps, kLamps);
    uint k = 0u;
    if (n > 1u) {
        [loop] for (uint i = 0; i < n; ++i) { wants[i] = promise(lamps[i], at); sum += wants[i]; }
        float u = chance_.x * sum;
        [loop] for (; k < n - 1u; ++k) { u -= wants[k]; if (u < 0.0) break; }
    } else wants[0] = sum = 1.0;
    const float chance = wants[k] / sum;
    const Towards t = towardsLamp(lamps[k], at.at, chance_.yz);
    if (all(t.light == 0.0) || chance <= 0.0) return 0.0;
    how = answerOf(at, t.way);
    if (how.density <= 0.0) return 0.0;
    const float density = chance * t.density;
    weight = density / (density + how.density);
    const float gl = dot(t.way, at.g);
    const float3 way = gl > 0.0 ? t.way : normalize(t.way - at.g * (gl - 1e-4));
    counted(1);
    const float left = open(S, slot, instant, moment, leaving(at, at.g), way, t.reach * 0.9999);
    return t.light * (left / density);
}
// `alone`: no scattered ray goes out beside this one.
float3 fromLamps(Surface at, uint slot, uint instant, uint moment, inout Rng rng, out Answer how, bool alone = false) {
    float weight;
    const float which = rng.one();
    const float3 l = lampRay(at, slot, instant, moment, float3(which, rng.two()), how, weight, alone);
    return alone ? l : l * weight;
}
float chanceOf(uint k, Surface at, uint instant) {
    if (!asksLamps(at)) return 0.0;
    const uint n = min(S->nlamps, kLamps);
    if (n == 1u) return 1.0;
    Lamp* lamps = S->lamps + instant * S->nlamps;
    float sum = 0.0, own = 0.0;
    [loop] for (uint i = 0; i < n; ++i) { const float w = promise(lamps[i], at); sum += w; if (i == k) own = w; }
    return own / sum;
}
Parts pathFrom(Surface at, uint slot, uint instant, uint moment, uint most, inout Rng rng) {
    Parts o = {};
    const Sky sky = S->skies[instant];
    float3 firstMatte = 1.0, firstMirrored = 1.0, through = 1.0;
    [loop] for (uint b = 0;; ++b) {
        if (at.clear > 0.0) {
            const float2 u = rng.two();
            const Onward o_ = onward(at, u, rng.one());
            const float3 absorbs = o_.inside ? at.absorbs : 0.0;
            if (b == 0u) firstMatte = 0.0, firstMirrored = 1.0;
            through *= o_.through;
            if (b >= 8u) { if (rng.one() >= 0.8) break; through /= 0.8; }
            const Hit h = closest(S, slot, instant, moment, leaving(at, o_.way), o_.way, 0.0, 1e30, false, rng);
            if (h.any()) through *= exp(-absorbs * h.t);
            if (!o_.inside) [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
                Towards t;
                if (meetsLamp(S->lamps[instant * S->nlamps + k], at.at, o_.way, t) && t.reach <= h.t) o.roundMirrored += firstMirrored * through * t.light, o.roundMatte += firstMatte * through * t.light;
            }
            if (b == 0u) o.reach = h.t;
            if (!h.any()) {
                if ((S->choices & kSkyLight) != 0u) { const float3 c = through * skyFrom(sky, o_.way); o.roundMatte += firstMatte * c, o.roundMirrored += firstMirrored * c; }
                break;
            }
            if (b + 1u >= most) break;
            at = surfaceOf(S, instant, h.body, h.prim, h.bary, -o_.way);
            const float3 e = through * at.emitted;
            o.roundMatte += firstMatte * e, o.roundMirrored += firstMirrored * e;
            continue;
        }
        Answer how;
        const float3 light = fromLamps(at, slot, instant, moment, rng, how);
        if (b == 0u) o.lampMatte += light * how.matte, o.lampMirrored += light * how.mirrored;
        else { const float3 c = through * light * how.all(); o.roundMatte += firstMatte * c, o.roundMirrored += firstMirrored * c; }
        const float which = rng.one();
        const float3 way = directionFrom(at, which, rng.two());
        const Answer a = answerOf(at, way);
        if (!(a.density > 0.0)) break;
        if (b == 0u) firstMatte = a.matte / a.density, firstMirrored = a.mirrored / a.density;
        else {
            through *= a.all() / a.density;
            if (b >= 2u) {
                const float stay = min(max(through.r, max(through.g, through.b)), 0.95);
                if (rng.one() >= stay) break;
                through /= stay;
            }
        }
        const float gl = dot(way, at.g);
        const float3 bent = gl > 0.0 ? way : normalize(way - at.g * (gl - 1e-4));
        counted(0);
        const Hit h = closest(S, slot, instant, moment, leaving(at, at.g), bent, 0.0, 1e30, false, rng);
        [loop] for (uint k = 0; k < min(S->nlamps, kLamps); ++k) {
            Towards t;
            if (!meetsLamp(S->lamps[instant * S->nlamps + k], at.at, way, t) || t.reach > h.t) continue;
            const float other = chanceOf(k, at, instant) * t.density;
            const float3 c = t.light * (a.density / (a.density + other));
            if (b == 0u) o.lampMatte += firstMatte * c, o.lampMirrored += firstMirrored * c;
            else o.roundMatte += firstMatte * through * c, o.roundMirrored += firstMirrored * through * c;
        }
        if (b == 0u) o.reach = h.t;
        if (!h.any()) {
            if ((S->choices & kSkyLight) != 0u) { const float3 c = through * skyFrom(sky, way); o.roundMatte += firstMatte * c, o.roundMirrored += firstMirrored * c; }
            break;
        }
        if ((S->choices & kIndirect) == 0u || b + 1u >= most) break;
        at = surfaceOf(S, instant, h.body, h.prim, h.bary, -bent);
        const float3 e = through * at.emitted;
        o.roundMatte += firstMatte * e, o.roundMirrored += firstMirrored * e;
    }
    return o;
}

// ---- the converged picture: a: float4[2 a pixel], (S, W) and (O, paths) sums; n paths a pixel in this dispatch; x: 1: only the
// pixel's middle; y: 1: no lens ---------------------------------------------------------------------------------------------------
[shader("compute")]
[numthreads(8, 8, 1)]
void csTruth(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(t.xy, p.seed + k, p.frame);
        const uint moment = p.moment == ~0u ? min(uint(rng.one() * float(S->moments)), S->moments - 1u) : p.moment;
        const uint instant = p.frame * S->moments + moment;
        const Camera c = S->cameras[instant];
        const float2 within = p.x != 0u ? float2(0.5) : rng.two();
        float4* sum = (float4*)p.a + sumOf(pixelOf(t.xy), within);
        const Eye e = eyeOf(c, float2(t.xy) + within, p.y != 0u ? float2(0.0) : rng.two());
        const float size = length(e.way);
        counted(2);
        const Hit h = closest(S, p.slot, instant, moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
        if (!h.any()) { sum[1] += float4(S->skies[instant].background.rgb, 1.0); continue; }
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
        if (at.unlit) { sum[1] += float4(at.base, 1.0); continue; }
        const Parts q = pathFrom(at, p.slot, instant, moment, S->bounces, rng);
        const float3 whole = (at.emitted + q.lampMatte + q.lampMirrored + q.roundMatte + q.roundMirrored) * c.exposure;
        if (all(whole == whole)) sum[0] += float4(whole, 1.0);
        sum[1].w += 1.0;
    }
}

// ---- the look ---------------------------------------------------------------------------------------------------------------
float3 agxFilm(float3 c) {
    static const float3x3 to2020 = { 0.627403895934699, 0.3292830383778838, 0.043313065687417183, 0.069097289358232, 0.9195403950754588, 0.011362315566309173, 0.016391438875150224, 0.08801330787722578, 0.8955952532476239 };
    static const float3x3 inset = { 0.856627153315983, 0.0951212405381588, 0.0482516061458583, 0.137318972929847, 0.761241990602591, 0.101439036467562, 0.11189821299995, 0.0767994186031903, 0.811302368396859 };
    static const float3x3 saturation = { 1.141732, -0.128736, -0.012996, -0.038268, 1.051264, -0.012996, -0.038268, -0.128736, 1.167004 };
    static const float3x3 outset = { 1.1271005818144368, -0.11060664309660323, -0.016493938717834573, -0.1413297634984383, 1.157823702216272, -0.016493938717834257, -0.14132976349843826, -0.11060664309660294, 1.2519364065950405 };
    static const float3x3 to709 = { 1.660491002108435, -0.5876411387885496, -0.07284986331988487, -0.12455047452159075, 1.1328998971259603, -0.008349422604369515, -0.018150763354905303, -0.10057889800800739, 1.118729661362913 };
    c = mul(inset, max(mul(to2020, c), 0.0));
    c = saturate((log2(max(c, 1e-10)) + 12.969008) / 16.499999);
    const float3 x = c * 4095.0;
    float3 y;
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) { const uint i = min(uint(x[k]), 4094u); y[k] = lerp(S->look[i], S->look[i + 1u], x[k] - float(i)); }
    c = max(mul(outset, mul(saturation, y)), 0.0);
    return mul(to709, pow(c, 2.2));
}
float3 encoded(float3 c) { c = saturate(c); return select(c <= 0.0031308, 12.92 * c, 1.055 * pow(c, 1.0 / 2.4) - 0.055); }
// a: the sums of csTruth; b: float3 a pixel, encoded values that are not rounded
[shader("compute")]
[numthreads(64, 1, 1)]
void csShow(uint3 t : SV_DispatchThreadID) {
    if (t.x >= S->width * S->height) return;
    const uint parts = places() * places();
    float3 o = 0.0;
    float weight = 0.0;
    [loop] for (uint k = 0; k < parts; ++k) {
        float4* sum = (float4*)p.a + 2u * (t.x * parts + k);
        if (sum[1].w <= 0.0) continue;
        o += sum[1].rgb / sum[1].w + sum[0].w / sum[1].w * agxFilm(sum[0].rgb / max(sum[0].w, 1.0)), weight += 1.0;
    }
    ((float3*)p.b)[t.x] = encoded(o / max(weight, 1.0));
}

// ---- what a pixel's middle sees: a: Vis --------------------------------------------------------------------------------------
[shader("compute")]
[numthreads(8, 8, 1)]
void csSee(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint instant = p.frame * S->moments + p.moment;
    const Camera c = S->cameras[instant];
    const Eye e = eyeOf(c, float2(t.xy) + 0.5, float2(0.0));
    const float size = length(e.way);
    Rng rng = rngOf(t.xy, p.seed, p.frame);
    const Hit h = closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
    Vis v;
    v.body = h.body, v.prim = h.prim, v.bary = h.bary;
    ((Vis*)p.a)[pixelOf(t.xy)] = v;
}
float3 toEye(Camera c, float3 at) { return c.perspective != 0.0 ? normalize(c.origin - at) : -normalize(c.ahead); }

// ---- how many rays a second: a: Vis; b: a sum that keeps the work alive; x: which kind; n: so many a pixel -----------------------
[shader("compute")]
[numthreads(8, 8, 1)]
void csRays(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint at = pixelOf(t.xy), instant = p.frame * S->moments + p.moment;
    const Vis v = ((Vis*)p.a)[at];
    float4 sum = 0.0;
    if (v.body != ~0u) {
        const Camera c = S->cameras[instant];
        Surface q = surfaceOf(S, instant, v.body, v.prim, v.bary, float3(0.0, 0.0, 1.0));
        q = surfaceOf(S, instant, v.body, v.prim, v.bary, toEye(c, q.at));
        [loop] for (uint k = 0; k < p.n; ++k) {
            Rng rng = rngOf(t.xy, p.seed + k, 77u);
#if KIND == 0  // the eye's
            const Eye e = eyeOf(c, float2(t.xy) + rng.two(), float2(0.0));
            const float size = length(e.way);
            sum.x += closest(S, p.slot, instant, p.moment, e.from, e.way / size, c.near * size, 1e30, true, rng).t;
#elif KIND == 1  // a lamp's, whether anything is in the way
            const Towards w = towardsLamp(S->lamps[instant * S->nlamps + p.x], q.at, rng.two());
            if (dot(w.way, q.g) > 0.0) sum.x += open(S, p.slot, instant, p.moment, leaving(q, q.g), w.way, w.reach * 0.9999);
#elif KIND == 2  // scattered, the nearest thing
            const float2 d = disc(rng.two());
            sum.x += closest(S, p.slot, instant, p.moment, leaving(q, q.g), basisOf(q.g).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0)))), 0.0, 1e30, false, rng).t;
#elif KIND == 3  // the same with the surface met, all of it
            const float2 d = disc(rng.two());
            const float3 way = basisOf(q.g).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
            const Hit h = closest(S, p.slot, instant, p.moment, leaving(q, q.g), way, 0.0, 1e30, false, rng);
            if (h.any()) { const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, -way); sum.xyz += r.at + r.n + r.s.matte + r.s.mirrored * r.s.gloss; }
#else  // the first bounce, then the lamp from there
            const float2 d = disc(rng.two());
            const float3 way = basisOf(q.g).outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0))));
            const Hit h = closest(S, p.slot, instant, p.moment, leaving(q, q.g), way, 0.0, 1e30, false, rng);
            if (h.any()) { const Surface r = surfaceOf(S, instant, h.body, h.prim, h.bary, -way); Answer how; const float3 l = fromLamps(r, p.slot, instant, p.moment, rng, how); sum.xyz += l * how.all(); }
#endif
        }
    }
    ((float4*)p.b)[at] = sum;
}
