#include "large.slang"

// 4. Planck's steps: the sheet's curve, two panels with one colour axis, the bending, and the price line over a fire.
struct Steps : IFrameEffect {
    struct Params {
        float t, on;
        float3 view;        // middle x, y, width of what is seen of the large picture
        float2 paper;       // the curve still in ink on the sheet: 1 to 0; the dive it is seen in
        float ink;          // how strong the curve is
        float axis;         // y of the upper axis
        float upper;        // the upper panel
        float unit;         // pixels for the crest of the true glow
        float step;         // h' / h
        float curve;        // the glow with these steps
        float measured;     // the ember line that waits
        float base, ev;     // the lower panel: its floor, pixels an electron volt
        float floor_;       // its axis is drawn
        float ladders, line;
        float fires, pays; float hush;
        float lucky;        // the one ember in a hundred million, 0 to 1 its leap; above 1 the bead it pays for
        float3 marks;       // the posts at infrared, red, ultraviolet
        float level;        // the mean height of a leap, as a line
        float meet;         // the moment the two curves are one
    };
    static float paperCurve(float f) { return glow(max(f, 0.01), 1200.0); }

    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.002) return colour;
        const float2 s = at.uv * float2(1920.0, 1080.0);
        const float2 q = p.view.xy + (at.uv - 0.5) * float2(p.view.z, p.view.z * 0.5625);
        const float f = thz(q.x), zoom = 1920.0 / p.view.z;
        float3 c = night(q, p.t);
        const float inside = smoothstep(kX0 - 2.0, kX0 + 2.0, q.x) * smoothstep(1790.0, 1730.0, q.x);
        const float up = p.axis - q.y;

        // The upper panel.
        if (p.upper > 0.0) {
            const float3 v = pure(f);
            c += p.upper * v * inside * (up > 0.0 ? 0.040 * exp(-up / 240.0) + 0.10 * exp(-up / 26.0) : 0.0);
            c += p.upper * v * 1.5 * smoothstep(5.0, 3.6, abs(up + 9.0));
            const float ax = smoothstep(kX0 - 34.0, kX0 + 22.0, q.x) * smoothstep(1794.0, 1738.0, q.x);
            c += p.upper * ax * lineOf(up, 1.3, lerp(float3(1.0, 0.30, 0.09), kGold, 0.35), 1.0, 18.0);
        }
        if (p.curve > 0.0) {
            const float h = glow(max(f, 0.01), 1200.0, p.step) * p.unit;
            const float far = humpFar(q, p.axis, 1200.0, p.unit, p.step);
            const float part = saturate(up / clamp(h, 1.0, 560.0));
            const float strand = 0.55 + 0.9 * vnoise(float2(q.x * 0.22, p.t * 0.9 - q.y * 0.004), 321u) * vnoise(float2(q.x * 0.05 + 4.0, p.t * 0.4), 322u);
            const float seen = smoothstep(395.0, 415.0, f) * smoothstep(800.0, 770.0, f), uv = smoothstep(770.0, 805.0, f);
            const float3 fill = pure(f) * (0.10 + 0.60 * part * part) + float3(0.10, 0.020, 0.012) * (1.0 - smoothstep(395.0, 425.0, f)) * (0.5 + 1.5 * part * part) + kLilac * uv * (0.03 + 0.10 * part * part);
            c += p.curve * inside * smoothstep(0.8, -0.8, up - h) * step(0.0, up) * fill * strand;
            const float3 edge = lerp(lerp(float3(1.0, 0.30, 0.12), pure(f) * 1.1 + 0.32, seen), kLilac * 1.15, uv);
            c += p.curve * inside * lineOf(far, 1.8, edge, 1.35, 30.0);
        }
        if (p.measured > 0.0) {
            const float g = glow(max(f, 0.01), 1200.0) * p.unit;
            c += p.measured * inside * smoothstep(0.2, 1.2, g) * lineOf(humpFar(q, p.axis, 1200.0, p.unit, 1.0), 1.3, float3(1.0, 0.13, 0.02), 1.1 + 2.2 * p.meet, 14.0 + 40.0 * p.meet);
            c += p.measured * inside * step(0.0, up) * smoothstep(1.0, -1.0, up - g) * float3(0.30, 0.022, 0.002) * (0.10 + 0.45 * pow(saturate(up / max(g, 1.0)), 2.0)) * (0.8 + 1.4 * p.meet);
        }
        // The sheet's curve on its way from ink to light.
        if (p.ink > 0.0) {
            const float w = 1536.0 * exp(p.paper.y * log(330.0 / 1536.0));
            const float away = (1.0 - w / 1536.0) / (1.0 - 330.0 / 1536.0);
            const float2 mid = lerp(float2(768.0, 432.0), float2(878.0, 668.0), away);
            float d = 1e6; float2 last = 0.0;
            // the ink as it lies on the painted sheet
            static const float2 inked[38] = { float2(338.0, 539.0), float2(358.0, 539.0), float2(378.0, 533.0), float2(398.0, 518.0), float2(418.0, 495.0), float2(438.0, 466.0), float2(458.0, 440.0), float2(478.0, 419.0), float2(498.0, 404.0), float2(518.0, 397.0), float2(538.0, 396.0), float2(558.0, 400.0), float2(578.0, 407.0), float2(598.0, 417.0), float2(618.0, 427.0), float2(638.0, 438.0), float2(658.0, 448.0), float2(678.0, 457.0), float2(698.0, 466.0), float2(718.0, 473.0), float2(738.0, 480.0), float2(758.0, 487.0), float2(778.0, 493.0), float2(798.0, 498.0), float2(818.0, 502.0), float2(838.0, 506.0), float2(858.0, 509.0), float2(878.0, 512.0), float2(898.0, 514.0), float2(918.0, 517.0), float2(938.0, 520.0), float2(958.0, 522.0), float2(978.0, 524.0), float2(998.0, 526.0), float2(1018.0, 528.0), float2(1038.0, 530.0), float2(1058.0, 532.0), float2(1074.0, 534.0) };
            for (int i = 0; i < 38; ++i) {
                const float ff = 300.0 * pow(float(i) / 37.0, 1.25);
                const float2 sheet = inked[i];
                const float2 screen = ((float2(640.0, 500.0) + sheet / 3.0 - mid) / w + float2(0.5, 0.28125)) * 1920.0;
                const float2 here = lerp(float2(xOf(ff), p.axis - p.unit * paperCurve(ff)), screen, p.paper.x);
                if (i > 0) d = min(d, piece(s, last, here).x);
                last = here;
            }
            c += p.ink * lineOf(d, 1.7, float3(1.0, 0.24, 0.06), 1.3, 20.0);
        }

        // The lower panel.
        const float v = p.base - q.y;
        if (p.floor_ > 0.0) {
            const float ax = smoothstep(kX0 - 34.0, kX0 + 22.0, q.x) * smoothstep(1794.0, 1738.0, q.x);
            c += p.floor_ * ax * lineOf(v, 1.2, lerp(float3(1.0, 0.30, 0.09), kGold, 0.4), 0.8, 14.0);
            c += p.floor_ * pure(f) * 1.5 * smoothstep(5.0, 3.6, abs(v + 9.0));
            c += p.floor_ * inside * pure(f) * (v > 0.0 ? 0.07 * exp(-v / 30.0) : 0.0);
        }
        if (p.ladders > 0.0) {
            static const float at5[5] = { 100.0, 250.0, 461.0, 750.0, 1000.0 };
            const float top = 5.2 * p.ev;
            for (int k = 0; k < 5; ++k) {
                const float x = xOf(at5[k]), rung = at5[k] * kEvPerTHz * p.ev * p.step;
                const float a = abs(q.x - x);
                if (a > 60.0) continue;
                const float3 tone = pure(at5[k]) * 1.1 + float3(0.62, 0.15, 0.07) * step(at5[k], 395.0) + kLilac * step(800.0, at5[k]);
                const float grow = saturate(p.ladders * 1.6 - 0.12 * float(k)), reach = top * grow;
                const float in = smoothstep(0.0, 1.0, v) * smoothstep(reach + 1.0, reach - 1.0, v);
                c += in * tone * 0.42 * smoothstep(1.4, 0.3, abs(a - 27.0));
                const float to = abs(v - rung * floor(v / max(rung, 1e-3) + 0.5));
                const float clear = resolved(rung, 1.0 / zoom * 1.4);
                const float line = smoothstep(1.7, 0.4, to) * step(0.5 * rung, v);
                c += in * tone * smoothstep(27.6, 26.0, a) * lerp(0.42, line * 1.0, clear);
                c += in * tone * smoothstep(27.6, 26.0, a) * clear * step(v, rung) * step(0.0, v) * 0.13;    // the first step
            }
        }
        if (p.line > 0.0) c += priceLine(q, p.base, p.ev, p.step, 1250.0 * saturate(p.line), 1.0, zoom);
        if (p.fires > 0.0) c += fire(q, p.base, 0.1034 * p.ev, p.t, float3(1.0, 0.24, 0.03), float3(0.8, 0.06, 0.004), p.ev, p.pays, p.hush) * p.fires;

        if (p.level > 0.0) c += p.level * float3(1.0, 0.50, 0.20) * 0.8 * smoothstep(1.1, 0.3, abs(v - 0.1034 * p.ev)) * dash(q.x, 10.0, 5.0) * smoothstep(kX0 - 44.0, kX0 - 42.0, q.x) * smoothstep(1240.0, 300.0, q.x);
        // Posts from the floor up to the line: what one step of this colour costs.
        const float3 mark = float3(70.5, 461.0, 1000.0);
        for (int k = 0; k < 3; ++k) {
            const float ff = mark[k], x = xOf(ff), h = ff * kEvPerTHz * p.ev;
            const float m = p.marks[k];
            if (m <= 0.0) continue;
            const float3 tone = pure(ff) * 1.1 + float3(0.62, 0.15, 0.07) * step(ff, 395.0) + kLilac * step(800.0, ff);
            const float to = h * saturate(m);
            c += tone * 0.55 * smoothstep(1.5 , 0.4, abs(q.x - x)) * dash(v, 14.0, 7.0) * smoothstep(-1.0, 1.0, v) * smoothstep(to + 1.0, to - 1.0, v);
            const float r = length(float2(q.x - x, v - h));
            c += tone * smoothstep(0.9, 1.0, m) * (1.6 * smoothstep(5.6, 4.4, r) + 0.4 * exp(-r / 12.0));
        }
        // The one that pays for red.
        if (p.lucky > 0.0) {
            const float x = xOf(461.0) + 13.0, h = 461.0 * kEvPerTHz * p.ev + 5.0;
            const float s1 = min(p.lucky, 2.0) * 0.5;
            if (p.lucky < 2.0) {
                const float e = h * 4.0 * s1 * (1.0 - s1), vel = 4.0 * h * (1.0 - 2.0 * s1);
                const float len = min(abs(vel) * 0.03, 22.0);
                const float far = length(float2(q.x - x, max(abs(v - e + 0.5 * sign(vel) * len) - 0.5 * len, 0.0)));
                c += float3(1.0, 0.30, 0.05) * (2.6 * exp(-far * far / 2.6) + 0.30 * exp(-far / 9.0)) * smoothstep(2.0, 1.7, p.lucky);
            }
            const float age = p.lucky - 1.0;
            if (age > 0.0) c += bead(q, float2(x + 40.0 * age, p.base - h - 95.0 * age - 60.0 * age * age), 7.0, 461.0, smoothstep(0.0, 0.08, age) * smoothstep(3.0, 1.6, age));
        }
        return float4(lerp(colour.rgb, c + colour.rgb * step(0.98, p.on), p.on), 1.0);
    }
};
