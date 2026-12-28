#include "night.slang"

// Scenes 2 and 3: the bar is an axis; its light sorts itself into a hump; the hump slides; the old curve climbs for ever.
struct Hump : IFrameEffect {
    struct Params {
        Tex2D bar;
        Sampler smooth;
        float t;
        float melt;      // 0 the painted bar, 1 the axis
        float dark;      // how much of the night is there
        float ready;     // the bar's own light, until the axis is only a line
        float2 axis;     // y of the axis; how much of it is drawn
        float wave;      // light as a wave that shakes faster to the right
        float band;      // the colours an eye can see
        float hump;      // 0 the wave's own height, 1 the hump
        float3 body;     // kelvin; the unit (what height the crest of 1,200 K has, in pixels); strength
        float ghost;     // the first hump, left as a line
        float4 glass;    // x, y, radius, strength
        float cold;      // the light beyond violet
        float3 disc;     // x, y, radius of the body's own colour
        float4 old;      // the old curve: strength, how far it is drawn (THz), strip, lines
        float flood;     // it floods the picture
        float off;       // 1: this picture is over
        float3 pull;     // unit of the old curve's height, and the ghost of the true one in it; x of the spark
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.off > 0.5) return colour;
        const float2 q = at.uv * float2(1920.0, 1080.0);
        const float f = thz(q.x), y0 = p.axis.x;
        float3 c = night(q, p.t) * p.dark;
        const float inside = smoothstep(kX0 - 2.0, kX0 + 2.0, q.x) * smoothstep(1790.0, 1730.0, q.x);

        // The band of colours: columns of light that stand on the axis and fade upward.
        const float up = y0 - q.y;
        if (p.band > 0.0) {
            const float3 v = pure(f);
            const float strand = 0.75 + 0.5 * vnoise(float2(q.x * 0.35, p.t * 0.5 + q.y * 0.002), 311u);
            c += v * p.band * inside * (up > 0.0 ? 0.045 * exp(-up / 240.0) * strand + 0.10 * exp(-up / 26.0) : 0.0);
            c += v * p.band * 1.5 * smoothstep(5.0, 3.6, abs(up + 9.0));
        }

        // Light as a wave: one line, slow at the left, fast at the right.
        const float T = p.body.x, unit = p.body.y;
        const float h = glow(max(f, 0.01), T) * unit;                      // the hump's height here
        const float h2 = glow(max(f + 0.5, 0.01), T) * unit;
        const float slope = (h2 - h) / 0.64;
        if (p.wave > 0.0 && inside > 0.0) {
            const float far = max(f, 0.0) / 1250.0;
            const float env = lerp(150.0 * smoothstep(0.0, 0.12, far) * smoothstep(1.0, 0.94, far), 0.5 * h, p.hump);
            const float mid = lerp(330.0, 0.5 * h, p.hump);
            const float ph = 6.2832 * (2.2 * far + 30.0 * far * far);
            const float dph = 6.2832 * (2.2 + 60.0 * far) / 1600.0;
            const float a = ph - p.t * (2.5 + 9.0 * far);
            const float yy = mid + env * sin(a), g = env * cos(a) * dph;
            const float d = (up - yy) / sqrt(1.0 + g * g);
            // where it shakes too fast to follow, it is a veil
            const float fine = saturate(dph * 1.6);
            const float3 k = tint(f) * 1.6 + 0.10 * kGold;
            c += p.wave * inside * lineOf(d, 1.3, k, 1.1, 9.0) * lerp(1.0, 0.55, fine) * exp(-max(abs(up - mid) - env, 0.0) / 14.0);
        }

