#pragma once
#include "paint.slang"
// The language of the diagrams: a painted night, lines of light, the colours of the spectrum. Places are pixels of a
// 1920 x 1080 picture, y down; colour runs along x = 160 + 1.28 THz in all of them.

static const float kX0 = 160.0, kPerTHz = 1.28;
static const float3 kGold = float3(1.0, 0.62, 0.24), kPaper = float3(0.89, 0.80, 0.63), kLilac = float3(0.61, 0.58, 1.0);
static const float3 kEmber = float3(0.0423, 0.0086, 0.006);   // #3A1712

float thz(float x) { return (x - kX0) / kPerTHz; }
float xOf(float f) { return kX0 + kPerTHz * f; }
float bump(float x, float m, float a, float b) { const float t = (x - m) * (x < m ? a : b); return exp(-0.5 * t * t); }

// The colour of one pure colour of light, `f` THz; 0 outside what an eye sees. (Wyman, Sloan and Shirley's fit of the eye.)
float3 pure(float f) {
    const float n = clamp(299792.458 / max(f, 1.0), 428.0, 668.0);   // the ends keep their hue
    const float X = 1.056 * bump(n, 599.8, 0.0264, 0.0323) + 0.362 * bump(n, 442.0, 0.0624, 0.0374) - 0.065 * bump(n, 501.1, 0.0490, 0.0382);
    const float Y = 0.821 * bump(n, 568.8, 0.0213, 0.0247) + 0.286 * bump(n, 530.9, 0.0613, 0.0322);
    const float Z = 1.217 * bump(n, 437.0, 0.0845, 0.0278) + 0.681 * bump(n, 459.0, 0.0385, 0.0725);
    float3 c = float3(3.2406 * X - 1.5372 * Y - 0.4986 * Z, -0.9689 * X + 1.8758 * Y + 0.0415 * Z, 0.0557 * X - 0.2040 * Y + 1.0570 * Z);
    c = max(c + 0.06 * max(-min(min(c.r, c.g), c.b), 0.0), 0.0);
    // the eye's ends are drawn stronger than it sees them, so that red and violet can be seen at all
    const float top = max(max(c.r, c.g), c.b);
    c /= pow(max(top, 1e-4), 0.62);
    c = lerp(c, float3(lum(c)), 0.16) * float3(1.0, 0.80, 1.0) * lerp(1.0, 0.72, smoothstep(505.0, 550.0, f) * smoothstep(620.0, 590.0, f));
    return c * smoothstep(388.0, 416.0, f) * smoothstep(806.0, 764.0, f);
}
// The same with what lies beside it: a dying coal below, a cold pale lilac above.
float3 tint(float f) {
    return pure(f) + kEmber * 1.6 * smoothstep(425.0, 395.0, f) + kLilac * 0.30 * smoothstep(765.0, 800.0, f);
}

// Glow in each equal step of frequency, a body of T kelvin; the crest at 1,200 K is 1. `step` is h' / h: 1 is Planck's, to 0 the old theory's.
float glow(float f, float T, float step = 1.0) {
    const float x = 47.99243 * f / T * step;
    const float g = x < 1e-3 ? 1.0 - 0.5 * x : x / (exp(min(x, 80.0)) - 1.0);
    return f * f * T * g / 1.06644e6;
}

// How far a pixel is from the hump's edge: the nearest of some short pieces of it round about.
float humpFar(float2 q, float y0, float T, float unit, float step) {
    static const float at[13] = { -90.0, -50.0, -26.0, -13.0, -6.0, -2.0, 0.0, 2.0, 6.0, 13.0, 26.0, 50.0, 90.0 };
    float2 last = 0.0; float d = 1e6;
    for (int i = 0; i < 13; ++i) {
        const float x = max(q.x + at[i], kX0);
        const float2 here = float2(x, y0 - unit * glow(max(thz(x), 0.0), T, step));
        if (i > 0) d = min(d, piece(q, last, here).x);
        last = here;
    }
    return d;
}

// The night all diagrams stand in: deep blue, brushed across, a little lighter low down.
float3 night(float2 q, float t) {
    const float2 b = float2(q.x * 0.0016, q.y * 0.010);
    const float brush = fbm(b * 2.0 + float2(0.6 * fbm(q * 0.004, 301u), 0.0), 302u) - 0.5;
    const float cloud = fbm(q * 0.0017 + float2(t * 0.006, 0.0), 303u) - 0.5;
    const float low = smoothstep(-150.0, 1100.0, q.y);
    float3 c = lerp(linear(float3(0.022, 0.034, 0.100)), linear(float3(0.060, 0.092, 0.225)), saturate(low + 0.5 * cloud));
    return max(c * (1.0 + 0.55 * brush + 0.25 * cloud), 0.0);
}
// A line of light `d` pixels away: a hot middle and light round it.
float3 lineOf(float d, float w, float3 c, float hot, float wide) {
    d = abs(d);
    return c * (hot * smoothstep(w + 0.75, max(w - 0.75, 0.0), d) + 0.34 * hot * exp(-d / (3.0 * w + 2.0)) + 0.10 * hot * exp(-d / wide));
}
float box(float2 p, float2 h) { const float2 d = abs(p) - h; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0); }

// The colour of a hot body (its light through the eye), linear, brightest part 1.
float3 body(float T) {
    static const float t[7] = { 1000.0, 1200.0, 1500.0, 2000.0, 3000.0, 4000.0, 5772.0 };
    static const float3 c[7] = { float3(1.0, 0.0296, 0.0), float3(1.0, 0.0742, 0.0), float3(1.0, 0.147, 0.0), float3(1.0, 0.262, 0.019), float3(1.0, 0.485, 0.156), float3(1.0, 0.65, 0.40), float3(1.0, 0.879, 0.823) };
    float3 r = c[0];
    for (int i = 0; i < 6; ++i) r = lerp(r, c[i + 1], smoothstep(0.0, 1.0, saturate((T - t[i]) / (t[i + 1] - t[i]))));
    return r;
}

// Level lines at 1, 10, 100 and 1,000 times the iron's peak (`unit` pixels): when the picture draws back, they come down.
float3 rulers(float2 q, float y0, float unit, float strong) {
    float3 c = 0.0; float h = unit;
    for (int n = 0; n < 5; ++n) {
        const float seen = smoothstep(14.0, 60.0, h) * smoothstep(1000.0, 900.0, h);
        const float s = abs(frac(q.x / 16.0) - 0.5) * 16.0;
        c += seen * strong * float3(0.55, 0.50, 0.62) * 0.55 * smoothstep(1.1, 0.2, abs(y0 - q.y - h)) * smoothstep(4.6, 3.4, s) * smoothstep(kX0, kX0 + 60.0, q.x) * smoothstep(1720.0, 1700.0, q.x);
        h *= 10.0;
    }
    return c;
}
