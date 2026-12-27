#include "large.slang"
// 8. Everything met before, on one picture: what heat can pay, and what the skin and the zinc ask.
struct Sale : IFrameEffect {
    struct Params {
        float t; float on; float3 view;
        float line, zinc, skin, fires;
        float sun;          // 0 the iron's heat, 1 the Sun's
        float lucky;        // the one that reaches the skin's price: 0 to 2 its leap, 1 to 2 along the level, 2 to 4 the lump that leaves
        float red;          // the level of one red lump
        float pile;         // small lumps that add up
        float deep;         // how far we have gone down into the embers
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.5) return colour;
        const float ev = 160.0, base = 960.0;
        const float2 q = p.view.xy + (at.uv - 0.5) * float2(p.view.z, p.view.z * 0.5625);
        const float zoom = 1920.0 / p.view.z, v = base - q.y, f = thz(q.x);
        float3 c = night(q, p.t) * (1.0 - 0.85 * p.deep);
        const float inside = smoothstep(kX0 - 6.0, kX0 + 2.0, q.x) * smoothstep(1794.0, 1738.0, q.x), wide = smoothstep(-90.0, -60.0, q.x) * smoothstep(1794.0, 1738.0, q.x);
        // skin: a soft band, not a line
        const float lo = 3.94 * ev, hi = 4.43 * ev;
        const float band = smoothstep(lo - 14.0, lo + 10.0, v) * smoothstep(hi + 14.0, hi - 10.0, v);
        c += p.skin * float3(1.0, 0.36, 0.26) * band * (0.15 + 0.05 * vnoise(q * float2(0.01, 0.05), 601u)) * wide;
        c += p.zinc * lineOf(v - 4.3 * ev, 1.0, kGold, 0.85, 12.0) * wide;
        // the axis, and the colours on it
        c += inside * lineOf(v, 1.2 / pow(zoom, 0.6), lerp(float3(1.0, 0.30, 0.09), kGold, 0.4), 0.8, 14.0) * (1.0 - p.deep);
        c += inside * pure(f) * 1.5 * smoothstep(5.0, 3.6, abs(v + 9.0)) * (1.0 - p.deep);
        if (p.line > 0.0) c += priceLine(q, base, ev, 1.0, 1250.0 * saturate(p.line), 1.0 - 0.8 * p.deep, zoom);
        // the fire in its own column, true for either heat
        const float3 hot = lerp(float3(1.0, 0.24, 0.03), float3(1.0, 0.93, 0.84), p.sun), cool = lerp(float3(0.8, 0.06, 0.004), float3(1.0, 0.62, 0.38), p.sun);
        c += p.fires * column(q, -70.0, 110.0, base, lerp(0.1034, 0.4974, p.sun) * ev, p.t, hot, cool, zoom);
        if (p.lucky > 0.0) {
            const float x = xOf(1000.0), h = 1000.0 * kEvPerTHz * ev, age = p.lucky - 2.0;
            c += oneEmber(q, 40.0, base, h + 3.0, 0.5 * p.lucky, float3(1.0, 0.95, 0.88));
            c += along(q, 40.0, x, base - h, p.lucky - 1.0, float3(1.0, 0.92, 0.86));
            if (age > 0.0) c += bead(q, float2(x + 90.0 * age, base - h - 60.0 * age - 35.0 * age * age), 11.0, 1000.0, 1.5 * smoothstep(0.0, 0.08, age) * smoothstep(2.0, 1.1, age));
        }
        // Red lumps, each with its 1.9 electron volts, fall and lie: warmer and warmer, and never higher.
        const float x1 = xOf(461.0), top = 461.0 * kEvPerTHz * ev;
        if (p.red > 0.0) c += p.red * (1.0 - p.deep) * float3(1.0, 0.22, 0.12) * 0.9 * smoothstep(1.4, 0.4, abs(v - top)) * dash(q.x, 14.0, 7.0) * step(abs(q.x - x1), 200.0);
        if (p.pile > 0.0) {
            const float bow = saturate(1.0 - (q.x - x1) * (q.x - x1) / 46225.0), x0 = floor((q.x - x1) / 17.0);
            for (int j = -2; j <= 2; ++j) {
                const float i = x0 + float(j);
                if (abs(i + 0.5) > 10.6) continue;
                for (int k = 0; k < 2; ++k) {
                    const float per = 0.75 + 0.4 * hash1(float2(i, float(k)), 602u), ph = p.t / per + hash1(float2(i, float(k) + 2.0), 603u), n = floor(ph), s = ph - n;
                    if (hash1(float2(i, n + 31.0 * float(k)), 604u) > 0.62) continue;
                    c += min(p.pile * 4.0, 1.0) * (1.0 - p.deep) * bead(q, float2(x1 + 17.0 * (i + 0.5), base - lerp(top, 30.0, s * s)), 5.4, 461.0, smoothstep(0.0, 0.12, s));
                }
            }
            const float2 g = float2(q.x, v) / 11.0, i = floor(g);
            const float2 o = 0.5 + 0.42 * (float2(hash1(i, 606u), hash1(i, 607u)) - 0.5) + float2(0.12 * (2.0 * fmod(i.y, 2.0) - 1.0), 0.0);
            const float rows = 6.5 * sqrt(saturate(1.0 - ((i.x + 0.5) * 11.0 - x1) * ((i.x + 0.5) * 11.0 - x1) / 46225.0)) * p.pile;
            const float d = length((g - i - o) * 11.0), full = smoothstep(i.y, i.y + 0.8, rows);
            c += lerp(step(0.0, v), smoothstep(-1.0, 16.0, v), p.deep) * full * float3(1.0, 0.10, 0.04) * (0.4 + 0.7 * p.pile) * 1.2 * exp(-d * d / 8.0) * smoothstep(5.4, 3.2, d) * (0.7 + 0.5 * vnoise(float2(q.x * 0.03, p.t), 605u));
            c += sqrt(max(bow, 0.0)) * p.pile * p.pile * float3(1.0, 0.13, 0.03) * 0.36 * exp(-max(v - 34.0 * bow, 0.0) / 42.0) * smoothstep(-3.0, 1.0, v);
        }
        return float4(c + colour.rgb * (1.0 - p.deep), 1.0);
    }
};
