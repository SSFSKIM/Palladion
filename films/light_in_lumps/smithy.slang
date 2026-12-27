#include "paint.slang"

static const float2 kFull = float2(1536.0, 864.0);

// The smithy: drawings of the smith and of the girl over one painted room, in the light of the iron and of the day.
// Lengths are pixels of the paintings, 1536 by 864.
struct Smithy : IFrameEffect {
    struct Params {
        Tex2D smith, girl, room, light, far0, far1, far2, near0, near1;
        Sampler smooth;
        float3 view;                 // middle x, y and width of what is seen
        [Range(0, 40)] float man;       // which drawing of him
        [Range(-1, 40)] float child; // of her, -1 none
        float3 walk;                 // her drawing moved by x, y, and enlarged about her feet
        float iron, day;             // how strong either light is
        float close;                 // 0: drawings over the room; 1: the one picture for going near
        float t;                     // seconds, for all that drifts
        float blow;                  // seconds since the last blow
        float strike;                // which blow, so that no two throw the same sparks
        float sink;                  // the room goes into the dark behind the bar
        float temper;                // 0 as painted, 1 the iron's own colour
    };

    static float4 cellOf(Tex2D t, Sampler s, float2 px, float n, float2 cell, float2 grid) {
        const float k = floor(n + 0.5);
        return cubic(t, s, px, float2(fmod(k, grid.x), floor(k / grid.x)) * cell, cell, cell * grid);
    }
    // A chest that fills: what is above the middle rises, and more so the higher; nothing at the rim.
    static float2 breath(float2 b, float2 mid, float2 size, float phase, float by) {
        const float2 r = (b - mid) / size;
        const float in = sin(phase) + 0.25 * sin(2.0 * phase + 0.6);
        return float2(-0.35 * r.x, 1.0) * by * in * smoothstep(1.0, 0.25, length(r)) ;
    }
    static float3 under(float3 a, float4 b) { return lerp(a, b.rgb, b.a); }

    // Glowing iron at 1,200 K: orange-red, a little yellower only where it burns the eye out.
    static float3 hot(float v) {
        const float3 c = float3(1.0, 0.0742, 0.0);   // #FF4D00
        return c * (0.62 + 2.4 * v * v) + float3(0.5, 0.30, 0.06) * pow(v, 5.0) * 1.3;
    }

    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float w = p.view.z;
        const float2 u = (at.uv - 0.5) * float2(w, w * kFull.y / kFull.x);
        float2 q = p.view.xy + u;                                      // on the plane of the bar
        // hot air over the bar bends what is behind it
        const float over = smoothstep(150.0, 0.0, abs(q.x - 497.0)) * smoothstep(585.0, 560.0, q.y) * smoothstep(330.0, 540.0, q.y) * p.iron;
        const float2 shim = (float2(vnoise(float2(q.x * 0.05, q.y * 0.045 + p.t * 5.0), 11u), vnoise(float2(q.x * 0.05 + 9.0, q.y * 0.045 + p.t * 5.0), 12u)) - 0.5) * 3.2 * over;
        const float2 b = q + shim;

