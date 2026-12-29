#include "large.slang"

// 6 and 7. From a brass knob to the edge of a metal, from a wave to lumps, from lumps to one straight line. One take.
static const float kEv = 160.0, kFloor = 960.0;
static const float2 kPoint[6] = { float2(549.0, 2.29), float2(691.0, 2.85), float2(741.0, 3.04), float2(821.0, 3.42), float2(959.0, 3.96), float2(1183.0, 4.86) };
static const float3 kElectron = float3(0.62, 0.80, 1.0);

float eased(float x) { x = saturate(x); return x * x * (3.0 - 2.0 * x); }
float3 electron(float2 q, float2 p, float strong) {
    const float d = length(q - p);
    return d > 60.0 ? float3(0.0) : strong * kElectron * (2.6 * exp(-d * d / 14.0) + 0.42 * pow(saturate(1.0 - d / 26.0), 2.0) + 0.10 * pow(saturate(1.0 - d / 60.0), 2.0));
}
// A wave of one colour that comes down, and gathers, crest by crest, into beads: the same light all the time.
float3 light(float2 q, float4 w) {
    const float f = w.x, a = w.y, g = w.z, uv = smoothstep(765.0, 800.0, f);
    const float len = 118.0 * 461.0 / f;
    const float bow = (q.x - 960.0) * (q.x - 960.0) * 0.00004;
    const float y = q.y + bow - w.w * 150.0, n0 = floor(y / len + 0.5);
    const float beam = exp(-pow(abs(q.x - 960.0) / 610.0, 2.6));
    const float cell = 118.0, e = g * g * (3.0 - 2.0 * g);
    const float sx = lerp(84.0, 7.0, e), sy = lerp(len * 0.165, 7.0, e), peak = lerp(1.0, 2.9, e);
    float s = 0.0;
    for (int i = -1; i <= 1; ++i) {
        const float n = n0 + float(i), dy = y - n * len, shift = 0.5 * abs(fmod(n, 2.0));
        const float m0 = floor(q.x / cell - shift + 0.5);
        for (int j = -1; j <= 1; ++j) {
            const float dx = q.x - (m0 + float(j) + shift) * cell;
            s += exp(-0.5 * (dx * dx / (sx * sx) + dy * dy / (sy * sy))) * lerp(0.56, 1.0, e);
            if (e > 0.0) s += e * 0.07 * exp(-length(float2(dx, dy)) / 16.0);
        }
    }
    const float3 k = pure(f) + kLilac * float3(0.8, 0.72, 1.1) * uv * 0.62;
    const float v = a * peak * s * beam;
    return k * v * (0.55 + 0.45 * smoothstep(-60.0, 260.0, q.y)) + lerp(float3(1.0, 0.42, 0.30), float3(0.9, 0.9, 1.0), uv) * max(v - 1.1, 0.0) * 0.85;
}
// One lump that arrives in the well: a bead comes down, stands up as a bar, lifts its electron. `a` seconds since it landed.
float3 event(float2 q, float x, float a, float depth, float f, bool free, float foot, float rimEv, float3 tone, float uv) {
    const float dx = abs(q.x - x);
    if (a < -0.9 || a > 2.4) return 0.0;
    float3 c = 0.0;
    const float ff = abs(f), h = ff * kEvPerTHz * kEv;
    const float low = foot + depth * kEv;
    if (a < 0.0) { if (dx < 60.0) c += beadIn(q, float2(x, low + a * 980.0), 6.5, tone, uv, 1.0); return c; }
    const float grow = eased(a / 0.16), gone = eased((a - 0.30) / 0.22);
    if (dx < 60.0) c += lumpIn(q, x, low, low - h * grow, 17.0, tone, uv, (1.0 - gone) * (f < 0.0 ? 0.55 : 1.0), a);
    if (f < 0.0) { if (dx < 60.0) c += float3(0.42, 0.30, 0.85) * 0.35 * exp(-length((q - float2(x, low)) / float2(16.0, 7.0))) * smoothstep(0.2, 0.4, a) * exp(-1.6 * a); return c; }
    const float top = low - h;
    if (free) {
        const float kin = max((rimEv * -1.0) + (h - depth * kEv) / kEv, 0.02), after = max(a - 0.16, 0.0);
        const float side = hash1(float2(x, 3.0), 501u) < 0.5 ? -1.0 : 1.0;
        const float2 p = float2(x + side * 215.0 * sqrt(kin) * after * (1.0 + 0.4 * after), low - h * grow);
        const float strong = smoothstep(1.9, 0.9, a);
        c += electron(q, p, strong);
        const float tail = min(abs(p.x - x), 70.0 * sqrt(kin) + 14.0), back = (p.x - q.x) * side;
        c += strong * step(0.05, after) * kElectron * 0.55 * smoothstep(max(tail, 1.0), 0.0, back) * step(0.0, back) * exp(-(q.y - p.y) * (q.y - p.y) / 5.0);
    } else if (dx < 70.0) {
        const float fallen = saturate((a - 0.42) / 0.38), y = low - h * grow * (1.0 - fallen * fallen);
        c += electron(q, float2(x, y), 1.0);
        c += float3(1.0, 0.17, 0.03) * 0.75 * exp(-length((q - float2(x, low)) / float2(20.0, 8.0))) * step(1.0, fallen) * exp(-1.5 * (a - 0.8));
    }
    return c;
}

