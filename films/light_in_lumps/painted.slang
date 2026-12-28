#include "night.slang"
// The other painted scenes. Lengths are pixels of the paintings, 1536 by 864.
static const float2 kFull = float2(1536.0, 864.0);

float2 seen(FramePoint at, float3 view) { return view.xy + (at.uv - 0.5) * float2(view.z, view.z * 0.5625); }
float3 whole(Tex2D t, Sampler s, float2 q) { return cubic(t, s, q, 0.0, kFull, kFull).rgb; }
float4 cell(Tex2D t, Sampler s, float2 q, float n, float2 grid) {
    const float k = floor(n + 0.5);
    return cubic(t, s, q, float2(fmod(k, grid.x), floor(k / grid.x)) * kFull, kFull, kFull * grid);
}

// 3. The light that can't be.
struct Blue : IFrameEffect {
    struct Params {
        Tex2D wide, wide2, mug, hand, hand2; Sampler smooth;
        float flinch;       // which of his two drawings
        float which;        // 0 the smithy, 1 the mug, 2 the hand
        float shine;        // the hand's own light
        float3 view; float gain; float burn; float t; float on;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.5) return colour;
        const float2 q = seen(at, p.view);
        const float buzz = 1.0 + 0.10 * (vnoise(float2(p.t * 31.0, 0.0), 1u) - 0.5) + 0.07 * (vnoise(float2(p.t * 11.0, 4.0), 2u) - 0.5);
        const float2 hum = (float2(vnoise(float2(q.y * 0.05, p.t * 24.0), 3u), vnoise(float2(q.x * 0.05, p.t * 24.0), 4u)) - 0.5) * 1.1;
        float3 c; float2 src;
        if (p.which < 0.5) {
            const float2 shake = float2(vnoise(float2(p.t * 9.0, 2.0), 51u) - 0.5, vnoise(float2(p.t * 11.0, 5.0), 52u) - 0.5 + 0.8 * sin(p.t * 2.6)) * 3.4 * smoothstep(330.0, 120.0, length((q - float2(330.0, 250.0)) * float2(0.8, 1.0)));
            c = linear(p.flinch > 0.5 ? whole(p.wide2, p.smooth, q + hum + shake) : whole(p.wide, p.smooth, q + hum + shake)); src = float2(490.0, 592.0); }
        else if (p.which < 1.5) {
            const float up = smoothstep(330.0, 60.0, q.y) * smoothstep(420.0, 60.0, abs(q.x - 480.0));
            const float2 rise = (float2(vnoise(q * float2(0.012, 0.008) + float2(0.0, p.t * 1.9), 5u), vnoise(q * float2(0.012, 0.008) + float2(7.0, p.t * 1.9), 6u)) - 0.5) * 34.0 * up;
            c = linear(whole(p.mug, p.smooth, q + hum + rise)); src = float2(480.0, 330.0);
        } else {
            c = lerp(linear(whole(p.hand, p.smooth, q + hum)), linear(whole(p.hand2, p.smooth, q + hum)), p.shine); src = float2(770.0, 640.0);
        }
        const float l = lum(c);
        c = lerp(l * float3(0.42, 0.62, 1.32), c, 0.75);
        c *= p.gain * buzz;
        c += float3(0.42, 0.60, 1.0) * smoothstep(0.80, 1.0, l) * 2.2 * p.gain * buzz;          // where it burns out it is a light, not a white paint
        c += float3(0.30, 0.44, 1.0) * p.gain * buzz * 0.045 * exp(-length(q - src) / 300.0) * (0.7 + 0.8 * fbm(q * 0.006 + float2(0.0, p.t * 0.5), 7u)) * (p.which > 1.5 ? p.shine : 1.0);
        c *= lerp(1.0, 0.06, smoothstep(0.76, 0.89, at.uv.y + 0.03 * abs(at.uv.x - 0.5)) * smoothstep(0.46, 0.16, abs(at.uv.x - 0.5)));      // a shade for the one line of writing
        c = lerp(c, float3(0.62, 0.76, 1.15) * 2.2, saturate(p.burn));
        return float4(c + colour.rgb * step(p.burn, 0.5), 1.0);
    }
};

