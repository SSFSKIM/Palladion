#include "large.slang"
#include "ways.slang"
// 4a. One way to shake, its share of heat, and what one step costs it: first a slow way, then a fast one at the same scale, then seven in a row.
struct Share : IFrameEffect {
    struct Params {
        float t, on;
        float box;          // the way itself, large
        float2 strings;     // how strong the slow one and the fast one are seen
        float2 amps;        // how far each shakes, 0 to 1
        float ghost;        // how the fast one would shake, if it could
        float share;        // its share of heat stands there
        float laid;         // small steps laid down beside it, 0 to 5
        float paid;         // slabs of heat that have gone over into them, 0 to 5
        float tall;         // the fast one's step, 0 to 1 of its height
        float tried;        // its share of heat laid at the foot of that step, and back again
        float row;          // 0 one way alone, 1 it stands at its place in the row
        float places;       // the others, 0 to 6, from the slow end
        float step;         // size of a step, h' / h
        float line;         // through the tops
        float2 axis;        // x of the row's corner, pixels a THz
        float cell;         // pixels of one share of heat
        float warm;         // how the box glows
        float2 lit;         // E and f are pointed at
        float seen;         // all of it
    };
    static const float kFoot = 960.0, kSlab = 28.0, kTall = 834.4, kPxPerTHz = 5.6;
    static float way_(int k) { return k == 0 ? 5.0 : 22.0 + 25.4 * float(k - 1); }      // THz: the first two can pay a step out of their share, the others can't
    static float soft_(float x) { x = saturate(x); return x * x * (3.0 - 2.0 * x); }
    static float3 heat_(float2 q, float x, float half, float foot, float head) {
        const float d = box(q - float2(x, 0.5 * (foot + head)), float2(half, max(0.5 * (foot - head) - 1.2, 0.4)));
        return float3(1.0, 0.27, 0.035) * (smoothstep(0.7, -0.7, d) * (0.86 + 0.16 * vnoise(q * float2(0.03, 0.05), 711u)) + 0.10 * exp(-max(d, 0.0) / 14.0) * step(0.0, d));
    }
    static float edge_(float2 q, float x, float half, float foot, float head, float w) {
        return smoothstep(w, 0.35 * w, abs(box(q - float2(x, 0.5 * (foot + head)), float2(half, max(0.5 * (foot - head) - 1.2, 0.4)))));
    }
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float seen = p.on * p.seen;
        if (seen < 0.002) return colour;
        const float2 q = at.uv * float2(1920.0, 1080.0);
        const float e = soft_(p.row), v = kFoot - q.y, alone = 1.0 - smoothstep(0.55, 1.0, p.row);
        float3 c = 0.0; float hide = 0.0;
        const float homeX = p.axis.x + p.axis.y * 149.0, wide = 62.0 * p.axis.y / 8.6;
        // the floor they stand on
        const float a0 = lerp(910.0, 160.0, e), a1 = lerp(1560.0, 1740.0, e);
        c += p.share * smoothstep(a0 - 10.0, a0 + 10.0, q.x) * smoothstep(a1 + 10.0, a1 - 10.0, q.x) * lineOf(v, 1.2, kGold, 0.55 + 1.3 * p.lit.y, 12.0);