struct Metal : IFrameEffect {
    struct Params {
        Tex2D gap, zinc; Sampler smooth;
        float t;
        float2 fall;        // into the painting; the knob's edge goes level
        float4 wave;        // colour THz, strength, how far gathered into beads, clock
        float shine;        // the light on the metal's face
        float2 out_;        // the clock of the first electrons, and their strength
        float2 well;        // open; how far its walls have gone aside
        int count;          // of the first electrons
        float4 first[24];   // x, seconds, slant, speed
        float on;
        float2 plates;      // behind the figures on the wall, so that they can be read: at 4.3 and at 1.9
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.002) return colour;
        const float2 q = at.uv * float2(1920.0, 1080.0);
        const float open = eased(p.well.x), aside = eased(p.well.y);
        float3 c = night(q, p.t) * lerp(0.42, 1.0, open);

        // The metal's edge: a circle first, then level; then a well sinks into it.
        const float w = 1400.0 * exp(p.fall.x * log(150.0 / 1400.0)), k = 1920.0 / w;
        const float into = (1.0 - w / 1400.0) / (1.0 - 150.0 / 1400.0);
        const float2 mid = lerp(float2(740.0, 400.0), float2(833.0, 248.3), into);
        const float2 knob = (float2(833.0, 316.0) - mid) * k + float2(960.0, 540.0);
        const float flat = eased(p.fall.y), r0 = 63.0 * k, r = r0 * exp(flat * log(90.0));
        const float top = lerp(knob.y - r0, 640.0, flat);
        const float2 centre = float2(lerp(knob.x, 960.0, flat), top + r);
        const float d0 = length(q - centre) - r;                                          // 0 on the edge, below 0 in the metal
        const float rimY = lerp(640.0, kFloor - 4.3 * kEv, open), floorY = lerp(640.0, kFloor, open);
        const float half = lerp(600.0, 1100.0, aside);
        const float face = open > 0.0 ? rimY - q.y : d0;                                   // over the rim line
        const float hole = max(abs(q.x - 960.0) - half, q.y - floorY);
        const float cut = open > 0.0 ? max(face, -hole) : face;                            // metal where below 0
        const float metal = smoothstep(0.9, -0.9, cut) * smoothstep(0.0, 0.05, p.fall.x) * (1.0 - aside);
        const float light_ = p.shine * p.wave.y;
        const float3 lamp = (pure(p.wave.x) + kLilac * 0.5 * smoothstep(765.0, 800.0, p.wave.x));

        // The light, outside the metal only.
        const float3 beams = light(q, p.wave) * smoothstep(-1.0, 1.0, min(cut, open > 0.0 ? 1e3 : d0));
        const float writing = smoothstep(300.0, 430.0, abs(q.x - 960.0)) * smoothstep(210.0, 140.0, q.y);
        c += beams * (1.0 - 0.94 * writing) * (1.0 - 0.85 * open * smoothstep(rimY - 60.0, rimY + 80.0, q.y)) * (1.0 - open * step(1.0, p.well.y));