// 4. Planck's study: four seasons in one window, and the way down into the sheet.
struct Study : IFrameEffect {
    struct Params {
        Tex2D rooms, dip, sheet; Sampler smooth;
        float2 season;      // from which window to which: 0 autumn, 1 snow, 2 blossom, 3 summer; the way between is `turn`
        float turn;
        float nod;          // which of his two drawings
        float reveal;       // the lamp's light finds the room
        float lamp;
        float dive;         // 0 the room, 1 the sheet fills the picture, night falls into the paper after
        float dusk;
        float t;
        float ember;        // the small red bar that was here before the flame
        float pen;          // he writes
        float on;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.5) return colour;
        const float e = p.dive;
        const float w = 1536.0 * exp(e * log(330.0 / 1536.0));
        const float away = (1.0 - w / 1536.0) / (1.0 - 330.0 / 1536.0);
        const float2 mid = lerp(float2(768.0, 432.0), float2(878.0, 668.0), away);
        const float2 q = seen(at, float3(mid, w));
        const float2 b = q + float2(0.0, 1.3 * sin(p.t * 1.35)) * smoothstep(620.0, 330.0, q.y) * smoothstep(180.0, 60.0, abs(q.x - 520.0));
        const float2 hand = float2(3.4 * sin(p.t * 8.3) + 5.0 * sin(p.t * 1.9), 2.6 * sin(p.t * 11.7)) * p.pen * smoothstep(74.0, 20.0, length((q - float2(700.0, 598.0)) * float2(1.0, 1.15)));
        float4 r = cell(p.rooms, p.smooth, b + hand, p.season.x, float2(2.0, 2.0));
        if (p.turn > 0.0) {
            const float soft = smoothstep(0.0, 0.35, p.turn * 1.35 - 0.35 * fbm(q * 0.012, 8u) - 0.10 * (q.y / 500.0));
            r = lerp(r, cell(p.rooms, p.smooth, b, p.season.y, float2(2.0, 2.0)), soft);
        }
        if (p.nod > 0.5) r.rgb = lerp(r.rgb, whole(p.dip, p.smooth, b), smoothstep(745.0, 728.0, q.x) * (1.0 - r.a));
        float3 c = linear(r.rgb);
        // the weather, drawn anew for every season
        const float bars = smoothstep(9.0, 12.0, abs(q.x - 788.0)) * smoothstep(7.0, 10.0, abs(q.y - 150.0));
        const float glass = r.a * bars * smoothstep(614.0, 620.0, q.x) * smoothstep(962.0, 955.0, q.x) * smoothstep(487.0, 482.0, q.y);
        if (glass > 0.0) {
            const float here[4] = { (p.season.x < 0.5 ? 1.0 - p.turn : 0.0) + (p.season.y < 0.5 ? p.turn : 0.0),
                (abs(p.season.x - 1.0) < 0.5 ? 1.0 - p.turn : 0.0) + (abs(p.season.y - 1.0) < 0.5 ? p.turn : 0.0),
                (abs(p.season.x - 2.0) < 0.5 ? 1.0 - p.turn : 0.0) + (abs(p.season.y - 2.0) < 0.5 ? p.turn : 0.0),
                (abs(p.season.x - 3.0) < 0.5 ? 1.0 - p.turn : 0.0) + (abs(p.season.y - 3.0) < 0.5 ? p.turn : 0.0) };
            for (int k = 0; k < 3; ++k) {
                const float s = 1.0 + 0.6 * float(k);
                const float2 z = float2(q.x + 0.10 * q.y, q.y) / float2(7.0 * s, 90.0 * s) - float2(0.0, p.t * (6.5 - float(k)));
                const float2 i = floor(z), f = z - i;
                c += glass * here[0] * step(0.72, hash1(i, 9u + uint(k))) * smoothstep(0.16, 0.0, abs(f.x - 0.5)) * smoothstep(0.0, 0.3, f.y) * smoothstep(1.0, 0.7, f.y) * float3(0.10, 0.14, 0.19) * 0.22;
                const float2 y = (q + float2(12.0 * sin(p.t * 0.9 + q.y * 0.02 + float(k)), 0.0)) / (26.0 * s) - float2(0.25 * p.t, p.t * (1.7 - 0.35 * float(k)));
                const float2 j = floor(y), g = y - j;
                const float2 o = 0.2 + 0.6 * float2(hash1(j, 13u + uint(k)), hash1(j, 16u + uint(k)));
                c += glass * here[1] * smoothstep(2.6 / s, 0.8, length(g - o) * 26.0 * s) * float3(0.50, 0.58, 0.70) * 0.75;
                const float2 x = (q + float2(26.0 * sin(p.t * 0.7 + q.y * 0.013 + float(k) * 2.0), 0.0)) / (74.0 * s) - float2(0.5 * p.t, p.t * 0.55);
                const float2 h = floor(x), v = (x - h - (0.2 + 0.6 * float2(hash1(h, 19u), hash1(h, 20u)))) * 74.0 * s;
                const float a = p.t * (1.0 + 2.0 * hash1(h, 21u)) + 9.0 * hash1(h, 22u);
                const float2 l = float2(cos(a) * v.x + sin(a) * v.y, (-sin(a) * v.x + cos(a) * v.y) * (1.6 + 1.2 * sin(a * 1.7)));
                c = lerp(c, float3(0.70, 0.42, 0.46), glass * here[2] * step(0.55, hash1(h, 23u)) * smoothstep(3.6, 2.4, length(l)));
            }
        }
        // Going near: the same sheet, drawn for the eye that is close.
        const float2 s = (q - float2(640.0, 500.0)) * 3.0;
        const float near = smoothstep(1050.0, 620.0, w) * smoothstep(0.0, 110.0, s.x) * smoothstep(1536.0, 1420.0, s.x) * smoothstep(0.0, 90.0, s.y) * smoothstep(864.0, 780.0, s.y);
        if (near > 0.0) c = lerp(c, linear(whole(p.sheet, p.smooth, s)), near);
        // The lamp's light breathes; at first it is all there is.
        const float2 flame = float2(1030.0, 452.0);
        const float d = length((q - flame) / float2(1.0, 0.86));
        const float flick = 1.0 + 0.05 * (vnoise(float2(p.t * 3.3, 1.0), 24u) - 0.5) + 0.03 * (vnoise(float2(p.t * 10.0, 5.0), 25u) - 0.5);
        const float warm = saturate(1.8 * (c.r - c.b) / max(c.r, 1e-3));
        const float open = smoothstep(0.0, 1.0, p.reveal * 2.3 - d / 760.0);
        c *= open * lerp(1.0, p.lamp * flick, warm);
        c += float3(1.0, 0.52, 0.14) * p.lamp * flick * min(p.reveal * 6.0, 1.0) * (1.5 * exp(-dot((q - flame) / float2(7.0, 15.0), (q - flame) / float2(7.0, 15.0))) + 0.055 * exp(-d / 120.0) + 0.02 * exp(-d / 420.0));
        const float2 bar = abs(q - flame) - float2(17.0, 2.6);
        const float bd = length(max(bar, 0.0)) + min(max(bar.x, bar.y), 0.0);
        c += p.ember * float3(1.0, 0.0742, 0.0) * (1.9 * smoothstep(1.2, -0.8, bd) + 0.30 * exp(-max(bd, 0.0) / 9.0) + 0.05 * exp(-max(bd, 0.0) / 60.0));
        // Paper darkens to night.
        if (p.dusk > 0.0) c = lerp(c, night(at.uv * float2(1920.0, 1080.0), p.t), smoothstep(0.0, 1.0, p.dusk));
        return float4(c + colour.rgb, 1.0);
    }
};

