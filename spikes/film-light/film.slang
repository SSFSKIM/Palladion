// The kernels of a film whose frames share their light: what a pixel sees, its paths, the window of neighbouring frames, the
// filter over the picture, and the picture put together. (light.cpp's `film`.)
#include "light.slang"

typedef float16_t H; typedef vector<float16_t, 3> H3;
struct Geo { float z; uint normal, body; };        // depth along the camera's axis; the shading normal in the scene; ~0: nothing
struct Light {                                     // means, pre-exposed, the surface's own colour taken out
    H3 matte; H mattes;                            // and the standard error of the mean's luminance
    H3 mirrored; H mirroreds;
    H n, near;                                     // paths it is worth; the mean of 1 / the distance to what they met first
    H moves, pair;                                 // by how much what is mirrored shifts in a frame, as an angle; of a change: the later view's weight in it (light of unlike pairs is not to be mixed)
};
struct Sum { float3 lamps, matte, mirrored; float mattes, mirroreds, near, n; };  // of paths; mattes, mirroreds: of the luminance's square
struct Frame { Vis* vis; Geo* geo; Light* light; uint frame, width, height; float share; uint slot; float mix; float4* cells; };  // cells: the cells' light at its time, if that is kept

float3 eyeRayOf(Camera c, float2 part) { return c.ahead + c.across * (part.x - 0.5) + c.down * (part.y - 0.5); }
float3 eyeRay(Camera c, float2 px) { return eyeRayOf(c, px / float2(S->width, S->height)); }
float3 whereOf(Camera c, float2 px, float z) { return c.origin + eyeRay(c, px) * z; }
float3 pixelAndDepth(Camera c, float3 at) {
    const float3 d = at - c.origin;
    const float z = dot(d, c.ahead) / dot(c.ahead, c.ahead);
    return float3((float2(dot(d, c.across) / dot(c.across, c.across), dot(d, c.down) / dot(c.down, c.down)) / z + 0.5) * float2(S->width, S->height), z);
}
uint instantOf(uint frame) { return frame * S->moments + p.moment; }
Surface seenAt(Vis v, uint instant) {
    const Camera c = S->cameras[instant];
    Surface q = surfaceOf(S, instant, v.body, v.prim, v.bary, float3(0.0, 0.0, 1.0));
    return surfaceOf(S, instant, v.body, v.prim, v.bary, toEye(c, q.at));
}
// Where the same place of the same thing is, at another instant.
struct Place { float3 at, n; };
Place placeAt(Vis v, uint instant) {
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + v.body]];
    const Pose m = S->poses[instant * S->nbodies + v.body];
    uint* i = S->indices + sh.firstIndex + 3u * v.prim;
    const Vertex a = S->vertices[sh.firstVertex + i[0]], b = S->vertices[sh.firstVertex + i[1]], c = S->vertices[sh.firstVertex + i[2]];
    const float3 w = float3(1.0 - v.bary.x - v.bary.y, v.bary);
    Place o;
    o.at = placed(m, a.p * w.x + b.p * w.y + c.p * w.z);
    o.n = normalize(turned(m, octahedral(a.normal) * w.x + octahedral(b.normal) * w.y + octahedral(c.normal) * w.z));
    return o;
}

// a: Vis; b: Geo out
[shader("compute")]
[numthreads(8, 8, 1)]
void csGeo(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    Geo g;
    g.z = 1e30, g.normal = 0u, g.body = ~0u;
    if (v.body != ~0u && (S->bodies[v.body].flags & 4u) == 0u) {
        const Surface q = seenAt(v, instant);
        const Camera c = S->cameras[instant];
        g.z = dot(q.at - c.origin, c.ahead) / dot(c.ahead, c.ahead), g.normal = toOctahedral(q.n), g.body = v.body;
    }
    ((Geo*)p.b)[i] = g;
}

