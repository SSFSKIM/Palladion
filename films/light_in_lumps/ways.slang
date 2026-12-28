#pragma once
#include "night.slang"
// The ways light can shake, each a string between two walls, sorted by how fast they go: one way at the first place, four
// at the second, nine at the third. Each has the same share of heat, the same cell of glow; so the towers are the old curve.
float3 string_(float2 q, float2 mid, float2 half, float loops, float fast, float amp, float3 tone, float t, float seed) {
    const float s = saturate((q.x - mid.x) / (2.0 * half.x) + 0.5), beat = cos(fast * t + 6.28 * seed);
    const float y = amp * sin(3.14159 * loops * s) * beat, dy = amp * 3.14159 * loops / (2.0 * half.x) * cos(3.14159 * loops * s) * beat;
    const float d = (q.y - mid.y - y) / sqrt(1.0 + dy * dy), in = smoothstep(half.x + 1.0, half.x - 1.0, abs(q.x - mid.x));
    const float veil = smoothstep(amp + 2.0, amp - 2.0, abs(q.y - mid.y) / max(abs(sin(3.14159 * loops * s)), 0.05)) * 0.07;
    return in * (lineOf(d, 1.2, tone, 1.2, 6.0) + tone * veil);
}
struct Ways : IFrameEffect {
    struct Params {
        float t, on;
        float base, cell;   // the axis' y; how high one share of heat is drawn
        float columns;      // how many places have their first way
        float stack;        // up to which place all ways are there
        float share;        // the heat in each
        float big;          // 1: the first three stand large in the middle; 0: each at its place
        float step;         // the size of a step, h' / h: what is too dear for its share of heat is not taken, and the pile sinks
        float tinted;       // 0 the heat's own orange, 1 the colour of the light it makes
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.002) return colour;
        const float2 q = at.uv * float2(1920.0, 1080.0);
        if (p.big > 0.0) {
            const float e = p.big * p.big * (3.0 - 2.0 * p.big);
            float3 sum = colour.rgb; bool inside = false;
            for (int i = 1; i <= 3; ++i) {
                const float n = float(i), here = saturate(p.columns - n + 1.0) * p.on;
                if (here <= 0.0) continue;
                const float2 mid = lerp(float2(kX0 + 100.0 * n, p.base - 0.5 * p.cell), float2(480.0 * n, 500.0), e), half = lerp(float2(42.0, 0.5 * p.cell - 2.5), float2(210.0, 130.0), e);
                const float d = box(q - mid, half), in = smoothstep(0.7, -0.7, d);
                const float s = saturate((q.x - mid.x) / (2.0 * half.x) + 0.5), beat = cos(2.2 * n * p.t + 6.28 * hash1(float2(n, 0.0), 702u)), amp = 0.68 * half.y;
                const float y = amp * sin(3.14159 * n * s) * beat, dy = amp * 3.14159 * n / (2.0 * half.x) * cos(3.14159 * n * s) * beat;
                const float far = (q.y - mid.y - y) / sqrt(1.0 + dy * dy);
                const float veil = smoothstep(amp + 2.0, amp - 2.0, abs(q.y - mid.y) / max(abs(sin(3.14159 * n * s)), 0.05)) * 0.05;
                const float3 tone = float3(0.95, 0.34, 0.18), lit = lerp(tone, float3(1.0, 0.62, 0.36), e);
                const float3 c = in * (lit * veil + lineOf(far, lerp(1.2, 3.2, e), lit, 1.3, lerp(6.0, 22.0, e))) + tone * 0.5 * smoothstep(1.6, 0.4, abs(d));
                sum = lerp(sum, sum * lerp(1.0, 0.25, in) + c, here);
                inside = inside || d < 2.0;
            }
            if (inside || p.columns <= 3.0) return float4(sum, 1.0);
            colour.rgb = sum;
        }
        const float v = p.base - q.y, k = floor((q.x - kX0) / 100.0 + 0.5);
        if (k < 1.0 || k > 16.0 || v < 0.0 || (p.big > 0.0 && k < 3.5)) return colour;
        const float xx = 47.99243 * 78.125 * k / 1200.0 * p.step, got = xx < 1e-3 ? 1.0 : xx / (exp(min(xx, 80.0)) - 1.0);
        const float hc = max(p.cell * got, 0.02), r = floor(v / hc), n = k * k, half = 42.0;
        const float there = saturate((p.stack - k + 1.0)), rows = lerp(1.0, n, there * there * (3.0 - 2.0 * there));
        const float seen = r < 0.5 ? smoothstep(0.0, 1.0, saturate(p.columns - k + 1.0)) : smoothstep(r - 0.1, r + 0.9, rows - 0.5);
        if (seen <= 0.0 || (r >= n && hc > 0.6) || v > hc * n + 1.0) return colour;
        const float f = 78.125 * k, fine = smoothstep(8.0, 22.0, hc);
        const float2 mid = float2(kX0 + 100.0 * k, p.base - (r + 0.5) * hc);
        const float d = box(q - mid, float2(half, max(0.5 * hc - min(2.5, 0.12 * hc), 0.4)));
        const float in = smoothstep(0.7, -0.7, d);
        const float3 tone = pure(f) * 1.35 + float3(0.95, 0.34, 0.18) * smoothstep(425.0, 395.0, f) + kLilac * smoothstep(765.0, 800.0, f);
        const float3 own = tone * 0.8 / max(max(tone.r, max(tone.g, tone.b)), 0.2);
        const float3 ember = lerp(float3(1.0, 0.24, 0.035), own, p.tinted) * p.share * (0.24 + 0.16 * vnoise(float2(q.x * 0.03 + 7.0 * k, r * 3.1 + p.t * 1.3), 701u) + 0.16 * saturate((mid.y + 0.5 * hc - q.y) / hc));
        float3 c = in * ember + tone * 0.30 * smoothstep(1.3, 0.3, abs(d)) * fine;
        if (fine > 0.0 && abs(d) < 60.0) c += fine * in * string_(q, mid, float2(half, 0.5 * hc), k, 2.2 * k, 0.34 * hc * sqrt(got), tone, p.t, hash1(float2(k, r), 702u));
        c += (1.0 - fine) * in * tone * (0.10 + 0.12 * vnoise(float2(q.x * 0.2 + 5.0 * p.t * k, r), 703u));
        return float4(lerp(colour.rgb, colour.rgb * lerp(1.0, 0.25, in) + c, p.on * seen), 1.0);
    }
};