// An electric spark from a to b: a broken line that is new at each flash, `n` its number.
float3 spark(float2 q, float2 a, float2 b, float n, float strong, float size) {
    const float len = length(b - a), over = len * 0.6;
    if (min(q.x, q.y) < -1e5) return 0.0;
    float2 last = a; float far = 1e6, side = 1e6;
    const float2 u = (b - a) / len, v = float2(-u.y, u.x);
    for (int i = 1; i <= 9; ++i) {
        const float s = float(i) / 9.0, bow = sin(3.14159 * s);
        const float2 here = lerp(a, b, s) + v * len * bow * (0.30 * (hash1(float2(float(i), n), 26u) - 0.5) + 0.16 * (hash1(float2(n, 3.0), 27u) - 0.65));
        far = min(far, piece(q, last, here).x);
        if (i == 4) { const float2 fork = here + (u * 0.22 + v * (hash1(float2(n, 8.0), 28u) - 0.5) * 0.5) * len; side = piece(q, here, fork).x; }
        last = here;
    }
    const float3 blue = float3(0.40, 0.50, 1.0);
    return strong * (float3(3.2, 3.4, 4.4) * exp(-far * far / (size * size)) + float3(1.2, 1.4, 2.6) * 0.5 * exp(-side * side / (0.35 * size * size)) + blue * (0.9 * exp(-far / (4.0 * size)) + 0.16 * exp(-far / (20.0 * size))));
}