float3 without(float3 c, float3 colour) { return c / max(colour, 1e-4); }
// a: Vis; b: Sum, added to; n paths a pixel. LISTED: c: the pixels (uint), x of them
[shader("compute")]
#ifdef LISTED
[numthreads(64, 1, 1)]
#else
[numthreads(8, 8, 1)]
#endif
void csLight(uint3 t : SV_DispatchThreadID) {
#ifdef LISTED
    const uint at = t.x + t.y * 4096u * 64u, threads = p.y >> 8;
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
    const Surface q = seenAt(v, instant);
    const float exposure = S->cameras[instant].exposure;
    Sum s = {};
    [loop] for (uint k = 0; k < p.n; ++k) {
        Rng rng = rngOf(px, from_ + k, p.frame);
        const Parts o = pathFrom(q, p.slot, instant, p.moment, S->bounces, rng);
        if (!all(o.roundMatte + o.roundMirrored + o.lampMatte + o.lampMirrored < 1e9)) continue;
        const float3 a = without(o.roundMatte, q.s.matte) * exposure, b = without(o.roundMirrored, q.s.mirrored) * exposure;
        const float la = luminance(a), lb = luminance(b);
        s.matte += a, s.mirrored += b, s.mattes += la * la, s.mirroreds += lb * lb, s.lamps += (o.lampMatte + o.lampMirrored) * exposure;
        s.near += 1.0 / max(o.reach, 1e-3), s.n += 1.0;
    }
#ifdef LISTED
    Sum* o = (Sum*)p.b + at;
#else
    Sum* o = (Sum*)p.b + i;
#endif
    o.lamps += s.lamps, o.matte += s.matte, o.mirrored += s.mirrored, o.mattes += s.mattes, o.mirroreds += s.mirroreds, o.near += s.near, o.n += s.n;
}
float errorOf(float sum, float squares, float n) { return n > 1.0 ? sqrt(max(squares / n - (sum / n) * (sum / n), 0.0) / (n - 1.0)) : abs(sum); }
// a: Sum; b: Light out. LISTED here and below: only the pixels of the list c (uint), x of them; their Sum lie in the list's order, y of them for each
[shader("compute")]
[numthreads(64, 1, 1)]
void csMean(uint3 t : SV_DispatchThreadID) {
    const uint at = t.x + t.y * 4096u * 64u;
#ifdef LISTED
    if (at >= p.x) return;
    const uint i = ((uint*)p.c)[at];
#else
    const uint i = at;
    if (i >= S->width * S->height) return;
#endif
#ifdef LISTED
    Sum s = {};
    [loop] for (uint k = 0; k < p.y; ++k) {
        const Sum o = ((Sum*)p.a)[at * p.y + k];
        s.lamps += o.lamps, s.matte += o.matte, s.mirrored += o.mirrored, s.mattes += o.mattes, s.mirroreds += o.mirroreds, s.near += o.near, s.n += o.n;
    }
#else
    const Sum s = ((Sum*)p.a)[at];
#endif
    Light o = {};
    if (s.n > 0.0) {
        o.matte = H3(min(s.matte / s.n, 6e4)), o.mirrored = H3(min(s.mirrored / s.n, 6e4)), o.near = H(min(s.near / s.n, 6e4)), o.n = H(min(s.n, 6e4));
        o.mattes = H(min(errorOf(luminance(s.matte), s.mattes, s.n), 6e4)), o.mirroreds = H(min(errorOf(luminance(s.mirrored), s.mirroreds, s.n), 6e4));
    }
    ((Light*)p.b)[i] = o;
}
// The pixels whose light is worth fewer than y paths. a: Light or 0 (all); b: Geo; c: the list out; d: its length
[shader("compute")]
[numthreads(8, 8, 1)]
void csHoles(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
    if (((Geo*)p.b)[i].body == ~0u || (p.a != nullptr && float(((Light*)p.a)[i].n) >= float(p.y))) return;
    uint at;
    InterlockedAdd(((uint*)p.d)[0], 1u, at);
    ((uint*)p.c)[at] = i;
}
// d = a, Light, at the pixels of the list c, x of them
[shader("compute")]
[numthreads(64, 1, 1)]
void csPut(uint3 t : SV_DispatchThreadID) {
    const uint at = t.x + t.y * 4096u * 64u;
    if (at >= p.x) return;
    const uint i = ((uint*)p.c)[at];
    ((Light*)p.d)[i] = ((Light*)p.a)[i];
}