        const float shareX = lerp(1040.0, homeX, e), stepX = lerp(1430.0, homeX, e), half = lerp(92.0, wide, e), room = p.cell;
        if (alone > 0.0) {
            // its share of heat, whole or going over slab by slab
            const float left = room - kSlab * clamp(ceil(p.paid - 0.001), 0.0, 5.0);
            if (left > 1.0) c += p.share * alone * heat_(q, lerp(shareX, stepX, soft_(p.tried)), half - 2.0, kFoot, kFoot - left);
            c += p.share * alone * saturate(max(p.paid, p.tried * 4.0)) * float3(1.0, 0.27, 0.035) * 0.6 * edge_(q, shareX, half, kFoot, kFoot - room, 1.8);
            for (int j = 0; j < 5; ++j) {
                const float in = soft_(p.laid - float(j)), lift = 22.0 * (1.0 - in), y = kFoot - kSlab * float(j);
                if (in > 0.0) c += alone * in * kPrice * 1.2 * edge_(q, stepX, half, y - lift, y - kSlab - lift, 2.0);
                const float g = soft_(p.paid - float(j));             // the topmost slab of what is left goes first, and lies lowest
                if (g > 0.0) {
                    const float foot = lerp(kFoot - kSlab * float(4 - j), y, g) - 200.0 * g * (1.0 - g);
                    c += alone * heat_(q, lerp(shareX, stepX, g), half - 4.0, foot, foot - kSlab);
                }
            }
        }
        // the fast one's single step
        if (p.tall > 0.0) {
            const float h = kTall * soft_(p.tall) * p.step, d = box(q - float2(stepX, kFoot - 0.5 * h), float2(half, 0.5 * h));
            c += smoothstep(0.0, 4.0, h) * kPrice * (1.3 * smoothstep(2.4, 0.9, abs(d)) + 0.10 * exp(-max(abs(d) - 1.0, 0.0) / 9.0) + 0.055 * smoothstep(0.7, -0.7, d)) * (1.0 + 1.2 * p.lit.x);
        }
        // the row: at every place the same share of heat, and one step's own height
        if (p.places > 0.0 || p.row > 0.0) for (int k = 0; k < 7; ++k) {
            const float f = way_(k), x = p.axis.x + p.axis.y * f;
            if (abs(q.x - x) > wide + 60.0) continue;
            const float here = k == 6 ? smoothstep(0.55, 1.0, p.row) : soft_(p.places - float(k));
            if (here <= 0.0) continue;
            const float one = kPxPerTHz * f * p.step * here, got = smoothstep(1.02, 0.86, one / p.cell);
            const float2 mid = float2(x, kFoot - 0.5 * p.cell), hh = float2(wide, 0.5 * p.cell);
            const float d = box(q - mid, hh - 1.0), in = smoothstep(0.7, -0.7, d);
            hide = max(hide, in * here * 0.6);
            c += here * float3(1.0, 0.27, 0.035) * (in * (0.05 + 0.81 * got) + 0.09 * got * exp(-max(d, 0.0) / 12.0) * step(0.0, d) + (1.0 - got) * 0.75 * smoothstep(2.0, 0.7, abs(d)));
            if (p.cell > 40.0) c += here * in * string_(q, mid, hh, float(k) + 1.0, 2.2 * (float(k) + 1.0), 0.72 * hh.y * got, lerp(float3(0.50, 0.54, 0.70), float3(1.0, 0.88, 0.70), got), p.t, 0.17 * float(k));
            // its steps: where they fit they lie one on the other, where they don't the first alone towers
            if (k < 6 || p.tall < 0.001) {
                const float dd = box(q - float2(x, kFoot - 0.5 * one), float2(wide, 0.5 * one));
                c += here * kPrice * (1.0 + 1.2 * p.lit.x) * (1.1 * smoothstep(2.2, 0.8, abs(dd)) + 0.08 * exp(-max(abs(dd) - 1.0, 0.0) / 9.0) + 0.05 * smoothstep(0.7, -0.7, dd)) * smoothstep(1.0, 5.0, one);
            }
            if (one < 0.7 * p.cell && v > 0.0 && v < p.cell) {
                const float to = abs(v - one * floor(v / max(one, 0.2) + 0.5));
                c += here * in * kPrice * lerp(0.10, 0.9 * smoothstep(1.7, 0.4, to), smoothstep(3.0, 9.0, one)) * step(0.5 * one, v);
            }
        }
        if (p.line > 0.0) {
            const float2 a = float2(p.axis.x, kFoot), b = a + 160.0 * saturate(p.line) * float2(p.axis.y, -kPxPerTHz * p.step);
            c += lineOf(piece(q, a, b).x, 1.8, lerp(kGold, kPaper, 0.35), 1.5, 22.0);
        }
        // the way itself: a string between two walls; at last it becomes the cell at its place in the row
        if (p.box > 0.0 && p.row < 1.0) {
            const float2 mid = lerp(float2(470.0, 560.0), float2(homeX, kFoot - 0.5 * p.cell), e), hh = lerp(float2(320.0, 205.0), float2(wide, 0.5 * p.cell), e);
            const float d = box(q - mid, hh), in = smoothstep(0.7, -0.7, d), over = p.box * smoothstep(1.0, 0.7, p.row);
            hide = max(hide, in * 0.75 * over);
            c += over * (smoothstep(3.0, 1.4, abs(d)) * float3(0.95, 0.60, 0.42) * 0.9 + in * float3(1.0, 0.27, 0.035) * (0.02 + 0.34 * p.warm) * (0.75 + 0.5 * vnoise(q * 0.012 + float2(0.0, p.t * 0.6), 712u)));
            const float w = lerp(3.4, 1.2, e), s = saturate((q.x - mid.x) / (2.0 * hh.x) + 0.5);
            for (int k = 0; k < 2; ++k) {
                const float strong = k == 0 ? p.strings.x : p.strings.y, a = k == 0 ? p.amps.x : p.amps.y;
                if (strong <= 0.0) continue;
                const float loops = k == 0 ? 1.0 : 7.0, amp = 0.72 * hh.y * a, beat = cos((k == 0 ? 4.4 : 22.0) * p.t);
                const float y = amp * sin(3.14159 * loops * s) * beat, dy = amp * 3.14159 * loops / (2.0 * hh.x) * cos(3.14159 * loops * s) * beat;
                const float3 tone = lerp(float3(0.50, 0.54, 0.70), float3(1.0, 0.80, 0.56), saturate(3.0 * a));
                c += over * strong * in * (lineOf((q.y - mid.y - y) / sqrt(1.0 + dy * dy), w, tone, 1.3, 20.0)
                     + tone * 0.06 * smoothstep(amp + 2.0, amp - 2.0, abs(q.y - mid.y) / max(abs(sin(3.14159 * loops * s)), 0.05)) * step(0.01, a));
            }
        }
        if (p.ghost > 0.0 && p.box > 0.0) {
            const float2 g = q - float2(470.0, 560.0); const float s3 = sin(3.14159 * 7.0 * saturate(g.x / 640.0 + 0.5)), amp = 148.0;
            const float in = smoothstep(319.0, 317.0, abs(g.x)), y = amp * s3 * cos(22.0 * p.t), dy = amp * 3.14159 * 7.0 / 640.0 * cos(3.14159 * 7.0 * saturate(g.x / 640.0 + 0.5)) * cos(22.0 * p.t);
            c += p.ghost * in * float3(0.62, 0.68, 0.90) * (0.10 * smoothstep(amp + 2.0, amp - 2.0, abs(g.y) / max(abs(s3), 0.03)) + 0.35 * smoothstep(2.6, 0.8, abs(g.y - y) / sqrt(1.0 + dy * dy)));
        }
        return float4(colour.rgb * (1.0 - hide * seen) + c * seen, 1.0);
    }
};