        if (metal > 0.0) {
            const float2 z = float2(q.x * 0.8, max(q.y - lerp(top, rimY, step(0.001, open)), 0.0) * 0.8 + 392.0);
            float3 wall_ = cubic(p.zinc, p.smooth, min(z, float2(1535.0, 862.0)), 0.0, float2(1536.0, 864.0), float2(1536.0, 864.0)).rgb;
            const float below = smoothstep(780.0, 850.0, z.y);         // deeper than the painting: the same crystals, from another place of it
            if (below > 0.0) wall_ = lerp(wall_, cubic(p.zinc, p.smooth, float2(60.0 + abs(z.x - 700.0), 860.0 - 0.8 * abs(z.y - 1110.0)), 0.0, float2(1536.0, 864.0), float2(1536.0, 864.0)).rgb, below);
            const float3 crystal = linear(wall_);
            const float deep = max(-min(cut, 0.0), 0.0);
            const float arc = atan2(q.x - centre.x, centre.y - q.y) * r;
            const float streak = 0.6 * vnoise(float2(arc * 0.004, deep * 0.075), 502u) + 0.4 * vnoise(float2(arc * 0.011, deep * 0.21), 512u);
            const float3 brass = float3(0.42, 0.185, 0.042) * (0.05 + 0.75 * exp(-deep / 130.0)) * (0.25 + 1.5 * streak)
                               + float3(0.55, 0.62, 1.0) * 0.5 * exp(-deep / 26.0) * smoothstep(300.0, -700.0, q.x - centre.x) * (0.4 + streak);
            float3 m = lerp(brass, crystal * (0.85 + 0.9 * exp(-deep / 120.0)), smoothstep(0.25, 0.8, p.fall.y + 0.001));
            m += crystal * lamp * light_ * 2.6 * exp(-deep / 150.0) + lamp * light_ * 0.10 * exp(-deep / 14.0);
            m *= lerp(1.0, 0.62, open);
            m += (float3(0.35, 0.40, 0.62) * 0.55 + lamp * light_ * 0.7) * exp(-deep * deep / 3.0);            // the edge
            c = lerp(c, m, metal);
            // electrons at home in the metal
            const float home = smoothstep(0.6, 1.0, p.fall.y) * (1.0 - open);
            if (home > 0.0) {
                const float2 g = q / 74.0, i = floor(g);
                const float2 o = 0.5 + 0.34 * float2(sin(p.t * (0.9 + hash1(i, 503u)) + 40.0 * hash1(i, 504u)), cos(p.t * (0.8 + hash1(i, 505u)) + 40.0 * hash1(i, 506u)));
                const float d = length((g - i - o) * 74.0);
                c += home * metal * kElectron * (0.85 * exp(-d * d / 7.0) + 0.10 * exp(-d / 7.0)) * smoothstep(645.0, 690.0, i.y * 74.0 + 37.0);
            }
        }
        // the painted knobs until we are inside them
        if (p.fall.x < 1.0) {
            const float2 g = mid + (q - float2(960.0, 540.0)) / k;
            const float3 room = linear(cubic(p.gap, p.smooth, g, 0.0, float2(1536.0, 864.0), float2(1536.0, 864.0)).rgb) * 0.62;
            c = lerp(room, c, smoothstep(0.62, 0.98, p.fall.x));
            const float here = 1.0 - smoothstep(0.80, 1.0, p.fall.x), px = 1.0 / k;
            // the small spark between the knobs is alive
            const float n = floor(p.t * 23.0), hair = piece(g, float2(761.5, 318.0 + 1.6 * (hash1(float2(n, 1.0), 521u) - 0.5)), float2(773.5, 318.0 + 1.6 * (hash1(float2(n, 2.0), 521u) - 0.5))).x;
            c += here * (0.7 + 0.3 * hash1(float2(n, 3.0), 521u)) * (float3(3.4, 3.7, 5.5) * exp(-hair * hair / 3.0) + float3(0.40, 0.50, 1.0) * (0.55 * exp(-hair / 13.0) + 0.09 * exp(-hair / 70.0)));
            // ultraviolet from the strong spark, at the left: rings that come in; and what they knock out of the brass
            const float2 from = float2(134.0, 290.0); const float r1 = length(g - from), ball = length(g - float2(833.0, 316.0)) - 63.0, ball2 = length(g - float2(702.0, 316.0)) - 63.0;
            const float ring = pow(saturate(0.5 + 0.5 * sin(r1 * 0.42 - p.t * 17.0)), 6.0);
            c += here * kLilac * 0.34 * ring * smoothstep(0.0, 3.0, min(ball, ball2)) * smoothstep(300.0, 420.0, r1) * smoothstep(760.0, 640.0, r1) * exp(-pow(abs(g.y - 312.0) / 74.0, 2.0));
            for (int b = 0; b < 2; ++b) for (int i = 0; i < clamp(p.count, 0, 16); ++i) {
                const float per = 0.62 + 0.4 * hash1(float2(i, b), 522u), ph = p.t / per + hash1(float2(i, b), 523u), m = floor(ph), a = (ph - m) * per;
                const float ang = 3.14159 + 1.5 * (hash1(float2(float(i) + 40.0 * m, b), 524u) - 0.5) + (b == 0 ? 0.15 : 0.0);
                const float2 u = float2(cos(ang), sin(ang)), x = float2(b == 0 ? 833.0 : 702.0, 316.0) + u * (63.0 + 92.0 * a) + float2(0.0, 0.0);
                const float d = length(g - x), size = max(1.5, 1.6 * px), before = smoothstep(0.0, 3.0, length(x - float2(b == 0 ? 702.0 : 833.0, 316.0)) - 63.0);
                c += here * before * smoothstep(0.0, 0.05, a) * smoothstep(per, 0.45 * per, a) * kElectron * (2.4 * exp(-d * d / (size * size)) + 0.22 * exp(-d / (4.0 * size)));
            }
        }