// The strong spark strikes about seven times a second and never evenly: which stroke it is, and how bright now.
float2 stroke(float t) {
    const float n0 = 6.6 * t + 0.55 * sin(2.1 * t) + 0.35 * sin(5.3 * t + 1.0), n = floor(n0), s = n0 - n;
    return float2(n, (0.60 + 0.40 * hash1(float2(n, 2.0), 40u)) * (1.0 - 0.30 * s));
}
// Light that comes apart: the lamp's halo into lumps, each on its own way, and one of them to the end.
struct Halo : IFrameEffect {
    struct Params { float on; float t; float apart; float smoothly; float3 hero; float2 drift; float fade_; float4 atom; /* x, y, strength, how much of the lump it has swallowed */ };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.001) return colour;
        const float2 q = at.uv * float2(1920.0, 1080.0);
        const float2 u = q - float2(1287.0, 565.0) + p.drift;
        const float r = length(u);
        const float3 warm = float3(1.0, 0.50, 0.13);
        float3 c = warm * p.smoothly * (0.28 * exp(-r / 60.0) + 0.10 * exp(-r / 240.0) + 0.045 * exp(-r / 700.0)) * (1.0 - 0.92 * p.apart);
        if (p.apart > 0.0) {
            const float per = 6.2832 / 34.0, a = atan2(u.y, u.x) + 3.14159;
            for (int i = -1; i <= 1; ++i) for (int j = -1; j <= 1; ++j) {
                const float k = floor(a / per) + float(i), kk = k - 34.0 * floor(k / 34.0);
                const float space = 118.0, phase = r / space - p.t * (1.15 + 0.12 * hash1(float2(kk, 0.0), 41u)) - hash1(float2(kk, 1.0), 42u);
                const float n = floor(phase) + float(j);
                const float2 id = float2(kk, n);
                const float rr = (n + 0.5 + 0.55 * (hash1(id, 43u) - 0.5) + p.t * (1.15 + 0.12 * hash1(float2(kk, 0.0), 41u)) + hash1(float2(kk, 1.0), 42u)) * space;
                if (rr < 6.0) continue;
                const float ang = (kk + 0.5 + 0.7 * (hash1(id, 44u) - 0.5)) * per - 3.14159;
                const float2 v = u - rr * float2(cos(ang), sin(ang));
                const float size = 5.2, d = length(v), blur = lerp(26.0, 1.0, p.apart);
                const float tail = saturate(dot(v, -float2(cos(ang), sin(ang))) / 46.0), side = abs(dot(v, float2(-sin(ang), cos(ang))));
                c += warm * p.smoothly * p.apart * smoothstep(14.0, 70.0, rr) * exp(-rr / 1500.0) * (2.6 / blur * exp(-d * d / (size * size * blur)) + 0.16 * exp(-d / 13.0) + 0.20 * exp(-side * side / 9.0) * (1.0 - tail) * step(0.001, tail));
            }
        }
        c += warm * p.smoothly * p.apart * (1.1 * exp(-r * r / 420.0) + 0.30 * exp(-r / 34.0));
        const float h = length(q - p.hero.xy), z = max(p.hero.z, 0.0);
        c += z * (float3(1.0, 0.72, 0.36) * 3.0 * exp(-h * h / (110.0 * z)) + warm * (0.50 * exp(-h / (9.0 * z + 1.0)) + 0.05 * exp(-h / (42.0 * z + 1.0))));
        if (p.atom.z > 0.0) {
            const float2 g = q - p.atom.xy; const float d = length(g), lit = p.atom.w, orbit = lerp(30.0, 54.0, smoothstep(0.0, 1.0, lit)), ang = p.t * lerp(5.0, 8.0, lit);
            const float3 cold = float3(0.45, 0.60, 1.0), k = lerp(cold * 0.55, float3(1.0, 0.62, 0.24), lit);
            c = lerp(c, c * 0.15, p.atom.z * smoothstep(orbit + 2.0, orbit - 6.0, d));
            c += p.atom.z * k * (0.9 * smoothstep(1.7, 0.4, abs(d - orbit)) + (0.10 + 0.5 * lit) * exp(-abs(d - orbit) / 9.0) + (0.4 + 2.4 * lit) * exp(-d * d / 60.0) + lit * 0.35 * exp(-d / 60.0));
            const float e = length(g - orbit * float2(cos(ang), sin(ang)));
            c += p.atom.z * lerp(cold, float3(1.0, 0.86, 0.62), lit) * (2.4 * exp(-e * e / 26.0) + 0.3 * exp(-e / 12.0));
        }
        return float4(colour.rgb + c * p.fade_, 1.0);
    }
};

