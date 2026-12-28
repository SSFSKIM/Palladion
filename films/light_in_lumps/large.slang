#pragma once
#include "night.slang"
// The large picture: colour along the bottom, energy upward, E = h f. Places are pixels of 1920 x 1080.
static const float kEvPerTHz = 4.135667e-3;

// The fire on the floor. Every ember leaps to a height of its own, drawn from the exponential distribution whose mean
// is the heat, `mean` pixels. Nothing here is staged. The height of one leap: number n of ember k in column i.
float leap(float2 id, float n, float mean) { return -mean * log(max(random(77u, 400u + uint(id.y), int3(int(id.x), int(n), 0)), 1e-7)); }

struct Fire { float3 light; float beads; float2 bead; };
// `pay`: 0 the floor alone; above 0, an ember that reaches the line of prices lets a bead of light go.
float3 fire(float2 q, float base, float mean, float t, float3 hot, float3 cool, float ev, float pay, float hush) {
    float3 c = 0.0;
    const float y = base - q.y;
    const float col = 5.0, x0 = floor((q.x - kX0) / col);
    if (q.x < kX0 - 12.0 || q.x > 1772.0) return c;
    for (int dx = -2; dx <= 2; ++dx) {
        const float i = x0 + float(dx);
        if (i < 0.0 || i > 319.0) continue;
        for (int k = 0; k < 3; ++k) {
            const float2 id = float2(i, float(k));
            const float period = 0.55 + 0.5 * hash1(id, 401u), phase = t / period + hash1(id, 402u);
            const float n = floor(phase), s = phase - n;
            const float h = leap(id, n, mean);
            const float x = kX0 + col * (i + 0.5 + 1.4 * (random(77u, 410u + uint(k), int3(int(i), int(n), 1)) - 0.5));
            const float e = h * 4.0 * s * (1.0 - s), v = h * 4.0 * (1.0 - 2.0 * s) / period;
            const float2 p = float2(q.x - x, y - e);
            const float len = min(abs(v) * 0.030, 26.0);
            const float far = length(float2(p.x, max(abs(p.y + 0.5 * sign(v) * len) - 0.5 * len, 0.0)));
            const float bright = 0.35 + 0.65 * smoothstep(0.0, 1.6 * mean, e);
            c += lerp(cool, hot, saturate(e / (3.0 * mean))) * bright * (1.7 * exp(-far * far / 1.7) + 0.13 * pow(saturate(1.0 - far / 9.0), 2.0)) * smoothstep(0.0, 0.06, s) * smoothstep(1.0, 0.85, s);
            if (pay > 0.0) {
                const float f = thz(x), price = f * kEvPerTHz * ev;
                if (h > price && f > 4.0) {
                    // it paid: from where it crossed, a bead of that colour rises and goes
                    const float up = 0.5 - 0.5 * sqrt(max(1.0 - price / h, 0.0)), age = (s - up) * period;
                    if (age > 0.0) {
                        const float2 b = float2(q.x - x, y - price - 120.0 * age - 60.0 * age * age);
                        const float r = length(b), fade = smoothstep(0.0, 0.05, age) * exp(-2.6 * age);
                        const float3 k3 = pure(f) * 1.6 + float3(0.55, 0.10, 0.045) * smoothstep(425.0, 395.0, f) + kLilac * smoothstep(765.0, 800.0, f);
                        c += pay * fade * k3 * (2.2 * exp(-r * r / 9.0) + 0.5 * pow(saturate(1.0 - r / 9.5), 2.0));
                    }
                }
            }
        }
    }
    // the bed they leap from
    c += (cool * 0.35 + hot * 0.12) * exp(-max(y, 0.0) / (0.9 * mean)) * smoothstep(-3.0, 1.0, y) * (0.7 + 0.6 * vnoise(float2(q.x * 0.06, t * 1.7), 403u)) * smoothstep(kX0 - 12.0, kX0 + 10.0 + 1.5 * mean, q.x) * smoothstep(1772.0, 1750.0 - 1.5 * mean, q.x);
    return c * hush;
}
// A lump of light standing up: a bar w wide from y = foot to y = head, its height its energy. Light one can see is full,
// ultraviolet a pale rim with almost nothing inside.
float3 lumpIn(float2 q, float x, float foot, float head, float w, float3 k, float uv, float strong, float t) {
    const float2 mid = float2(x, 0.5 * (foot + head)), half = float2(0.5 * w, max(0.5 * abs(foot - head), 0.5));
    const float d = box(q - mid, half - 2.0) - 2.0;
    const float rise = saturate((foot - q.y) / max(foot - head, 1.0));
    const float grain = 0.8 + 0.4 * vnoise(float2(q.x * 0.3 + x, q.y * 0.02 - t * 1.3), 404u);
    const float far = max(d, 0.0), n1 = saturate(1.0 - far / 24.0), n2 = saturate(1.0 - far / 50.0);
    return strong * k * (smoothstep(0.7, -0.7, d) * grain * lerp(0.35 + 0.85 * rise, 0.05 + 0.10 * rise, uv)
                         + lerp(0.55, 0.95, uv) * smoothstep(1.7, 0.4, abs(d)) + 0.17 * n1 * n1 * n1 + 0.05 * n2 * n2);
}
float3 lump(float2 q, float x, float foot, float head, float w, float f, float strong, float t) {
    const float uv = smoothstep(765.0, 800.0, f);
    return lumpIn(q, x, foot, head, w, pure(f) * 1.25 + kLilac * uv * 1.3 + float3(0.42, 0.09, 0.05) * smoothstep(425.0, 395.0, f), uv, strong, t);
}
float3 beadIn(float2 q, float2 p, float r, float3 k, float uv, float strong) {
    const float d = length(q - p), n1 = saturate(1.0 - d / (4.0 * r)), n2 = saturate(1.0 - d / (9.0 * r));
    const float off = (d - r) / (0.24 * r + 0.8), ring = exp(-off * off);
    return strong * k * (lerp(1.9 * exp(-d * d / (r * r * 0.7)), 1.1 * ring + 0.15 * exp(-d * d / (r * r)), uv) + 0.24 * n1 * n1 + 0.05 * n2 * n2);
}
float3 bead(float2 q, float2 p, float r, float f, float strong) {
    const float uv = smoothstep(765.0, 800.0, f);
    return beadIn(q, p, r, pure(f) * 1.3 + kLilac * uv * 1.2 + float3(0.42, 0.09, 0.05) * smoothstep(425.0, 395.0, f), uv, strong);
}
// The price of a step or a lump: E = h f, from the corner up to the right, `tilt` of its true slope.
float3 priceLine(float2 q, float base, float ev, float tilt, float to, float strong, float zoom = 1.0) {
    const float m = kEvPerTHz * ev * tilt / kPerTHz;
    const float2 a = float2(kX0, base), b = float2(xOf(to), base - m * (xOf(to) - kX0));
    const float d = piece(q, a, b).x * pow(zoom, 0.55);
    return strong * lineOf(d, 1.7, lerp(kGold, kPaper, 0.35), 1.5, 22.0);
}
float dash(float v, float per, float on) { const float s = abs(frac(v / per) - 0.5) * per; return smoothstep(0.5 * on + 0.7, 0.5 * on - 0.7, s); }