        // The first electrons, straight out of the metal's face.
        if (p.out_.y > 0.0) for (int i = 0; i < clamp(p.count, 0, 24); ++i) {
            const float4 e = p.first[i]; const float a = p.out_.x - e.y;
            if (a < 0.0 || a > 2.6 || e.x < 1.0) continue;
            const float2 v = float2(e.z, -1.0) * e.w, x = float2(e.x, 640.0) + v * a * (1.0 + 0.25 * a);
            c += p.out_.y * electron(q, x, smoothstep(2.6, 1.2, a));
            const float2 s = piece(q, x, x - v * min(a, 0.16));
            c += p.out_.y * kElectron * 0.7 * exp(-s.x * s.x / 4.0) * (1.0 - s.y) * smoothstep(2.4, 0.8, a);
            const float b = length((q - float2(e.x, 640.0)) / float2(1.8, 1.0));
            c += p.out_.y * float3(0.8, 0.85, 1.0) * 0.9 * exp(-b / 9.0) * exp(-9.0 * a);
        }

        // The well on the scale of energy.
        const float feet = open * (1.0 - aside);
        if (open > 0.5) {
            const float in = smoothstep(half, half - 2.0, abs(q.x - 960.0));
            // the sea at its foot: the topmost electrons lie at 0
            const float sea = smoothstep(-1.0, 1.0, q.y - floorY) * in * (1.0 - aside);
            const float2 g = float2(q.x, q.y - floorY) / float2(26.0, 20.0), i = floor(g);
            const float2 o = 0.5 + 0.22 * float2(sin(p.t * 1.7 + 40.0 * hash1(i, 507u)), cos(p.t * 1.4 + 40.0 * hash1(i, 508u)));
            const float d = length((g - i - o) * float2(26.0, 20.0));
            c = lerp(c, float3(0.010, 0.016, 0.050), sea * 0.8 * saturate(2.0 * open - 1.0));
            c += sea * saturate(2.0 * open - 1.0) * kElectron * (0.55 * exp(-d * d / 6.0) + 0.05 * exp(-d / 6.0));
            c += feet * in * lineOf(q.y - floorY, 0.9, float3(0.45, 0.60, 1.0), 0.45, 10.0) * saturate(2.0 * open - 1.0);
        }
        const float2 w1 = (q - float2(270.0, 246.0)) / float2(96.0, 34.0), w2 = (q - float2(270.0, 655.0)) / float2(96.0, 34.0);
        c *= (1.0 - 0.85 * p.plates.x * exp(-dot(w1, w1) * dot(w1, w1))) * (1.0 - 0.85 * p.plates.y * exp(-dot(w2, w2) * dot(w2, w2)));
        return float4(c * p.on + colour.rgb, 1.0);
    }
};