// 5. Bern, 1905. His lamp stands where Planck's stood.
struct Bern : IFrameEffect {
    struct Params { Tex2D men; Sampler smooth; float who; float t; float bright; float on; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.002) return colour;
        const float2 q = seen(at, float3(828.8, 390.5, 1346.0)), flame = float2(1058.3, 404.0);
        const float2 b = q + float2(0.0, 1.5 * sin(p.t * 1.5)) * smoothstep(620.0, 330.0, q.y) * smoothstep(330.0, 150.0, abs(q.x - 600.0));
        float3 c = linear(cell(p.men, p.smooth, b, p.who, float2(2.0, 2.0)).rgb);
        const float flick = 1.0 + 0.06 * (vnoise(float2(p.t * 3.3, 1.0), 24u) - 0.5) + 0.04 * (vnoise(float2(p.t * 10.0, 5.0), 25u) - 0.5);
        const float d = length(q - flame);
        c *= flick * 1.12;
        c += float3(1.0, 0.52, 0.14) * flick * (0.9 * exp(-dot((q - flame) / float2(7.0, 15.0), (q - flame) / float2(7.0, 15.0))) + 0.05 * exp(-d / 110.0) + 0.02 * exp(-d / 420.0));
        return float4(lerp(colour.rgb, c * p.bright, p.on) + colour.rgb * step(0.99999, p.on), 1.0);
    }
};