// ---- what a view holds of the place a pixel sees -----------------------------------------------------------------------------
struct Taken {                                     // sums, by weight
    float3 matte, mirrored;
    float2 errors;
    float near, moves, sum, squares;
    [mutating] void add(Taken o) { matte += o.matte, mirrored += o.mirrored, errors += o.errors, near += o.near, moves += o.moves, sum += o.sum, squares += o.squares; }
    Light mean() {
        Light o = {};
        if (!(sum > 0.0)) return o;
        // Each tap's paths stand for themselves, so what they are worth together is (sum of weights)^2 / sum of (weight^2 / paths).
        const float by = 1.0 / sum;
        const float2 e = sqrt(errors) * by;
        o.matte = H3(matte * by), o.mirrored = H3(mirrored * by), o.near = H(near * by), o.moves = H(moves * by), o.n = H(min(sum * sum / squares, 6e4)), o.mattes = H(e.x), o.mirroreds = H(e.y);
        return o;
    }
};
Taken takenFrom(Frame f, Vis v, uint2 px, bool turnedAbout, float slackPixels) {
    Taken o = {};
    const uint2 size = uint2(f.width, f.height);
    const uint instant = instantOf(f.frame);
    const Camera c = S->cameras[instant];
    const bool still = f.frame == p.frame && f.width == S->width && px.x != ~0u;  // px ~0: not what a pixel's middle sees
    float4 w = float4(1.0, 0.0, 0.0, 0.0);
    int2 low = int2(px);
    Place at = {};
    float3 q = 0.0;
    if (!still) {
        at = placeAt(v, instant);
        if (turnedAbout) at.n = -at.n;
        q = pixelAndDepth(c, at.at);
        if (!(q.z > 0.0)) return o;
        const float2 from = q.xy / float2(S->width, S->height) * float2(size) - 0.5, part = from - floor(from);
        low = int2(floor(from));
        w = float4((1.0 - part.x) * (1.0 - part.y), part.x * (1.0 - part.y), (1.0 - part.x) * part.y, part.x * part.y);
    }
    const float slack = slackPixels * length(c.down) / float(f.height);
    [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
        const int2 xy = low + int2(int(s & 1u), int(s >> 1));
        if (w[s] < 0.01 || any(xy < 0) || any(xy >= int2(size))) continue;
        const uint j = uint(xy.y) * f.width + uint(xy.x);
        const Light l = f.light[j];
        if (float(l.n) <= 0.0) continue;
        if (!still) {
            const Geo g = f.geo[j];
            const float3 there = c.origin + eyeRayOf(c, (float2(xy) + 0.5) / float2(size)) * g.z;
            if (g.body != v.body || dot(octahedral(g.normal), at.n) < 0.9 || abs(dot(there - at.at, at.n)) > slack * q.z) continue;
        }
        const float x = w[s] * f.share, by = x * float(l.n);
        o.matte += float3(l.matte) * by, o.mirrored += float3(l.mirrored) * by, o.near += float(l.near) * by, o.moves += float(l.moves) * by;
        o.errors += float2(l.mattes, l.mirroreds) * float2(l.mattes, l.mirroreds) * by * by, o.sum += by, o.squares += x * by;
    }
    return o;
}
// Of the views that hold the place, the last before this frame and the first after it, by nearness in time: light that changes is right between them.
struct Pair { Taken a, b; uint ka, kb; float wa, wb; uint gap; Taken all() { Taken o = a; o.matte = a.matte * wa, o.mirrored = a.mirrored * wa, o.errors = a.errors * wa * wa, o.near = a.near * wa, o.sum = a.sum * wa, o.squares = a.squares * wa * wa;
    o.matte += b.matte * wb, o.mirrored += b.mirrored * wb, o.errors += b.errors * wb * wb, o.near += b.near * wb, o.sum += b.sum * wb, o.squares += b.squares * wb * wb; return o; } };