// Over it, everything that is counted: lumps, what they lift, and where they belong.
struct Lumps : IFrameEffect {
    struct Params {
        float t;
        float half_;        // half the width of the well
        float3 red;         // the one red lump: its fall and rise, 0 to 4; the rain; the warmth left
        float4 one;         // the one ultraviolet lump: height, cut, upper piece leaves, strength
        float flown;        // its electron, on its way out
        float crowd;        // clock of the many
        float ceiling_, limit;  // the line no electron passes: strength, eV over the rim
        [Range(0, 255)] int count;   // of the many
        Tex2D many; Sampler exact;   // a table: x and seconds, 16 bits each; under it the depth in eV and which kind
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 q = at.uv * float2(1920.0, 1080.0);
        const float half = p.half_;
        float3 c = 0.0;
        const float3 red = pure(461.0) * 1.27;

        // One red lump.
        if (p.red.x > 0.0 && p.red.x < 4.0) {
            const float x = 826.0, s = p.red.x, h = 461.0 * kEvPerTHz * kEv;
            if (s < 1.0) c += bead(q, float2(x, lerp(300.0, kFloor, s * s)), 9.0, 461.0, smoothstep(0.0, 0.1, s));
            else {
                const float grow = eased(s - 1.0), gone = eased((s - 2.2) / 0.5), fallen = saturate((s - 2.7) / 0.7);
                c += lump(q, x, kFloor, kFloor - h * grow, 30.0, 461.0, 1.15 * (1.0 - gone), p.t);
                c += electron(q, float2(x, kFloor - h * grow * (1.0 - fallen * fallen)), 1.25);
            }
        }
        c += p.red.z * float3(1.0, 0.17, 0.03) * 0.8 * exp(-length((q - float2(826.0, kFloor)) / float2(26.0, 10.0)));
        // A rain of them: every electron to one and the same height.
        if (p.red.y > 0.0) {
            const float x0 = floor((q.x - 372.0) / 23.0);
            for (int j = -2; j <= clamp(p.count, 0, 2); ++j) {
                const float i = x0 + float(j);
                if (i < 2.0 || i > 50.0) continue;           // none over the figure 0
                const float per = 1.75 + 0.5 * hash1(float2(i, 1.0), 509u), ph = p.t / per + hash1(float2(i, 2.0), 510u), n = floor(ph);
                if (hash1(float2(i, n), 511u) > p.red.y) continue;
                c += event(q, 372.0 + 23.0 * (i + 0.5), (ph - n) * per - 0.85, 0.0, 461.0, false, kFloor, 4.3, red, 0.0) * 0.9;
            }
        }
        // One ultraviolet lump, cut by the rim.
        if (p.one.w > 0.0) {
            const float x = 826.0, f = 1180.3, h = f * kEvPerTHz * kEv, e = h * p.one.x, r1 = 4.3 * kEv, lift = 10.0 * p.one.y + 210.0 * p.one.z;
            const float under = p.one.y > 0.0 ? min(e, r1) : e;
            c += p.one.w * lump(q, x, kFloor, kFloor - under, 34.0, f, lerp(1.0, 0.62, p.one.y), p.t);
            if (e > r1 && p.one.y > 0.0) {
                const float a = p.one.w * (1.0 - p.one.z);
                c += a * lump(q, x, kFloor - r1 - lift, kFloor - e - lift, 34.0, f, 1.0, p.t);
                c += a * p.one.y * kElectron * 0.8 * smoothstep(0.7, -0.7, box(q - float2(x, kFloor - 0.5 * (r1 + e) - lift), float2(15.0, 0.5 * (e - r1) - 2.0)));
            }
            { const float2 e0 = float2(x + 250.0 * p.flown * (0.6 + 0.4 * p.flown), kFloor - e - (e > r1 ? lift : 0.0) - 4.0 - 230.0 * p.flown);
              c += electron(q, e0, p.one.w * 1.35 * (1.0 - p.one.z) * smoothstep(1.0, 0.85, p.flown));
              const float tail_ = piece(q, e0, e0 - 46.0 * normalize(float2(250.0, -230.0))).x;
              if (p.flown > 0.02) c += p.one.w * kElectron * 0.7 * smoothstep(1.0, 0.8, p.flown) * exp(-tail_ * tail_ / 4.0); }
            c += p.one.w * p.one.y * lineOf(q.y - (kFloor - r1), 1.0, kGold, 0.9, 10.0) * smoothstep(360.0, 380.0, q.x) * smoothstep(1562.0, 1556.0, q.x);
        }
        // Many, and more, and more.
        if (p.crowd > -1.0) for (int i = 0; i < clamp(p.count, 0, 255); ++i) {
            const float4 e = p.many.SampleLevel(p.exact, float2((float(i) + 0.5) / 256.0, 0.25), 0.0) * 255.0;
            const float x = (e.x * 256.0 + e.y) / 32.0, a = p.crowd - (e.z * 256.0 + e.w) / 512.0;
            if (abs(q.x - x) > 620.0 || a < -0.9 || a > 2.4) continue;
            const float4 k = p.many.SampleLevel(p.exact, float2((float(i) + 0.5) / 256.0, 0.75), 0.0) * 255.0;
            c += smoothstep(625.0, 560.0, abs(q.x - 960.0)) * event(q, x, a, k.x / 255.0, k.y < 0.5 ? 1180.3 : k.y < 1.5 ? -1180.3 : 1249.1, true, kFloor, 4.3, kLilac * 1.25, 1.0);
        }
        if (p.ceiling_ > 0.0) {
            const float y = kFloor - (4.3 + p.limit) * kEv;
            c += p.ceiling_ * kPaper * 0.9 * smoothstep(1.2, 0.3, abs(q.y - y)) * dash(q.x, 16.0, 9.0) * smoothstep(half, half - 8.0, abs(q.x - 960.0));
        }