// 5. Hertz's room, whole.
struct Hertz : IFrameEffect {
    struct Params {
        Tex2D men; Sampler smooth;
        float who; float3 view;
        float flash;        // how strong the strong spark is now
        float number;       // which flash
        float faint;        // the faint one
        float t; float gain; float on;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.5) return colour;
        const float2 st = stroke(p.t); const float flash = p.flash * st.y, number = st.x + p.number;
        const float2 q = seen(at, p.view);
        const float2 b = q + float2(0.0, 1.2 * sin(p.t * 1.7)) * smoothstep(560.0, 260.0, q.y) * smoothstep(330.0, 120.0, abs(q.x - 1000.0))
                       + (p.who > 4.5 ? float2(2.6 * sin(p.t * 9.1), 1.8 * sin(p.t * 12.3)) * smoothstep(52.0, 14.0, length(q - float2(770.0, 664.0))) : float2(0.0));
        float3 c = linear(cell(p.men, p.smooth, b, p.who, float2(3.0, 3.0)).rgb);
        const float2 src = float2(314.0, 389.0);
        const float d = length(q - src);
        // Between flashes only the rims of the brass are left, and what the eye keeps of him.
        const float l = lum(c), brass = saturate((c.r - c.b) * 6.0);
        const float3 dark = c * lerp(0.10, 0.30, brass) + float3(0.004, 0.003, 0.010) * smoothstep(0.0, 0.1, l);
        const float near = 1.25 + 1.3 * exp(-d / 260.0);
        c = lerp(dark, c * near * float3(0.96, 1.0, 1.08), flash);
        c += spark(q, float2(279.0, 389.0), float2(349.0, 389.0), number, 1.0, 1.5) * flash;
        c += float3(0.22, 0.26, 0.62) * flash * (0.10 * exp(-d / 90.0) + 0.045 * exp(-d / 330.0)) * (0.5 + fbm(q * 0.009 + float2(0.0, p.t * 0.35), 29u));
        const float g = length(q - float2(1263.0, 566.5));
        c += p.faint * step(0.05, st.y) * (float3(2.4, 2.6, 4.4) * exp(-g * g / 3.2) + float3(0.35, 0.45, 1.0) * (0.35 * exp(-g / 5.0) + 0.05 * exp(-g / 30.0)));
        return float4(c * p.gain + colour.rgb, 1.0);
    }
};
// The two small knobs, near.
struct Gap : IFrameEffect {
    struct Params {
        Tex2D hands; Sampler smooth;
        float what; float3 view;
        float flash, number;
        float faint, length_;   // the faint spark, and how much of the gap it still bridges
        float hot;              // the white-hot wire's light
        float t; float gain; float on;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.5) return colour;
        const float2 st = stroke(p.t); const float flash = p.flash * st.y, number = st.x + p.number;
        const float2 q = seen(at, p.view);
        const float2 tremble = p.what > 0.5 ? float2(vnoise(float2(p.t * 1.3, 0.0), 30u) - 0.5, vnoise(float2(p.t * 1.1, 4.0), 31u) - 0.5) * 3.0 * smoothstep(560.0, 300.0, q.y) : float2(0.0);
        const float hand = smoothstep(95.0, 135.0, length((q - float2(768.0, 330.0)) * float2(0.72, 1.0)));
        float3 c = linear(cell(p.hands, p.smooth, q + tremble * hand, p.what, float2(4.0, 2.0)).rgb);
        const float warm = p.hot * saturate(max((c.r - c.b) / max(c.r, 1e-3) * 1.7, 1.6 * smoothstep(0.20, 0.55, lum(c)) * smoothstep(300.0, 460.0, q.x))), white = p.what > 4.5 && p.what < 6.5 ? p.hot * smoothstep(0.40, 0.70, lum(c)) * smoothstep(118.0, 100.0, length(q - (p.what < 5.5 ? float2(1032.0, 154.0) : float2(749.0, 212.0)))) : 0.0;
        const float brass = saturate((c.r - c.b) * 5.0);
        const float3 dark = c * lerp(0.13, 0.26, brass);
        const float2 src = float2(134.0, 290.0); const float d = length(q - src);
        c = lerp(dark, c * (1.12 + 0.5 * exp(-d / 420.0)), max(flash, warm * 0.96));
        c += white * float3(9.0, 8.4, 7.0);
        // out of focus, far off: the strong spark
        const float2 e = (q - src) / float2(54.0, 15.0);
        c += flash * (float3(1.5, 1.7, 3.0) * exp(-dot(e, e) * (1.1 + 0.4 * hash1(float2(number, 0.0), 32u))) + float3(0.20, 0.25, 0.65) * (0.35 * exp(-d / 110.0) + 0.07 * exp(-d / 420.0)));
        // the faint one: a hair of light across the gap
        const float2 a = float2(764.0, 318.0), b = float2(771.0, 318.0);
        const float2 m = (a + b) * 0.5; const float g = length(q - m);
        const float wob = 1.6 * (hash1(float2(number, 5.0), 33u) - 0.5);
        const float hair = piece(q, m - float2(6.0 * p.length_, wob), m + float2(6.0 * p.length_, wob)).x;
        c += p.faint * (float3(3.4, 3.7, 5.5) * exp(-hair * hair / 3.4) + float3(0.40, 0.50, 1.0) * (0.55 * exp(-g / 13.0) + 0.09 * exp(-g / 70.0)));
        return float4(c * p.gain + colour.rgb, 1.0);
    }
};

