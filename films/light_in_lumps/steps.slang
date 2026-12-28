#include "large.slang"
#include "ways.slang"

// 4. Planck's steps. The sheet's curve; the curves with a step of any size; then the price of a step, and the iron's fire that has to pay it.
struct Steps : IFrameEffect {
    struct Params {
        float t, on;
        float3 view;        // middle x, y, width of what is seen of the large picture
        float2 paper;       // the dive in which the curve is still seen in ink on the sheet; 0
        float ink;
        float axis;         // the floor with its colours
        float unit;         // pixels for the crest of the true glow
        float step;         // h' / h
        float curve, measured, meet;
        float ruler;
        float line;         // E = h f, how far it is drawn
        float fires;        // the iron's fire, in its own column
        float level;        // the mean height of a leap
        float3 marks;       // the posts at infrared, red, ultraviolet
        float pays;         // infrared is paid for all the time
        float lucky;        // the one in a hundred million: 0 to 2 its leap, 1 to 2 along the level, 2 to 4 the red lump that leaves
        float gauge;        // a small ladder at the right: how big a step is now
    };
    static const float kBase = 960.0, kEvPx = 160.0;

    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.002) return colour;
        const float2 s = at.uv * float2(1920.0, 1080.0);
        const float2 q = p.view.xy + (at.uv - 0.5) * float2(p.view.z, p.view.z * 0.5625);
        const float f = thz(q.x), zoom = 1920.0 / p.view.z, fine = 1.0 / zoom;
        float3 c = night(q, p.t);
        const float inside = smoothstep(kX0 - 2.0, kX0 + 2.0, q.x) * smoothstep(1790.0, 1730.0, q.x);
        const float up = kBase - q.y;

        if (p.axis > 0.0) {
            const float ax = smoothstep(kX0 - 6.0, kX0 + 2.0, q.x) * smoothstep(1794.0, 1738.0, q.x);
            const float3 v = pure(f);
            c += p.axis * (ax * lineOf(up, 1.2, lerp(float3(1.0, 0.30, 0.09), kGold, 0.4), 0.8, 14.0) + v * 1.5 * smoothstep(5.0, 3.6, abs(up + 9.0)));
            c += p.axis * v * inside * (up > 0.0 ? 0.035 * exp(-up / 240.0) + 0.09 * exp(-up / 26.0) : 0.0);
        }
        if (p.measured > 0.0) {
            const float g = glow(max(f, 0.01), 1200.0) * p.unit;
            c += p.measured * inside * smoothstep(0.2, 1.2, g) * lineOf(humpFar(q, kBase, 1200.0, p.unit, 1.0), 4.2, float3(1.0, 0.13, 0.02), 1.0 + 1.6 * p.meet, 14.0 + 40.0 * p.meet);
            c += p.measured * inside * step(0.0, up) * smoothstep(1.0, -1.0, up - g) * float3(0.30, 0.022, 0.002) * (0.10 + 0.45 * pow(saturate(up / max(g, 1.0)), 2.0)) * (0.8 + 1.4 * p.meet);
        }
        if (p.curve > 0.0) {
            const float h = glow(max(f, 0.01), 1200.0, p.step) * p.unit, far = humpFar(q, kBase, 1200.0, p.unit, p.step);
            const float3 edge = float3(1.0, 0.95, 0.90);
            c = lerp(c, edge * 1.25, p.curve * inside * smoothstep(0.35, 2.5, h) * smoothstep(2.3, 1.0, far));
            c += p.curve * inside * smoothstep(0.35, 2.5, h) * edge * 0.20 * exp(-far / 12.0);
        }
        if (p.ruler > 0.0) c += rulers(q, kBase, p.unit, p.ruler) * (1.0 - p.gauge * smoothstep(290.0, 230.0, abs(q.x - 900.0)) * smoothstep(80.0, 110.0, q.y) * smoothstep(450.0, 420.0, q.y));
        if (p.gauge > 0.0) {
            const float2 g = float2(q.x - 900.0, 362.0 - q.y); const float rung = max(118.0 * p.step, 0.5), a = abs(g.x);
            if (a < 60.0 && g.y > -8.0 && g.y < 300.0) {
                const float in = smoothstep(0.0, 1.0, g.y) * smoothstep(262.0, 250.0, g.y), to = abs(g.y - rung * floor(g.y / rung + 0.5));
                c += p.gauge * kPrice * (in * smoothstep(1.4, 0.3, abs(a - 34.0)) * 0.7 + smoothstep(34.0, 32.5, a) * in * lerp(0.35, 1.1 * smoothstep(1.8, 0.5, to), smoothstep(3.0, 8.0, rung)));
                c += p.gauge * kPrice * 0.35 * smoothstep(32.0, 31.0, a) * step(0.0, g.y) * smoothstep(rung, rung - 1.0, g.y);
            }
        }
        // The sheet's curve on its way from ink to light.
        if (p.ink > 0.0) {
            const float w = 1536.0 * exp(p.paper.x * log(330.0 / 1536.0));
            const float away = (1.0 - w / 1536.0) / (1.0 - 330.0 / 1536.0);
            const float2 mid = lerp(float2(768.0, 432.0), float2(878.0, 668.0), away);
            float d = 1e6; float2 last = 0.0;
            // the ink as it lies on the painted sheet
            static const float2 inked[38] = { float2(338.0, 539.0), float2(358.0, 539.0), float2(378.0, 533.0), float2(398.0, 518.0), float2(418.0, 495.0), float2(438.0, 466.0), float2(458.0, 440.0), float2(478.0, 419.0), float2(498.0, 404.0), float2(518.0, 397.0), float2(538.0, 396.0), float2(558.0, 400.0), float2(578.0, 407.0), float2(598.0, 417.0), float2(618.0, 427.0), float2(638.0, 438.0), float2(658.0, 448.0), float2(678.0, 457.0), float2(698.0, 466.0), float2(718.0, 473.0), float2(738.0, 480.0), float2(758.0, 487.0), float2(778.0, 493.0), float2(798.0, 498.0), float2(818.0, 502.0), float2(838.0, 506.0), float2(858.0, 509.0), float2(878.0, 512.0), float2(898.0, 514.0), float2(918.0, 517.0), float2(938.0, 520.0), float2(958.0, 522.0), float2(978.0, 524.0), float2(998.0, 526.0), float2(1018.0, 528.0), float2(1038.0, 530.0), float2(1058.0, 532.0), float2(1074.0, 534.0) };
            for (int i = 0; i < 37; ++i) for (int j = 0; j < 4; ++j) {          // drawn round, not from corner to corner
                const float u = float(j + 1) / 4.0;
                const float2 a = inked[max(i - 1, 0)], b = inked[i], e = inked[i + 1], g = inked[min(i + 2, 37)];
                const float2 sheet = 0.5 * (2.0 * b + (e - a) * u + (2.0 * a - 5.0 * b + 4.0 * e - g) * u * u + (3.0 * b - a - 3.0 * e + g) * u * u * u);
                const float2 here = ((float2(640.0, 500.0) + sheet / 3.0 - mid) / w + float2(0.5, 0.28125)) * 1920.0;
                if (i + j > 0) d = min(d, piece(s, last, here).x);
                last = here;
            }
            c += p.ink * lineOf(d, 1.7, float3(1.0, 0.24, 0.06), 1.3, 20.0);
        }

        // Upward is now the price of one step.
        if (p.line > 0.0) c += priceLine(q, kBase, kEvPx, 1.0, 1250.0 * saturate(p.line), 1.0, zoom);
        const float3 hot = float3(1.0, 0.24, 0.03), cool = float3(0.8, 0.06, 0.004);
        const float mean = 0.1034 * kEvPx;
        if (p.fires > 0.0) c += p.fires * column(q, -70.0, 110.0, kBase, mean, p.t, hot, cool, zoom);
        if (p.level > 0.0) c += p.level * float3(1.0, 0.50, 0.20) * 0.9 * smoothstep(1.1 * fine, 0.3 * fine, abs(up - mean)) * dash(q.x, 10.0, 5.0) * smoothstep(-90.0, -86.0, q.x) * smoothstep(152.0, 146.0, q.x);
        const float3 mark = float3(25.0, 461.0, 1000.0);           // 25 THz: one step costs just the iron's 0.1034 eV
        for (int k = 0; k < 3; ++k) {
            const float ff = mark[k], x = xOf(ff), h = ff * kEvPerTHz * kEvPx, m = p.marks[k];
            if (m <= 0.0) continue;
            const float3 tone = pure(ff) * 1.1 + float3(0.62, 0.15, 0.07) * step(ff, 395.0) + kLilac * step(800.0, ff);
            // what one step of this colour costs: a post up to the line, and from there a level to the iron's fire
            const float to = h * saturate(2.0 * m), back = lerp(x, -70.0, saturate(2.0 * m - 1.0));
            c += tone * 0.75 * smoothstep(1.7 * fine, 0.5 * fine, abs(q.x - x)) * smoothstep(-1.0, 1.0, up) * smoothstep(to + 1.0, to - 1.0, up);
            c += tone * 0.55 * smoothstep(1.4 * fine, 0.4 * fine, abs(up - h)) * dash(q.x, 14.0, 7.0) * step(q.x, x) * smoothstep(back - 1.0, back + 1.0, q.x) * step(0.5, m);
            const float r = length(float2(q.x - x, up - h));
            c += tone * smoothstep(0.4, 0.5, m) * (1.6 * smoothstep(5.6, 4.4, r) + 0.4 * exp(-r / 12.0));
        }
        if (p.pays > 0.0) {                                       // infrared, about three times a second
            const float x = xOf(25.0), h = 25.0 * kEvPerTHz * kEvPx;
            for (int k = 0; k < 4; ++k) {
                const float per = 1.35, ph = p.t / per + 0.25 * float(k) + 0.1 * hash1(float2(float(k), 0.0), 431u), n = floor(ph), a = (ph - n) * per;
                const float from = lerp(-50.0, 90.0, hash1(float2(float(k), n), 432u)), side = hash1(float2(float(k), n), 433u);
                c += p.pays * oneEmber(q, from, kBase, h + 2.0, a / 0.36, hot);
                c += p.pays * along(q, from, x, kBase - h, (a - 0.18) / 0.22, float3(1.0, 0.42, 0.14));
                const float age = a - 0.40;
                if (age > 0.0) c += p.pays * bead(q, float2(x + (30.0 + 60.0 * side) * age, kBase - h - 120.0 * age - 60.0 * age * age), 5.0, 330.0, smoothstep(0.0, 0.05, age) * smoothstep(0.93, 0.4, age));
            }
        }
        if (p.lucky > 0.0) {
            const float x = xOf(461.0), h = 461.0 * kEvPerTHz * kEvPx;
            c += oneEmber(q, 24.0, kBase, h + 3.0, 0.5 * p.lucky, hot + 0.2);
            c += along(q, 24.0, x, kBase - h, p.lucky - 1.0, float3(1.0, 0.36, 0.16));
            const float age = p.lucky - 2.0;
            if (age > 0.0) c += bead(q, float2(x + 40.0 * age, kBase - h - 95.0 * age - 60.0 * age * age), 9.0, 461.0, 1.4 * smoothstep(0.0, 0.08, age) * smoothstep(2.0, 1.1, age));
        }
        return float4(lerp(colour.rgb, c + colour.rgb * step(0.99999, p.on), p.on), 1.0);
    }
};