Pair pairOf(Frame* frames, uint n, Vis v, uint2 px, bool about, float slack) {
    Pair o = {};
    o.ka = o.kb = ~0u;
    [loop] for (uint k = 0; k < n; ++k) {
        const uint at = frames[k].frame;
        const bool before = at <= p.frame, after = at >= p.frame;
        if (!(before && (o.ka == ~0u || at >= frames[o.ka].frame)) && !(after && (o.kb == ~0u || at <= frames[o.kb].frame))) continue;
        const Taken t = takenFrom(frames[k], v, px, about, slack);
        if (!(t.sum > 0.0)) continue;
        if (before && (o.ka == ~0u || at >= frames[o.ka].frame)) o.a = t, o.ka = k;
        if (after && (o.kb == ~0u || at <= frames[o.kb].frame)) o.b = t, o.kb = k;
    }
    if (o.ka != ~0u && o.kb != ~0u && o.ka != o.kb) {
        o.gap = frames[o.kb].frame - frames[o.ka].frame;
        o.wb = float(p.frame - frames[o.ka].frame) / float(o.gap), o.wa = 1.0 - o.wb;
    } else if (o.ka != ~0u) o.wa = 1.0, o.b = {}, o.kb = ~0u;
    else if (o.kb != ~0u) o.wb = 1.0;
    return o;
}
bool turnedAt(Vis v, Geo own) { return dot(placeAt(v, instantOf(p.frame)).n, octahedral(own.normal)) < 0.0; }

// ---- the window: the light of `n` views laid on what this frame sees. a: this frame's Vis; b: its Geo; c: Frame[n]; d: Light out;
// x: how near in pixels two places must lie to be one surface's, in 256ths; y: 1: of the views only the two about this frame (pairOf)
[shader("compute")]
[numthreads(8, 8, 1)]
void csWindow(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
    const Vis v = ((Vis*)p.a)[i];
    const Geo own = ((Geo*)p.b)[i];
    Taken o = {};
    if (own.body != ~0u) {
        const bool about = turnedAt(v, own);
        if (p.y != 0u) o = pairOf((Frame*)p.c, p.n, v, t.xy, about, float(p.x) / 256.0).all();
        else [loop] for (uint k = 0; k < p.n; ++k) o.add(takenFrom(((Frame*)p.c)[k], v, t.xy, about, float(p.x) / 256.0));
    }
    ((Light*)p.d)[i] = o.mean();
}
// d = a + b, both Light
[shader("compute")]
[numthreads(64, 1, 1)]
void csAdd(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + t.y * 4096u * 64u;
    if (i >= S->width * S->height) return;
    Light o = ((Light*)p.a)[i];
    const Light c = ((Light*)p.b)[i];
    o.matte = H3(max(float3(o.matte) + float3(c.matte), 0.0));
    ((Light*)p.d)[i] = o;
}