        return float4(c + colour.rgb, 1.0);
    }
};

// 7. Each colour in its place, and the line through them.
struct Line : IFrameEffect {
    struct Params {
        float t;
        float2 bars;        // eleven colours: strength, spread to their places
        float line, axis;
        float3 rim;         // eV, strength of its line, how bright what stands above it is
        float points[6];
        float corner;       // the right angle under the line
        float dim;          // everything else goes dark
        [Range(0, 12)] int count;
        float on;
        float left;         // only what is left over counts: the line begins at the price
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        if (p.on < 0.002) return colour;
        const float2 q = at.uv * float2(1920.0, 1080.0);
        const float rimLine = kFloor - p.rim.x * kEv;
        float3 c = 0.0; float hide = 0.0;
        // Eleven colours, each to its place; what stands over the rim is what the electron keeps.
        const float rest = 1.0 - p.dim;
        if (p.axis > 0.0) {
            const float ax = smoothstep(kX0 - 34.0, kX0 + 22.0, q.x) * smoothstep(1794.0, 1738.0, q.x), v = kFloor - q.y;
            c += rest * p.axis * (1.0 - 0.6 * p.left) * (ax * lineOf(v, 1.2, lerp(float3(1.0, 0.30, 0.09), kGold, 0.4), 0.8, 14.0) + pure(thz(q.x)) * 1.5 * smoothstep(5.0, 3.6, abs(v + 9.0)));
        }
        if (p.bars.x > 0.0) for (int i = 0; i < clamp(p.count, 0, 12); ++i) {
            const float f = 440.0 + 70.0 * float(i), h = f * kEvPerTHz * kEv;
            const float x = lerp(560.0 + 80.0 * float(i), xOf(f), eased(p.bars.y * 1.3 - 0.025 * float(i)));
            if (abs(q.x - x) > 90.0) continue;
            const float grow = eased(p.bars.x * 3.3 - 0.2 * float(i));
            c += rest * lump(q, x, kFloor, kFloor - h * grow, 20.0, f, 0.9 * smoothstep(0.0, 0.2, grow), p.t);
            const float hi = h * grow - p.rim.x * kEv;
            if (hi > 0.0 && p.bars.y < 0.02) {                      // the more is left, the faster it goes
                const float ph = p.t * 0.75 + 0.31 * float(i), a = ph - floor(ph), y = rimLine - hi - 8.0 - 26.0 * sqrt(hi) * a;
                c += rest * smoothstep(0.9, 1.0, grow) * (1.0 - 50.0 * p.bars.y) * (electron(q, float2(x, y), 1.25 * smoothstep(1.0, 0.6, a)) + kElectron * 0.6 * exp(-(q.x - x) * (q.x - x) / 4.84) * smoothstep(-1.0, 1.0, q.y - y) * smoothstep(9.0 * sqrt(hi), 0.0, q.y - y) * smoothstep(1.0, 0.6, a));
            }
            if (hi > 0.0) c += rest * p.rim.z * kElectron * 0.75 * smoothstep(0.7, -0.7, box(q - float2(x, rimLine - 0.5 * hi), float2(8.5, 0.5 * hi)));
        }
        if (p.rim.y > 0.0) c += rest * p.rim.y * lineOf(q.y - rimLine, 1.0, kGold, 0.85, 12.0) * smoothstep(kX0 - 30.0, kX0 + 30.0, q.x) * smoothstep(1790.0, 1730.0, q.x);
        if (p.line > 0.0) {
            const float under = smoothstep(-6.0, 6.0, q.y - rimLine);
            c += priceLine(q, kFloor, kEv, 1.0, 1250.0 * saturate(p.line), 1.0) * lerp(1.0, 0.16 * dash(q.x, 18.0, 9.0) * saturate(1.0 - 2.4 * p.dim), under * p.left);
        }
        for (int i = 0; i < clamp(p.count, 0, 6); ++i) {
            const float s = p.points[i];
            if (s <= 0.0) continue;
            const float2 x = float2(xOf(kPoint[i].x), kFloor - kEv * kPoint[i].y);
            const float d = length(q - x);
            if (d > 120.0) continue;
            const float drop = eased(s), rr = lerp(30.0, 10.5, drop);
            const float3 tone = lerp(pure(kPoint[i].x) + kLilac * step(800.0, kPoint[i].x), float3(1.0), 0.45);
            { const float cover = rest * smoothstep(rr + 4.0, rr + 2.0, d) * drop; c *= 1.0 - cover; hide = max(hide, cover); }
            c += rest * tone * drop * (2.0 * smoothstep(rr + 0.8, rr - 0.8, d) + 0.35 * exp(-max(d - rr, 0.0) / 9.0));
            c += rest * tone * 0.8 * (1.0 - drop) * smoothstep(2.0, 0.5, abs(d - lerp(90.0, 10.5, drop)));
        }
        if (p.corner > 0.0) {
            const float2 a = float2(xOf(560.0), kFloor - 560.0 * kEvPerTHz * kEv), b = float2(xOf(1000.0), a.y), e = float2(b.x, kFloor - 1000.0 * kEvPerTHz * kEv);
            const float s = p.corner * 2.0;
            const float d = min(piece(q, a, lerp(a, b, saturate(s))).x, s > 1.0 ? piece(q, b, lerp(b, e, saturate(s - 1.0))).x : 1e5);
            c += lineOf(d, 1.1, kPaper, 0.75, 9.0);
            const float2 g = q - b;
            if (s > 1.0) c += kPaper * 0.6 * smoothstep(1.2, 0.3, min(abs(g.x + 20.0) + 1e3 * step(20.0, abs(g.y + 10.0) + 10.0), abs(g.y + 20.0) + 1e3 * step(20.0, abs(g.x + 10.0) + 10.0)));
        }
        return float4(c * p.on + colour.rgb * (1.0 - hide * p.on), 1.0);
    }
};