// 8. The smithy at night, until the iron goes out.
struct Late : IFrameEffect {
    struct Params {
        Tex2D acts, end, near; Sampler smooth;
        float who; float3 view;
        float red;          // the iron's light
        float out_;         // 0 it glows, 1 it has gone out: the dark comes from the edges inward
        float steam; float steamRed;
        float t; float gain;
        float embers;       // the hearth's
        float on;
        float2 stars;       // the two of them when the iron is out: which drawing, how light it is
        float3 pail;        // where the steam rises, and how wide
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.001) return colour;
        const float2 q = seen(at, p.view);
        const float in = sin(p.t * 1.35) + 0.25 * sin(2.7 * p.t + 0.6);
        const float2 br = float2(0.0, 2.2 * in) * smoothstep(560.0, 200.0, q.y) * smoothstep(320.0, 120.0, abs(q.x - 440.0))
                        + float2(0.0, 1.3 * sin(p.t * 1.9)) * smoothstep(560.0, 330.0, q.y) * smoothstep(150.0, 60.0, abs(q.x - 1150.0));
        float3 c = linear(cell(p.acts, p.smooth, q + br, p.who, float2(5.0, 4.0)).rgb);
        const float2 b2 = float2(0.0, 1.7 * in) * smoothstep(560.0, 200.0, q.y) * smoothstep(360.0, 160.0, abs(q.x - (p.stars.x < 1.5 ? 440.0 : 680.0)))
                        + float2(0.0, 1.3 * sin(p.t * 1.9)) * smoothstep(560.0, 330.0, q.y) * smoothstep(150.0, 60.0, abs(q.x - 1150.0));
        const float3 e = linear(cell(p.end, p.smooth, q + b2, p.stars.x, float2(3.0, 2.0)).rgb);
        // the light of the bar dies from the edges of the room inward
        const float d = length((q - p.pail.xy) / float2(1.0, 0.8));
        const float kept = 1.0 - smoothstep(0.0, 0.30, p.out_ * 1.35 - 0.05 - (1.0 - saturate(d / 1000.0)));
        // very near the hearth, the same coals painted large
        const float2 hq = (q - float2(0.0, 381.0)) / float2(176.0, 99.0);
        const float hn = smoothstep(520.0, 240.0, p.view.z) * smoothstep(1.0, 0.9, hq.x) * smoothstep(0.0, 0.08, hq.y) * smoothstep(1.02, 0.78, hq.y) * step(0.0, hq.x);
        if (hn > 0.0) c = lerp(c, linear(whole(p.near, p.smooth, hq * kFull)), hn);
        const float redness = saturate((c.r - max(c.b, c.g)) / max(c.r, 1e-4) * 1.5);
        const float flick = 1.0 + 0.06 * (vnoise(float2(p.t * 2.1, 0.0), 34u) - 0.5);
        const float3 lit = lerp(c, c * float3(1.65, 1.35, 1.2) * p.red * flick, redness);
        const float coals = smoothstep(130.0, 40.0, length((q - float2(52.0, 470.0)) * float2(1.0, 1.7)));      // nobody put the hearth out
        c = lerp(e * p.stars.y, lit, max(kept * (1.0 - smoothstep(0.96, 1.0, p.out_)), 0.8 * coals));
        // stars twinkle
        const float star = smoothstep(0.10, 0.5, lum(e)) * smoothstep(1160.0, 1180.0, q.x) * smoothstep(1470.0, 1450.0, q.x) * smoothstep(270.0, 255.0, q.y);
        c += e * star * (0.7 + 1.1 * vnoise(float2(floor(q.x / 9.0) + p.t * 1.6, floor(q.y / 9.0)), 35u));
        const float hearth = smoothstep(120.0, 20.0, length((q - float2(52.0, 470.0)) * float2(1.0, 1.7)));
        c *= 1.0 + hearth * p.embers * (1.5 * vnoise(float2(p.t * 2.3, q.x * 0.07), 36u) - 0.4);
        // steam: it leaps up, rolls, and is red from below only as long as there is light
        if (p.steam > 0.0) {
            const float up = p.pail.y - q.y, wide = p.pail.z + 0.42 * max(up, 0.0);
            const float2 s = float2((q.x - p.pail.x) / wide + 0.95 * (fbm(float2(up * 0.007 - p.t * 0.9, 2.0), 39u) - 0.5) * smoothstep(0.0, 170.0, up), up / 520.0);
            const float2 z = float2(s.x * 2.1, up * 0.0060 - p.t * 1.15);
            const float n = fbm(z + 1.3 * fbm(z * 1.4 + float2(p.t * 0.25, 0.0), 37u), 38u);
            const float grown = min(p.steam, 1.0), spent = saturate(p.steam - 1.0);       // 0 to 1 it leaps up; 1 to 2 it lifts off the water and thins
            const float body = smoothstep(1.0, 0.15, abs(s.x)) * smoothstep(-0.02, 0.05, s.y) * smoothstep(grown * 1.25, grown * 0.45, s.y - 0.35 * spent) * smoothstep(0.32 + 0.30 * spent, 0.66 + 0.22 * spent, n + 0.22 * (1.0 - s.y))
                             * min(grown * 1.6, 1.0) * smoothstep(1.5 * spent - 0.5, 1.5 * spent, s.y + 0.02) * (1.0 - spent * spent);
            const float3 grey = float3(0.030, 0.037, 0.058), red = float3(0.80, 0.075, 0.012) * exp(-max(up, 0.0) / 190.0);
            c = lerp(c, grey * (0.6 + n) + red * p.steamRed * (0.35 + n), 0.86 * body);
        }
        return float4(lerp(colour.rgb, c * p.gain + colour.rgb * step(0.99999, p.on), p.on), 1.0);
    }
};