static const float3 kPrice = float3(0.66, 0.78, 1.0);
// The fire in its own column, x from a to b, beside the picture and not under its colours: every ember leaps as high as its heat lets it.
float3 column(float2 q, float a, float b, float base, float mean, float t, float3 hot, float3 cool, float zoom) {
    float3 c = 0.0;
    const float y = base - q.y, col = 4.5, x0 = floor((q.x - a) / col), many = floor((b - a) / col);
    if (q.x < a - 40.0 || q.x > b + 40.0) return c;
    for (int dx = -2; dx <= 2; ++dx) {
        const float i = x0 + float(dx);
        if (i < 0.0 || i >= many) continue;
        for (int k = 0; k < 4; ++k) {
            const float2 id = float2(i, float(k));
            const float period = 0.55 + 0.5 * hash1(id, 421u), phase = t / period + hash1(id, 422u), n = floor(phase), s = phase - n;
            const float h = leap(id, n, mean), x = a + col * (i + 0.5 + 1.2 * (random(77u, 430u + uint(k), int3(int(i), int(n), 1)) - 0.5));
            const float e = h * 4.0 * s * (1.0 - s), v = h * 4.0 * (1.0 - 2.0 * s) / period, len = min(abs(v) * 0.030, 26.0);
            const float far = length(float2(q.x - x, max(abs(y - e + 0.5 * sign(v) * len) - 0.5 * len, 0.0)));
            c += lerp(cool, hot, saturate(e / (3.0 * mean))) * (0.35 + 0.65 * smoothstep(0.0, 1.6 * mean, e)) * (1.7 * exp(-far * far / 1.7) + 0.13 * pow(saturate(1.0 - far / 9.0), 2.0)) * smoothstep(0.0, 0.06, s) * smoothstep(1.0, 0.85, s);
        }
    }
    const float in = smoothstep(a - 14.0, a + 10.0, q.x) * smoothstep(b + 14.0, b - 10.0, q.x);
    c += in * (cool * 0.55 + hot * 0.22) * exp(-max(y, 0.0) / (0.9 * mean)) * smoothstep(-3.0, 1.0, y) * (0.7 + 0.6 * vnoise(float2(q.x * 0.06, t * 1.7), 403u));
    c += in * lineOf(y, 1.4 / pow(zoom, 0.5), cool + 0.3 * hot, 1.0, 10.0);
    return c;
}
// One ember that leaps to h exactly; s from 0 to 1.
float3 oneEmber(float2 q, float x, float base, float h, float s, float3 hot) {
    if (s <= 0.0 || s >= 1.0) return 0.0;
    const float e = h * 4.0 * s * (1.0 - s), vel = 4.0 * h * (1.0 - 2.0 * s), len = min(abs(vel) * 0.03, 40.0), v = base - q.y;
    const float far = length(float2(q.x - x, max(abs(v - e + 0.5 * sign(vel) * len) - 0.5 * len, 0.0)));
    return hot * (2.8 * exp(-far * far / 3.0) + 0.32 * exp(-far / 8.0)) * smoothstep(1.0, 0.85, s);
}
// Paid at the column, a run of light goes along the level to the post of that colour: u from 0 to 1.
float3 along(float2 q, float a, float b, float y, float u, float3 tone) {
    if (u <= 0.0 || u >= 1.0) return 0.0;
    const float x = lerp(a, b, u), back = (x - q.x) * sign(b - a), d = abs(q.y - y);
    return tone * (1.6 * exp(-(q.x - x) * (q.x - x) / 30.0 - d * d / 7.0) + 0.8 * step(0.0, back) * exp(-back / 60.0 - d * d / 3.0));
}