        const float4 aux = p.light.SampleLevel(p.smooth, b / kFull, 0.0);
        // leaves and grass beyond the door stir
        const float leafy = aux.g * smoothstep(1400.0, 1230.0, b.x) * smoothstep(400.0, 300.0, b.y);
        const float2 sway = float2(vnoise(float2(b.x * 0.012 - p.t * 0.35, b.y * 0.012 + p.t * 0.2), 21u) - 0.5, vnoise(float2(b.y * 0.014 + p.t * 0.3, b.x * 0.012), 22u) - 0.5) * 7.0 * leafy;
        float3 c;
        float girlHere = 0.0;
        if (p.close < 0.5) {
            c = cubic(p.room, p.smooth, b + sway, 0.0, kFull, kFull).rgb;
            // He is as broad standing up as he is leaning: these drawings were made too thin.
            const float thin = (p.man > 7.5 && p.man < 17.5) || (p.man > 27.5 && p.man < 32.5) ? 0.12 : (p.man > 6.5 && p.man < 19.5) || (p.man > 25.5 && p.man < 32.5) ? 0.06 : 0.0;
            const float girth = -(b.x - 440.0) * thin * smoothstep(350.0, 190.0, abs(b.x - 440.0)) * smoothstep(588.0, 490.0, b.y) * smoothstep(120.0, 230.0, b.y);
            float4 m = cellOf(p.smith, p.smooth, min(b + float2(girth, 0.0) + breath(b, float2(440.0, 250.0), float2(330.0, 330.0), p.t * 1.55, 2.6), float2(1023.0, 864.0)), p.man, float2(1024.0, 864.0), float2(8.0, 5.0));
            if (p.man > 6.5 && p.man < 18.5) {                        // the arm he wipes is skin in the iron's light, not metal
                const float top = max(m.r, max(m.g, m.b)), pale = smoothstep(0.62, 0.38, (m.r - m.b) / max(top, 0.01)) * smoothstep(0.35, 0.6, top) * smoothstep(210.0, 235.0, b.y) * smoothstep(400.0, 370.0, b.y);
                m.rgb *= lerp(float3(1.0), float3(0.98, 0.70, 0.46), pale);
            }
            c = lerp(c, m.rgb, m.a * step(b.x, 1022.0));
            if (p.child > -0.5) {
                const bool far = p.child < 1.5 || p.child > 23.5;                // still in the yard: the wall hides her
                const float2 foot = float2(1346.0, 572.0);
                const float2 g = foot + (b - foot - p.walk.xy) / p.walk.z - float2(640.0, 0.0);
                if (g.x > 1.0 && g.x < 895.0 && g.y > 1.0) {
                    float4 k = cellOf(p.girl, p.smooth, g + (!far ? breath(b, float2(960.0, 480.0), float2(170.0, 170.0), p.t * 2.3, 1.5) : float2(0.0)), p.child, float2(896.0, 864.0), float2(8.0, 4.0));
                    if (far) k.a *= smoothstep(0.4, 0.6, aux.g);
                    if (far) c *= 1.0 - 0.60 * smoothstep(0.4, 0.6, aux.g) * exp(-dot((b - foot - p.walk.xy - float2(2.0, 17.0 * p.walk.z)) / float2(30.0, 6.0), (b - foot - p.walk.xy - float2(2.0, 17.0 * p.walk.z)) / float2(30.0, 6.0)));
                    c = under(c, k); girlHere = k.a;
                }
            }
        } else {
            // Going near: the pail and she stand nearer to us than the anvil, so they pass us sooner.
            const float2 first = 0.5 * kFull;
            const float gone = 1.0 - w / kFull.x, depth = 0.90;
            const float2 screen = u / w * kFull.x;
            const float2 n = first + (p.view.xy - first + screen * (depth - gone)) / depth;
            const float2 r1 = float2(330.0, 440.0), e1 = float2(700.0, 393.75), r2 = float2(370.0, 524.0), e2 = float2(256.0, 144.0);
            c = cubic(p.far0, p.smooth, b, 0.0, kFull, kFull).rgb;
            const float2 f1 = (b - r1) / e1, f2 = (b - r2) / e2;
            const float in1 = smoothstep(1300.0, 900.0, w) * smoothstep(0.0, 0.06, f1.x) * smoothstep(1.0, 0.94, f1.x) * smoothstep(0.0, 0.08, f1.y) * smoothstep(1.02, 0.95, f1.y);
            if (in1 > 0.0) c = lerp(c, cubic(p.far1, p.smooth, f1 * kFull, 0.0, kFull, kFull).rgb, in1);
            const float in2 = smoothstep(560.0, 330.0, w) * smoothstep(0.0, 0.05, f2.x) * smoothstep(1.0, 0.95, f2.x) * smoothstep(0.0, 0.09, f2.y) * smoothstep(1.0, 0.9, f2.y);
            if (in2 > 0.0) c = lerp(c, cubic(p.far2, p.smooth, f2 * kFull, 0.0, kFull, kFull).rgb, in2);
            if (gone < depth - 0.02) {
                float4 k = cubic(p.near0, p.smooth, n, 0.0, kFull, kFull);
                const float2 g1 = (n - r1) / e1;
                const float a1 = smoothstep(1300.0, 900.0, w) * smoothstep(0.0, 0.03, g1.x) * smoothstep(1.0, 0.95, g1.x) * smoothstep(0.0, 0.06, g1.y) * smoothstep(1.02, 0.97, g1.y);
                if (a1 > 0.0) k = lerp(k, cubic(p.near1, p.smooth, g1 * kFull, 0.0, kFull, kFull), a1);
                k.a *= all(n > 0.0) && all(n < kFull + 60.0) ? 1.0 : 0.0;
                c = under(c, k); girlHere = k.a;
            }
        }
        c = linear(c);

        c *= lerp(0.62, 1.0, smoothstep(0.0, 0.05, lum(c)));       // rich darks

        // The bar itself, in the colour of iron at 1,200 K, with slow life in its scale.
        const float2 e = (q - float2(497.5, 595.5)) / float2(107.0, 15.5);
        const float bar = smoothstep(1.03, 0.97, abs(e.x)) * smoothstep(1.10, 0.9, abs(e.y)) * smoothstep(0.25, 0.6, encoded(c).r) * (1.0 - girlHere);
        const float v = saturate(1.05 * encoded(c).g + 0.15 * (encoded(c).r - 0.5));
        const float pulse = 0.92 + 0.16 * fbm(q * 0.03 + float2(p.t * 0.23, -p.t * 0.17), 31u);
        c = lerp(c, lerp(c, hot(v) * pulse, p.temper), bar);

        // Which of the two lights a place has its colour from, and how strong each is now.
        const float flick = 1.0 + 0.045 * (vnoise(float2(p.t * 2.7, 0.0), 41u) - 0.5) + 0.03 * (vnoise(float2(p.t * 9.0, 3.0), 42u) - 0.5);
        const float redder = saturate((c.r - c.b) / max(c.r, 1e-3) * 1.6);
        const float share = max(aux.r, girlHere * redder * smoothstep(1300.0, 1050.0, q.x)) * (1.0 - aux.g * (1.0 - girlHere));
        c *= lerp(p.day, p.iron * flick, share);
        c += bar * 0.0;