// ---- over the picture: a: Geo; b: Light in; c: Light out; n: pixels between taps; x: how much of the distance to what is
// near a tap may lie away, in 256ths; y: how far apart in light, in 16ths of the error (0: any). LISTED: d: the pixels, z of them
[shader("compute")]
#ifdef LISTED
[numthreads(64, 1, 1)]
#else
[numthreads(8, 8, 1)]
#endif
void csOver(uint3 t : SV_DispatchThreadID) {
#ifdef LISTED
    const uint which = t.x + t.y * 4096u * 64u;
    if (which >= p.z) return;
    const uint i = ((uint*)p.d)[which];
    t.xy = uint2(i % S->width, i / S->width);
#else
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
#endif
    const Geo own = ((Geo*)p.a)[i];
    const Light mid = ((Light*)p.b)[i];
    Light o = mid;
    if (own.body != ~0u) {
        const Camera c = S->cameras[instantOf(p.frame)];
        const float3 at = whereOf(c, float2(t.xy) + 0.5, own.z), n = octahedral(own.normal);
        const float pixel = length(c.down) / float(S->height) * own.z;
        const float reach = float(p.x) / 256.0;
        // The error of this pixel's mean and how far off things are, from the 3 x 3 about it that lie on its surface.
        float error2 = 0.0, near = 0.0, seen = 0.0;
        [loop] for (int y = -1; y <= 1; ++y)
            [loop] for (int x = -1; x <= 1; ++x) {
                const uint j = pixelOf(uint2(clamp(int2(t.xy) + int2(x, y), 0, int2(S->width, S->height) - 1)));
                if (((Geo*)p.a)[j].body != own.body) continue;
                const Light l = ((Light*)p.b)[j];
                if (float(l.n) <= 0.0) continue;
                error2 += float(l.mattes) * float(l.mattes), near += float(l.near), seen += 1.0;
            }
        seen = max(seen, 1.0);
        const float own1 = luminance(float3(mid.matte)), apart = p.y == 0u || float(mid.n) <= 0.0 ? 1e30 : float(p.y) / 16.0 * (sqrt(error2 / seen) + 0.002 * own1 + 1e-6);
        const float nearest = max(near / seen, 1e-3);
        static const float spread[3] = { 0.375, 0.25, 0.0625 };
        float3 matte = 0.0;
        float errors = 0.0, squares = 0.0, sum = 0.0;
        near = 0.0;
        [loop] for (int y = -2; y <= 2; ++y)
            [loop] for (int x = -2; x <= 2; ++x) {
                const int2 xy = int2(t.xy) + int2(x, y) * int(p.n);
                if (any(xy < 0) || any(xy >= int2(S->width, S->height))) continue;
                const uint j = pixelOf(uint2(xy));
                const Geo g = ((Geo*)p.a)[j];
                if (g.body == ~0u) continue;
                const float3 there = whereOf(c, float2(xy) + 0.5, g.z), way = there - at;
                const float bend = saturate(dot(octahedral(g.normal), n));
                float w = spread[abs(x)] * spread[abs(y)];
                w *= exp(-abs(dot(way, n)) / (pixel * (0.5 + 0.5 * float(p.n)) + 1e-6));
                w *= exp(-(1.0 - bend) * 40.0);
                const float off = length(way) * nearest / reach;
                w *= exp(-off * off);
                if (w < 1e-4) continue;
                const Light l = ((Light*)p.b)[j];
                if (abs(float(l.pair) - float(mid.pair)) > 0.01) continue;
                w *= exp(-abs(luminance(float3(l.matte)) - own1) / apart) * float(l.n);
                if (w <= 0.0) continue;
                matte += float3(l.matte) * w, errors += float(l.mattes) * float(l.mattes) * w * w, near += float(l.near) * w, squares += w * w / float(l.n), sum += w;
            }
        if (sum > 0.0) {
            const float by = 1.0 / sum;
            o.matte = H3(matte * by), o.mattes = H(sqrt(errors) * by), o.near = H(near * by), o.n = H(min(sum * sum / squares, 6e4));
        }
    }
    ((Light*)p.c)[i] = o;
}