        // The hump: its light under a bright edge.
        if (p.hump > 0.0) {
            const float d = (up - h) / sqrt(1.0 + slope * slope), far = humpFar(q, y0, T, unit, 1.0);
            const float part = saturate(up / max(h, 1.0));
            const float strand = 0.55 + 0.9 * vnoise(float2(q.x * 0.22, p.t * 0.9 - q.y * 0.004), 321u) * vnoise(float2(q.x * 0.05 + 4.0, p.t * 0.4), 322u);
            const float under = smoothstep(0.8, -0.8, d) * step(0.0, up);
            const float seen = smoothstep(395.0, 415.0, f) * smoothstep(800.0, 770.0, f);
            float3 fill = pure(f) * (0.16 + 0.75 * part * part) + kEmber * (1.0 - smoothstep(395.0, 425.0, f)) * (0.55 + 1.5 * part * part)
                        + kLilac * smoothstep(770.0, 805.0, f) * (0.03 + 0.16 * p.cold * (0.35 + part * part));
            c += p.hump * inside * under * fill * strand;
            const float3 edge = lerp(lerp(float3(0.62, 0.15, 0.07), pure(f) * 1.1 + 0.30, seen), kLilac * 1.15, smoothstep(770.0, 805.0, f));
            const float strong = lerp(0.62, 1.0, seen) + p.cold * smoothstep(770.0, 830.0, f) * 0.8;
            c += p.hump * p.body.z * inside * smoothstep(0.35, 2.5, h) * lineOf(far, 1.6, edge, strong, 26.0);
        }
        if (p.ghost > 0.0) {
            const float g = glow(max(f, 0.01), 1200.0) * p.pull.y, g2 = glow(max(f + 0.5, 0.01), 1200.0) * p.pull.y;
            const float s = (g2 - g) / 0.64;
            c += p.ghost * inside * smoothstep(0.3, 1.5, g) * lineOf(humpFar(q, y0, 1200.0, p.pull.y, 1.0), 1.1, float3(1.0, 0.13, 0.02), 0.9, 12.0);
            c += p.ghost * inside * step(0.0, up) * smoothstep(1.0, -1.0, up - g) * float3(0.30, 0.022, 0.002) * (0.10 + 0.45 * pow(saturate(up / max(g, 1.0)), 2.0)) * (0.5 + vnoise(float2(q.x * 0.22, p.t * 0.9 - q.y * 0.004), 321u));
        }

        // The old theory: equal share times more and more ways to shake.
        if (p.old.x > 0.0 && f > 0.0) {
            const float o = glow(f, 1200.0, 0.0) * p.pull.x;
            float d = 1e6;
            static const float k[11] = { -80.0, -40.0, -18.0, -7.0, -2.0, 0.0, 2.0, 7.0, 18.0, 40.0, 80.0 };
            float2 last = 0.0;
            for (int i = 0; i < 11; ++i) {
                const float ff = clamp(f + k[i] / kPerTHz, 0.0, p.old.y);
                const float2 here = float2(xOf(ff), y0 - glow(ff, 1200.0, 0.0) * p.pull.x);
                if (i > 0) d = min(d, piece(q, last, here).x);
                last = here;
            }
            const float on = smoothstep(p.old.y + 1.0, p.old.y - 1.0, f) * p.old.x;
            const float3 blue = float3(0.30, 0.44, 1.0);
            c += p.old.x * lineOf(d, 1.8, blue + 0.18, 1.7, 46.0);
            c += on * smoothstep(1.0, -1.0, up - o) * step(0.0, up) * blue * (0.05 + 0.55 * pow(saturate(up / 900.0), 2.0)) * (0.7 + 0.6 * vnoise(float2(q.x * 0.2, p.t * 1.5 - q.y * 0.004), 331u));
            const float2 tip = float2(xOf(p.old.y), y0 - glow(p.old.y, 1200.0, 0.0) * p.pull.x);
            c += p.old.x * blue * (5.0 * exp(-length(q - tip) / 7.0) + 0.5 * exp(-length(q - tip) / 60.0)) * step(p.old.y, 1249.0);
        }
        if (p.pull.z > 0.0) {
            const float g = length((q - float2(xOf(74.0), y0 - 3.0)) / float2(2.2, 1.0));
            c += p.pull.z * (float3(1.0, 0.20, 0.03) * (2.0 * exp(-g * g / 12.0) + 0.5 * exp(-g / 16.0)));
        }
        // Below: every way to shake has the same share of the heat; the ways are crowded to the right.
        if (p.old.z > 0.0) {
            const float base = 960.0, share = 84.0, v = base - q.y;
            const float open = smoothstep(kX0, kX0 + 60.0, 1760.0 * p.old.z + 260.0 - q.x) * inside;
            c += open * lineOf(v, 1.0, kGold, 0.55, 8.0);
            const float level = smoothstep(share + 1.0, share - 1.0, v) * step(0.0, v);
            c += open * level * float3(1.0, 0.20, 0.03) * (0.05 + 0.10 * saturate(v / share)) * (1.0 - 0.6 * p.old.w);
            c += open * lineOf(v - share, 1.2, float3(1.0, 0.42, 0.12), 0.8, 14.0);
            const float n = 400.0 * pow(max(f, 0.0) / 1250.0, 3.0), k = floor(n + 0.5);
            const float per = 1200.0 * pow(max(f, 1.0) / 1250.0, 2.0) / 1250.0 / kPerTHz;             // lines a pixel
            const float x = xOf(1250.0 * pow(max(k, 0.5) / 400.0, 1.0 / 3.0));
            const float come = smoothstep(0.0, 0.10, p.old.w * 1.25 - q.x / 1920.0 * 1.1);
            const float ln = k >= 1.0 ? smoothstep(1.3, 0.2, abs(q.x - x)) : 0.0;
            c += open * come * step(0.0, v) * smoothstep(share, share - 2.0, v) * lerp(ln, saturate(per * 1.4), saturate(per * 3.0 - 0.6)) * float3(1.0, 0.45, 0.16) * 0.75;
        }

