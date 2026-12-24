// The kernels of a film whose frames share their light: what a pixel sees, its paths, the window of neighbouring frames, the
// filter over the picture, and the picture put together. (light.cpp's `film`.)
#include "light.slang"

typedef float16_t H; typedef vector<float16_t, 3> H3;
struct Geo { float z; uint normal, body; };        // depth along the camera's axis; the shading normal in the scene; ~0: nothing
struct Light {                                     // means over `n` paths, pre-exposed, the surface's own colour taken out
    H3 matte; H mattes;                            // and of the luminance's square, frame by frame
    H3 mirrored; H mirroreds;
    H n, near;                                     // paths; the mean of 1 / the distance to what they met first
};
struct Parted { float3 lamps, matte, mirrored; };  // the converged picture's parts: what comes from the lamps in full; the others as in Light
struct Frame { Vis* vis; Geo* geo; Light* light; uint frame, pad; };

float3 eyeRay(Camera c, float2 px) { const float2 q = px / float2(S->width, S->height) - 0.5; return c.ahead + c.across * q.x + c.down * q.y; }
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
// a: Vis; b: Light out; n paths a pixel. PARTED: b: Parted, sums added to; x: paths so far
[shader("compute")]
[numthreads(8, 8, 1)]
void csLight(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy), instant = instantOf(p.frame);
    const Vis v = ((Vis*)p.a)[i];
    float3 matte = 0.0, mirrored = 0.0, lamps = 0.0;
    float near = 0.0, one = 0.0, two = 0.0;
    if (v.body != ~0u && (S->bodies[v.body].flags & 4u) == 0u) {
        const Surface q = seenAt(v, instant);
        const float exposure = S->cameras[instant].exposure;
        [loop] for (uint k = 0; k < p.n; ++k) {
            Rng rng = rngOf(t.xy, p.seed + k, p.frame);
            const Parts o = pathFrom(q, p.slot, instant, p.moment, S->bounces, rng);
            if (!all(o.roundMatte + o.roundMirrored + o.lampMatte + o.lampMirrored < 1e9)) continue;
            const float3 a = without(o.roundMatte, q.s.matte) * exposure, b = without(o.roundMirrored, q.s.mirrored) * exposure;
            matte += a, mirrored += b, lamps += (o.lampMatte + o.lampMirrored) * exposure;
            near += 1.0 / max(o.reach, 1e-3);
        }
    }
#ifdef PARTED
    float3* sum = (float3*)p.b + 3u * i;
    sum[0] += lamps, sum[1] += matte, sum[2] += mirrored;
#else
    const float by = 1.0 / float(p.n);
    matte = min(matte * by, 6e4), mirrored = min(mirrored * by, 6e4);
    Light o;
    o.matte = H3(matte), o.mattes = H(min(luminance(matte) * luminance(matte), 6e4)), o.mirrored = H3(mirrored), o.mirroreds = H(min(luminance(mirrored) * luminance(mirrored), 6e4));
    o.n = H(float(p.n)), o.near = H(min(near * by, 6e4));
    ((Light*)p.b)[i] = o;
#endif
}

// ---- the window: the light of `n` frames laid on what this one sees. a: this frame's Vis; b: its Geo; c: Frame[n]; d: Light out;
// x: how near in pixels two places must lie to be one surface's, in 256ths; y: 1: weight by nearness in time (e: float[n])
[shader("compute")]
[numthreads(8, 8, 1)]
void csWindow(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
    const Vis v = ((Vis*)p.a)[i];
    const Geo own = ((Geo*)p.b)[i];
    Light o = {};
    if (own.body != ~0u) {
        const Camera now = S->cameras[instantOf(p.frame)];
        const float slack = float(p.x) / 256.0 * length(now.down) / float(S->height);
        const bool turnedAbout = dot(placeAt(v, instantOf(p.frame)).n, octahedral(own.normal)) < 0.0;
        float3 matte = 0.0, mirrored = 0.0;
        float2 squares = 0.0;
        float paths = 0.0, near = 0.0;
        [loop] for (uint k = 0; k < p.n; ++k) {
            const Frame f = ((Frame*)p.c)[k];
            const float share = p.y != 0u ? ((float*)p.e)[k] : 1.0;
            const uint instant = instantOf(f.frame);
            if (f.frame == p.frame) {
                const Light l = f.light[i];
                const float w = float(l.n) * share;
                matte += float3(l.matte) * w, mirrored += float3(l.mirrored) * w, squares += float2(l.mattes, l.mirroreds) * w, near += float(l.near) * w, paths += w;
                continue;
            }
            const Camera c = S->cameras[instant];
            Place at = placeAt(v, instant);
            if (turnedAbout) at.n = -at.n;
            const float3 q = pixelAndDepth(c, at.at);
            if (!(q.z > 0.0)) continue;
            const float2 from = q.xy - 0.5, low = floor(from), part = from - low;
            float4 w = float4((1.0 - part.x) * (1.0 - part.y), part.x * (1.0 - part.y), (1.0 - part.x) * part.y, part.x * part.y);
            Light l[4];
            float all = 0.0, good = 0.0;
            [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
                const int2 xy = int2(low) + int2(int(s & 1u), int(s >> 1));
                if (any(xy < 0) || any(xy >= int2(S->width, S->height)) || w[s] < 0.01) { w[s] = 0.0; continue; }
                const uint j = pixelOf(uint2(xy));
                const Geo g = f.geo[j];
                const float3 there = whereOf(c, float2(xy) + 0.5, g.z);
                const bool same = g.body == v.body && dot(octahedral(g.normal), at.n) > 0.9 && abs(dot(there - at.at, at.n)) < slack * q.z;
                if (!same) { w[s] = 0.0; continue; }
                l[s] = f.light[j];
                good += w[s];
            }
            if (good < 0.05) continue;
            [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
                if (w[s] == 0.0) continue;
                const float x = w[s] / good * float(l[s].n) * share;
                matte += float3(l[s].matte) * x, mirrored += float3(l[s].mirrored) * x, squares += float2(l[s].mattes, l[s].mirroreds) * x, near += float(l[s].near) * x, paths += x;
            }
        }
        const float by = 1.0 / max(paths, 1e-6);
        o.matte = H3(matte * by), o.mirrored = H3(mirrored * by), o.mattes = H(squares.x * by), o.mirroreds = H(squares.y * by), o.near = H(near * by), o.n = H(paths);
    }
    ((Light*)p.d)[i] = o;
}