// ---- the picture: a: Vis; b: Light or 0; c: Sum, converged; y: 1 the mirrored part converged; d: float3 out, encoded
[shader("compute")]
[numthreads(8, 8, 1)]
void csPicture(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    float3 o;
    if (v.body == ~0u) o = S->skies[instant].background.rgb;
    else {
        const Surface q = seenAt(v, instant);
        if (q.unlit) o = q.base;
        else {
            const Sum sum = ((Sum*)p.c)[i];
            const float by = 1.0 / max(sum.n, 1.0);
            float3 matte = sum.matte * by, mirrored = sum.mirrored * by;
            if (p.b != nullptr) { const Light l = ((Light*)p.b)[i]; matte = float3(l.matte); if (p.y == 0u) mirrored = float3(l.mirrored); }
            o = agxFilm(q.emitted * S->cameras[instant].exposure + sum.lamps * by + matte * q.s.matte + mirrored * q.s.mirrored);
        }
    }
    ((float3*)p.d)[i] = encoded(o);
}

// ---- where what a pixel shows lies in the pictures of the frames about it, for gather.py: a: float4[2 x a pixel]: for the frames x before to x after, this one left out: the shift in pixels of the places
// seen, and of what they mirror as if each were a flat mirror; a mean over n samples of the pixel, the lens and the shutter
[shader("compute")]
[numthreads(8, 8, 1)]
void csMoves(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    float4* o = (float4*)p.a + pixelOf(t.xy) * 2u * p.x;
    float4 sum[16];
    float n[16];
    for (uint k = 0; k < 16u; ++k) sum[k] = 0.0, n[k] = 0.0;
    [loop] for (uint s = 0; s < p.n; ++s) {
        Rng rng = rngOf(t.xy, p.seed + s, p.frame ^ 0x51ed270bu);
        const uint moment = min(uint(rng.one() * float(S->moments)), S->moments - 1u), instant = p.frame * S->moments + moment;
        const Camera c = S->cameras[instant];
        const float2 within = rng.two();
        const Eye e = eyeOf(c, float2(t.xy) + within, rng.two());
        const float size = length(e.way);
        const Hit h = closest(S, p.slot, instant, moment, e.from, e.way / size, c.near * size, 1e30, true, rng);
        if (!h.any()) continue;
        Vis v;
        v.body = h.body, v.prim = h.prim, v.bary = h.bary;
        const Surface at = surfaceOf(S, instant, h.body, h.prim, h.bary, -e.way / size);
        const float3 way = reflect(e.way / size, at.n);
        const Hit f = closest(S, p.slot, instant, moment, leaving(at, at.g), way, 0.0, 1e30, false, rng);
        Vis w;
        w.body = f.body, w.prim = f.prim, w.bary = f.bary;
        const float3 far = at.at + way * 1e4;
        const float2 from = pixelAndDepth(c, at.at).xy, mirroredFrom = pixelAndDepth(c, (f.any() ? placeAt(w, instant).at : far) - 2.0 * at.n * dot((f.any() ? placeAt(w, instant).at : far) - at.at, at.n)).xy;
        [loop] for (uint k = 0; k < 2u * p.x; ++k) {
            const int off = k < p.x ? int(k) - int(p.x) : int(k) - int(p.x) + 1;
            const int g = int(p.frame) + off;
            if (g < 0 || g >= int(S->frames)) continue;
            const uint then = uint(g) * S->moments + moment;
            const Place q = placeAt(v, then);
            const float3 m = f.any() ? placeAt(w, then).at : far;
            const float3 a = pixelAndDepth(S->cameras[then], q.at), b = pixelAndDepth(S->cameras[then], m - 2.0 * q.n * dot(m - q.at, q.n));
            if (a.z <= 0.0 || b.z <= 0.0) continue;
            const float2 d = b.xy - mirroredFrom;
            sum[k] += float4(a.xy - from, all(abs(d) < 1e4) ? d : a.xy - from), n[k] += 1.0;
        }
    }
    for (uint k = 0; k < 2u * p.x; ++k) o[k] = n[k] > 0.0 ? sum[k] / n[k] : 0.0;
}