        // The axis, or the bar it was.
        if (p.melt < 1.0) {
            const float m = saturate(p.melt), e = m * m * (3.0 - 2.0 * m);
            const float2 mid = lerp(float2(925.0, 593.0), float2(960.0, y0), e), half = lerp(float2(888.0, 131.0), float2(800.0, 1.6), float2(e, 1.0 - (1.0 - e) * (1.0 - e) * (1.0 - e)));
            const float2 r = (q - mid) / half;
            const float round_ = min(half.y * 0.98, lerp(46.0, 6.0, smoothstep(0.0, 0.5, m)));
            const float edge = box(q - mid, half - round_) - round_;
            // the bar keeps the painting it was in the scene before; the last of the anvil and the tongs goes into the dark round it
            const float2 old = lerp(q, float2(925.0, 593.0) + clamp(r, -1.5, 1.5) * float2(888.0, 131.0), smoothstep(0.0, 0.02, m));
            const float2 world = float2(497.5, 590.0) + (old / float2(1920.0, 1080.0) - 0.5) * float2(226.0, 127.125);
            const float3 paint = linear(smooth_(p.bar, p.smooth, clamp((world - float2(370.0, 524.0)) * 6.0, 0.0, 1536.0), 0.0, float2(1536.0, 864.0), float2(1536.0, 864.0)).rgb);
            const float v = saturate(1.05 * encoded(paint).g + 0.15 * (encoded(paint).r - 0.5));
            const float clean = smoothstep(0.05, 0.6, m), lit = saturate(lerp(v, 0.62 + 0.25 * saturate(1.0 - r.y * r.y), clean));
            const float3 iron = float3(1.0, 0.0742, 0.0) * (0.62 + 2.4 * lit * lit) + float3(0.5, 0.30, 0.06) * lit * lit * lit * lit * lit * 1.3;
            const float pulse = lerp(0.92 + 0.16 * fbm(world * 0.03 + float2(p.t * 0.23, -p.t * 0.17), 31u), 1.0, clean);
            const float rest = 1.0 - smoothstep(0.02, 0.30, m);
            if (rest > 0.0) c += linear(smooth_(p.bar, p.smooth, clamp((float2(497.5, 590.0) + ((q - mid + float2(925.0, 593.0)) / float2(1920.0, 1080.0) - 0.5) * float2(226.0, 127.125) - float2(370.0, 524.0)) * 6.0, 0.0, 1536.0),
                                                       0.0, float2(1536.0, 864.0), float2(1536.0, 864.0)).rgb) * rest * 0.55 * exp(-max(edge - 8.0, 0.0) / 93.0) * smoothstep(-1.2, 1.2, edge);
            c += iron * pulse * smoothstep(1.2, -1.2, edge) * p.ready;
            c += float3(1.0, 0.085, 0.006) * p.ready * lerp(0.45, 1.0, smoothstep(0.0, 0.4, m)) * (0.10 * exp(-max(edge, 0.0) / 60.0) + 0.05 * exp(-max(edge, 0.0) / 220.0));
        }
        const float ax = smoothstep(kX0 - 34.0, kX0 + 22.0, q.x) * smoothstep(1794.0, 1738.0, q.x);
        c += ax * p.axis.y * lineOf(up, 1.3, lerp(float3(1.0, 0.30, 0.09), kGold, 0.35), 1.15, 18.0);