// ---- over the picture: a: Geo; b: Light in; c: Light out; n: pixels between taps; x: how much of the distance to what is
// near a tap may lie away, in 256ths; y: how far apart in light, in 16ths of the error; z: paths of one frame's mean (whose squares were taken)
[shader("compute")]
[numthreads(8, 8, 1)]
void csOver(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint i = pixelOf(t.xy);
    const Geo own = ((Geo*)p.a)[i];
    const Light mid = ((Light*)p.b)[i];
    Light o = mid;
    if (own.body != ~0u) {
        const Camera c = S->cameras[instantOf(p.frame)];
        const float3 at = whereOf(c, float2(t.xy) + 0.5, own.z), n = octahedral(own.normal);
        const float pixel = length(c.down) / float(S->height) * own.z;
        const float reach = float(p.x) / 256.0;
        const float means = max(float(mid.n) / float(p.z), 1.0);
        // The error of this pixel's mean, from the 3 x 3 about it.
        float2 first = 0.0, second = 0.0;
        float seen = 0.0;
        static const float spread[3] = { 0.375, 0.25, 0.0625 };
        float3 matte = 0.0;
        float squares = 0.0, near = 0.0, paths = 0.0, sum = 0.0;
        [loop] for (int y = -1; y <= 1; ++y)
            [loop] for (int x = -1; x <= 1; ++x) {
                const int2 xy = clamp(int2(t.xy) + int2(x, y), 0, int2(S->width, S->height) - 1);
                const Light l = ((Light*)p.b)[pixelOf(uint2(xy))];
                const float m = luminance(float3(l.matte));
                first.x += m, second.x += float(l.mattes), seen += 1.0;
            }
        first /= seen, second /= seen;
        const float error = sqrt(max(second.x - first.x * first.x, 0.0) / means) + 1e-4 + 0.002 * first.x;
        const float own1 = luminance(float3(mid.matte)), apart = float(p.y) / 16.0 * error;
        const float nearest = max(float(mid.near), 1e-3);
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
                w *= exp(-abs(luminance(float3(l.matte)) - own1) / apart) * float(l.n);
                matte += float3(l.matte) * w, squares += float(l.mattes) * w, near += float(l.near) * w, paths += float(l.n) * w, sum += w;
            }
        if (sum > 0.0) {
            const float by = 1.0 / sum;
            o.matte = H3(matte * by), o.mattes = H(squares * by), o.near = H(near * by);
            o.n = H(min(mid.n * 2.0, 6e4));
        }
    }
    ((Light*)p.c)[i] = o;
}

// ---- the picture: a: Vis; b: Light or 0; c: Parted sums; x: their paths; y: 1 the mirrored part converged; d: float3 out, encoded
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
            float3* sum = (float3*)p.c + 3u * i;
            const float by = 1.0 / float(p.x);
            float3 matte = sum[1] * by, mirrored = sum[2] * by;
            if (p.b != nullptr) { const Light l = ((Light*)p.b)[i]; matte = float3(l.matte); if (p.y == 0u) mirrored = float3(l.mirrored); }
            o = agxFilm(q.emitted * S->cameras[instant].exposure + sum[0] * by + matte * q.s.matte + mirrored * q.s.mirrored);
        }
    }
    ((float3*)p.d)[i] = encoded(o);
}
