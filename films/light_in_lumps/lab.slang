#include "large.slang"
static const float2 kFull = float2(1536.0, 864.0);
static const float2 kRing[6] = { float2(549.0, 2.29), float2(691.0, 2.85), float2(741.0, 3.04), float2(821.0, 3.42), float2(959.0, 3.96), float2(1183.0, 4.86) };
// 7. Chicago: the machine shop in a vacuum, and ten years later the sheet on his desk. Lengths are pixels of the paintings, 1536 by 864.
struct Lab : IFrameEffect {
    struct Params {
        Tex2D room, knife, desk, paper; Sampler smooth;
        float shot;         // 0 nothing, 1 the room, 2 inside the bulb, 3 the desk, 4 the sheet
        float who;
        float3 view;
        float t;
        float on;           // 1 the picture, 0 what lies behind it
        float beam;         // seconds since the light falls on the fresh metal; below 0 not yet
        float over;         // from the desk into the sheet
        float points[6];
        float ink;          // how much of the line is drawn
    };
    static float4 cell(Tex2D t, Sampler s, float2 q, float n, float2 grid) {
        const float k = floor(n + 0.5);
        return cubic(t, s, q, float2(fmod(k, grid.x), floor(k / grid.x)) * kFull, kFull, kFull * grid);
    }
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.002 || p.shot < 0.5) return colour;
        const float2 q = p.view.xy + (at.uv - 0.5) * float2(p.view.z, p.view.z * 0.5625), s = at.uv * float2(1920.0, 1080.0);
        const float hum = 1.0 + 0.05 * (vnoise(float2(p.t * 13.0, 0.0), 801u) - 0.5) + 0.04 * (vnoise(float2(p.t * 3.0, 4.0), 802u) - 0.5);
        float3 c = 0.0;
        if (p.shot < 1.5) {
            const float2 b = q + float2(0.0, 1.3 * sin(p.t * 1.5)) * smoothstep(470.0, 250.0, q.y) * smoothstep(300.0, 120.0, abs(q.x - 480.0));
            c = linear(cell(p.room, p.smooth, b, p.who, float2(3.0, 3.0)).rgb);
            const float green = saturate((c.g - c.r) / max(c.g, 1e-3));
            c *= lerp(1.15, 1.35 * hum, green);
            const float smoke = fbm(q * 0.006 + float2(-p.t * 0.07, p.t * 0.10), 803u);
            c += float3(0.02, 0.26, 0.24) * 0.16 * hum * smoke * exp(-length((q - float2(1330.0, 500.0)) / float2(420.0, 300.0)));
            // what the pump is for: nothing is left in the bulb; a slow glint goes over the glass
            c += float3(0.25, 0.9, 0.85) * 0.10 * exp(-pow(abs(length(q - float2(888.0, 535.0)) - 131.0) / 4.0, 2.0)) * smoothstep(0.7, 1.0, cos(atan2(q.y - 535.0, q.x - 888.0) - p.t * 0.7));
        } else if (p.shot < 2.5) {
            const float2 tremble = float2(0.0, 1.0) * (vnoise(float2(p.t * 26.0, 1.0), 804u) - 0.5) * (p.who > 1.5 && p.who < 4.5 ? 3.0 : 0.0);
            c = linear(cell(p.knife, p.smooth, q + tremble, p.who, float2(4.0, 3.0)).rgb) * 1.15 * hum;
            if (p.beam >= 0.0) {
                // the light on the fresh face, and what it knocks out: they fly to the right, against the light
                const float2 face = float2(1218.0, 392.0);
                const float rise = smoothstep(0.0, 0.25, p.beam), a = (q.x - face.x), wide = 118.0 + 0.16 * max(a, 0.0);
                c += rise * step(0.0, a) * float3(0.50, 0.40, 1.0) * 0.20 * exp(-pow(abs(q.y - face.y) / wide, 4.0)) * (0.6 + 0.6 * pow(saturate(0.5 + 0.5 * cos(a * 0.16 + p.t * 34.0)), 2.0));
                for (int i = 0; i < 26; ++i) {
                    const float2 id = float2(float(i), 3.0);
                    const float per = 0.55 + 0.35 * hash1(id, 805u), ph = p.beam / per - hash1(id, 806u), n = floor(ph), g = (ph - n) * per;
                    if (ph < 0.0) continue;
                    const float ang = 1.7 * (hash1(float2(float(i), n), 807u) - 0.5), speed = 330.0 + 260.0 * hash1(float2(float(i), n + 9.0), 808u);
                    const float2 from = face + float2(14.0 * (hash1(float2(n, float(i)), 810u) - 0.5), 180.0 * (hash1(float2(n, float(i)), 809u) - 0.5)), u = float2(cos(ang), sin(ang)), x = from + u * speed * g;
                    const float d = length(q - x), back = piece(q, x, x - u * min(speed * g, 34.0)).x;
                    c += rise * float3(0.62, 0.80, 1.0) * smoothstep(per, 0.5 * per, g) * (2.8 * exp(-d * d / 13.0) + 0.35 * exp(-d / 10.0) + 0.5 * exp(-back * back / 3.0));
                }
            }
        } else {
            if (p.over < 1.0) {
                const float2 b = q + float2(0.0, 1.5 * sin(p.t * 1.4)) * smoothstep(620.0, 300.0, q.y) * smoothstep(420.0, 220.0, abs(q.x - 560.0));
                c = linear(cell(p.desk, p.smooth, b, p.who, float2(2.0, 2.0)).rgb) * 1.1 * lerp(1.0, hum, 0.5);
            }
            if (p.over > 0.0) {
                const float2 g = s * 0.77 + float2(10.0, 16.0), h = g / 0.8;                      // the sheet lies still, and the graph lies on it where it will glow
                float3 l = linear(cubic(p.paper, p.smooth, g, 0.0, kFull, kFull).rgb) * lerp(1.0, hum, 0.3) * lerp(float3(4.6, 2.7, 2.7), float3(1.0), smoothstep(60.0, 900.0, s.x));
                const float hand = smoothstep(0.0, 14.0, (h.x - 1410.0) * 0.62 + (h.y - 730.0) * 0.55);           // nothing is drawn over his hand
                const float2 a = float2(726.0, 667.0), z = float2(1694.0, 167.0);
                float d = 1e5;
                if (p.ink > 0.0) d = piece(s, a, lerp(a, z, saturate(p.ink))).x;
                d = min(d, min(piece(s, float2(300.0, 667.0), float2(1580.0, 667.0)).x, piece(s, float2(300.0, 667.0), float2(300.0, 130.0)).x) + 0.7);
                for (int i = 0; i < 6; ++i) if (p.points[i] > 0.0) {
                    const float2 x = float2(xOf(kRing[i].x), 960.0 - 160.0 * kRing[i].y); const float r = length(s - x);
                    const float drop = p.points[i] * p.points[i];
                    l = lerp(l, l * float3(1.12, 1.08, 1.0), smoothstep(10.0, 8.0, r));
                    d = lerp(d, min(max(d, 11.5 - r), abs(r - lerp(40.0, 11.0, drop)) + 2.4 * (1.0 - drop)), 1.0);
                }
                const float words_ = saturate(1.6 * max(colour.r, max(colour.g, colour.b)));
                const float ink = max(0.95 * smoothstep(3.1, 1.3, d), 0.97 * words_) * lerp(1.0, 0.0, hand * step(700.0, h.y));
                l = lerp(l, float3(0.016, 0.010, 0.010), ink);
                c = lerp(c, l, smoothstep(0.0, 1.0, p.over));
            }
            return float4(lerp(colour.rgb, c, p.on), 1.0);
        }
        return float4(lerp(float3(0.0), c, p.on) + colour.rgb, 1.0);
    }
};