        // The body itself: one disc in its own colour.
        if (p.disc.z > 0.0) {
            const float d = length(q - p.disc.xy) - p.disc.z;
            const float bright = lerp(0.85, 3.2, saturate(log2(T / 1100.0) / 2.3));
            const float limb = sqrt(saturate(1.0 - pow(length(q - p.disc.xy) / p.disc.z, 2.0)));
            c += body(T) * bright * (0.62 + 0.38 * limb) * smoothstep(0.9, -0.9, d);
            c += body(T) * bright * 0.09 * exp(-max(d, 0.0) / (p.disc.z * 0.42)) * step(0.0, d + 1.0);
        }

        // The round glass: what is a thousand times too small to see.
        if (p.glass.w > 0.0) {
            const float2 g = q - p.glass.xy; const float r = length(g), R = p.glass.z;
            if (r < R + 30.0) {
                const float big = 1000.0, hh = h * big, s2 = slope * big;
                float3 k = night(q, p.t) * 0.55 * p.dark;
                const float d = (up - hh) / sqrt(1.0 + s2 * s2);
                const float seen = smoothstep(398.0, 408.0, f), part = saturate(up / clamp(hh, 1.0, 260.0));
                const float strand = 0.7 + 0.6 * vnoise(float2(q.x * 0.22, p.t * 0.9 - q.y * 0.004), 321u);
                k += smoothstep(0.8, -0.8, d) * step(0.0, up) * (pure(f) * (0.30 + 0.75 * part) * strand + kEmber * (1.0 - seen) * 0.8);
                k += smoothstep(0.5, 3.0, hh) * lineOf(d, 1.6, lerp(float3(0.9, 0.12, 0.05), pure(f) * 1.2 + 0.25, seen), 1.0, 22.0) * lerp(0.4, 1.0, seen);
                k += lineOf(up, 1.3, lerp(float3(1.0, 0.30, 0.09), kGold, 0.35), 1.15, 18.0);
                k += pure(f) * 1.5 * smoothstep(5.0, 3.6, abs(up + 9.0));
                k *= 1.0 + 0.10 * smoothstep(0.75, 1.0, r / R);
                const float in = smoothstep(R + 0.8, R - 0.8, r) * p.glass.w;
                c = lerp(c, k, in);
                const float shine = 0.55 + 0.45 * dot(normalize(g + 1e-4), normalize(float2(-0.6, -0.8)));
                c += p.glass.w * lineOf(r - R, 1.6, kGold, 0.35 + 1.0 * shine * shine, 7.0);
                c += p.glass.w * 0.05 * smoothstep(R, R - 26.0, r) * smoothstep(R - 60.0, R - 6.0, r) * shine * kPaper;
            }
        }
        if (p.flood > 0.0) {
            const float wall = smoothstep(1.0, 0.0, (1.0 - q.x / 1920.0) / max(1.7 * p.flood, 1e-3) + 0.35 * (fbm(q * 0.004 + float2(p.t * 0.8, 0.0), 341u) - 0.5));
            c = lerp(c, float3(0.42, 0.58, 1.0) * (1.0 + 3.5 * p.flood), saturate(wall * p.flood * 1.6));
        }
        return float4(c + colour.rgb, 1.0);
    }
};