        // the hearth breathes
        c *= 1.0 + aux.b * (0.9 * (vnoise(float2(p.t * 3.1, q.x * 0.05), 51u) - 0.35)) * min(p.iron, 1.0);

        // Smoke and dust in the light: thin, slow, brightest round the bar.
        const float2 s = float2(q.x, q.y * 1.3) * 0.006;
        const float smoke = fbm(s + float2(-p.t * 0.05, p.t * 0.16) + 0.7 * fbm(s * 1.7 + p.t * 0.05, 61u), 62u);
        const float d = length((q - float2(497.0, 575.0)) / float2(1.25, 1.0));
        c += float3(1.0, 0.16, 0.02) * p.iron * flick * (0.05 * exp(-d / 85.0) + 0.019 * exp(-d / 260.0)) * (0.35 + 1.5 * smoke) * saturate(w / 1000.0) * (1.0 - 0.6 * girlHere);
        const float beam = smoothstep(-40.0, 260.0, q.x - 1010.0) * smoothstep(260.0, 640.0, q.y + 0.25 * (q.x - 1100.0)) * (1.0 - smoothstep(1440.0, 1530.0, q.x));
        c += float3(0.55, 0.62, 0.72) * p.day * 0.022 * beam * (0.4 + smoke) * (1.0 - 0.7 * aux.g);
        // motes
        for (int k = 0; k < 3; ++k) {
            const float2 z = q / (46.0 + 20.0 * float(k)) + float2(0.12 * p.t * (0.5 + 0.3 * float(k)), -0.10 * p.t - 0.3 * float(k)) + 0.35 * float2(sin(p.t * 0.4 + q.y * 0.01), cos(p.t * 0.33 + q.x * 0.012));
            const float2 i = floor(z), f = z - i;
            const float2 o = 0.2 + 0.6 * float2(hash1(i, 71u + uint(k)), hash1(i, 81u + uint(k)));
            const float r = length(f - o) * (46.0 + 20.0 * float(k)), on = step(0.62, hash1(i, 91u + uint(k)));
            const float tw = 0.5 + 0.5 * sin(p.t * (1.0 + 2.0 * hash1(i, 95u)) + 40.0 * hash1(i, 96u));
            c += on * tw * exp(-r * r / 1.3) * (float3(1.0, 0.35, 0.08) * 0.30 * p.iron * exp(-d / 230.0) + float3(0.8, 0.88, 1.0) * 0.16 * p.day * beam);
        }

        // Sparks of a blow: they leave flat and fast, are slowed by the air, fall, and go from white to red.
        if (p.blow >= 0.0 && p.blow < 1.4) {
            const float2 from = float2(432.0, 590.0);
            float3 sp = 0.0;
            for (int k = 0; k < 90; ++k) {
                const float2 id = float2(float(k), p.strike);
                const float side = hash1(id, 101u) < 0.62 ? -1.0 : 1.0;
                const float ang = (0.05 + 1.05 * pow(hash1(id, 102u), 1.8));
                const float sp0 = 350.0 + 1500.0 * pow(hash1(id, 103u), 1.6), drag = 3.0 + 3.0 * hash1(id, 104u);
                const float life = 0.22 + 0.9 * pow(hash1(id, 105u), 2.0);
                const float tt = p.blow;
                if (tt > life) continue;
                const float2 v0 = sp0 * float2(side * cos(ang), -sin(ang));
                const float t0 = max(tt - 0.022, 0.0);
                const float2 x1 = from + v0 * (1.0 - exp(-drag * tt)) / drag + float2(0.0, 420.0) * tt * tt * 0.5;
                const float2 x0 = from + v0 * (1.0 - exp(-drag * t0)) / drag + float2(0.0, 420.0) * t0 * t0 * 0.5;
                const float far = piece(q, x0, x1).x, age = tt / life;
                const float size = 0.9 + 0.9 * hash1(id, 106u);
                const float glow = exp(-far * far / (size * size)) + 0.05 * exp(-far / 7.0);
                sp += glow * (1.0 - age) * lerp(float3(6.0, 2.6, 0.9), float3(2.2, 0.32, 0.02), smoothstep(0.1, 0.8, age));
            }
            c += sp;
            c += float3(5.0, 2.2, 0.7) * exp(-p.blow * 26.0) * exp(-length((q - from) / float2(1.7, 0.8)) / 26.0);
        }
        // The room sinks away behind the bar.
        const float rim = exp(-max(length(max(abs(q - float2(497.5, 595.5)) - float2(104.0, 13.0), 0.0)) - 1.0, 0.0) / 11.0);
        c *= lerp(1.0, max(bar, 0.55 * rim), p.sink);
        return float4(c + colour.rgb, 1.0);
    }
};
