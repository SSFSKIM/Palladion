#include "large.slang"
// 8. Everything met before, on one picture: what heat can pay, and what the skin and the zinc ask.
struct Sale : IFrameEffect {
    struct Params {
        float t; float on; float3 view;
        float line, zinc, skin, fires;
        float sun;          // 0 the iron's heat, 1 the Sun's
        float pays;
        float lucky;        // the one that reaches the skin's price
        float pile;         // small lumps that add up
        float deep;         // how far we have gone down into the embers
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.5) return colour;
        const float ev = 160.0, base = 960.0;
        const float2 q = p.view.xy + (at.uv - 0.5) * float2(p.view.z, p.view.z * 0.5625);
        const float zoom = 1920.0 / p.view.z, v = base - q.y, f = thz(q.x);
        float3 c = night(q, p.t) * (1.0 - 0.85 * p.deep);
        const float inside = smoothstep(kX0 - 34.0, kX0 + 22.0, q.x) * smoothstep(1794.0, 1738.0, q.x);
        const float mean = lerp(0.1034, 0.4974, p.sun) * ev;
        // skin: a soft band, not a line
        const float lo = 3.94 * ev, hi = 4.43 * ev;
        const float band = smoothstep(lo - 26.0, lo + 16.0, v) * smoothstep(hi + 26.0, hi - 16.0, v);
        c += p.skin * float3(1.0, 0.36, 0.26) * band * (0.13 + 0.05 * vnoise(q * float2(0.01, 0.05), 601u)) * smoothstep(kX0 - 20.0, kX0 + 120.0, q.x) * smoothstep(1790.0, 1600.0, q.x);
        c += p.zinc * lineOf(v - 4.3 * ev, 1.0, kGold, 0.85, 12.0) * inside;
        // the axis, and the colours on it
        c += inside * lineOf(v, 1.2 / pow(zoom, 0.6), lerp(float3(1.0, 0.30, 0.09), kGold, 0.4), 0.8, 14.0) * (1.0 - p.deep);
        c += inside * pure(f) * 1.5 * smoothstep(5.0, 3.6, abs(v + 9.0)) * (1.0 - p.deep);
        if (p.line > 0.0) c += priceLine(q, base, ev, 1.0, 1250.0 * saturate(p.line), 1.0 - 0.8 * p.deep, zoom);
        // the fire on the floor, true for either heat
        const float3 hot = lerp(float3(1.0, 0.24, 0.03), float3(1.0, 0.93, 0.84), p.sun), cool = lerp(float3(0.8, 0.06, 0.004), float3(1.0, 0.62, 0.38), p.sun);
        c += p.fires * fire(q, base, mean, p.t, hot, cool, ev, p.pays, 1.0);
        c += p.fires * hot * (0.05 + 0.03 * p.sun) * exp(-max(v, 0.0) / (2.4 * mean)) * smoothstep(-6.0, 2.0, v) * smoothstep(kX0 - 34.0, kX0 + 260.0, q.x) * smoothstep(1794.0, 1500.0, q.x);
        if (p.lucky > 0.0) {
            const float x = 1441.0, h = 4.14 * ev + 6.0;
            if (p.lucky < 2.0) {
                const float s = p.lucky * 0.5, e = h * 4.0 * s * (1.0 - s), vel = 4.0 * h * (1.0 - 2.0 * s), len = min(abs(vel) * 0.03, 40.0);
                const float far = length(float2(q.x - x, max(abs(v - e + 0.5 * sign(vel) * len) - 0.5 * len, 0.0)));
                c += float3(1.0, 0.95, 0.88) * (2.8 * exp(-far * far / 3.0) + 0.35 * pow(saturate(1.0 - far / 30.0), 2.0)) * smoothstep(2.0, 1.7, p.lucky);
            }
            const float age = p.lucky - 1.0;
            if (age > 0.0) c += bead(q, float2(x + 90.0 * age, base - h - 60.0 * age - 35.0 * age * age), 9.0, 1000.0, 1.3 * smoothstep(0.0, 0.08, age) * smoothstep(3.0, 1.8, age));
        }
        // Red lumps fall and lie: warmer and warmer, and never higher.
        if (p.pile > 0.0) {
            const float x0 = floor((q.x - kX0) / 19.0);
            for (int j = -2; j <= 2; ++j) {
                const float i = x0 + float(j);
                if (i < 0.0 || i > 83.0) continue;
                const float per = 0.9 + 0.7 * hash1(float2(i, 1.0), 602u), ph = p.t / per + hash1(float2(i, 2.0), 603u), n = floor(ph), s = ph - n;
                if (hash1(float2(i, n), 604u) > 0.75) continue;
                c += p.pile * (1.0 - p.deep) * bead(q, float2(kX0 + 19.0 * (i + 0.5), base - 24.0 - 640.0 * (1.0 - s)), 5.0, 461.0, 0.8 * smoothstep(0.0, 0.15, s));
            }
            const float2 g = float2(q.x, v) / 11.0, i = floor(g);
            const float2 o = 0.5 + 0.42 * (float2(hash1(i, 606u), hash1(i, 607u)) - 0.5) + float2(0.12 * (2.0 * fmod(i.y, 2.0) - 1.0), 0.0);
            const float d = length((g - i - o) * 11.0), full = smoothstep(i.y / 3.0, i.y / 3.0 + 0.4, p.pile * 1.4);
            c += inside * step(0.0, v) * step(i.y, 2.5) * full * float3(1.0, 0.10, 0.04) * (0.4 + 0.7 * p.pile) * (1.1 * exp(-d * d / 9.0) + 0.12) * (0.7 + 0.5 * vnoise(float2(q.x * 0.03, p.t), 605u));
            c += inside * p.pile * p.pile * float3(1.0, 0.13, 0.03) * 0.28 * exp(-max(v - 20.0, 0.0) / 42.0) * smoothstep(-3.0, 1.0, v);
        }
        return float4(c + colour.rgb * (1.0 - p.deep), 1.0);
    }
};
