import palladion.shader;
import palladion.space;

// ---- Where things are ---------------------------------------------------------------------------------------------------------
// A flat sheet of Europe: Lambert's equal-area map about 47 N 14 E, in radii of the Earth, as europe.py has it.
static const float3 kC = float3(0.6617333, 0.1649900, 0.7313537);
static const float3 kE = float3(-0.2419219, 0.9702957, 0.0);
static const float3 kN = float3(-0.7096280, -0.1769311, 0.6819984);
static const float4 kInner = float4(-0.36, -0.26, 0.36, 0.26);
static const float4 kOuter = float4(-0.80, -0.30, 0.80, 0.70);
static const float3 kPole = float3(0.0481, -0.1545, 0.9868);  // the magnetic one, 80.7 N 72.7 W
static const float kKm = 6371.0;

float2 sheet(float3 n) { return sqrt(2.0 / max(1.0 + dot(n, kC), 1e-4)) * float2(dot(n, kE), dot(n, kN)); }
float3 ball(float2 q) {
    const float r2 = dot(q, q);
    return kC * (1.0 - 0.5 * r2) + (kE * q.x + kN * q.y) * sqrt(max(1.0 - 0.25 * r2, 0.0));
}
float2 within(float4 box, float2 q) { return (q - box.xy) / (box.zw - box.xy); }

// Magnetic longitude and latitude, in hundreds of kilometres.
float2 magnetic(float3 n) {
    const float3 a = normalize(cross(kPole, kC)), b = cross(a, kPole);
    return float2(atan2(dot(n, a), dot(n, b)) * 0.55, asin(clamp(dot(n, kPole), -1.0, 1.0))) * 63.71;
}
static const float kDegree = 1.11195;  // of latitude, in hundreds of kilometres

// ---- The aurora, seen from straight above ----------------------------------------------------------------------------------------
// How far the storm has come over a place: 0 to 1. `south` is the magnetic latitude, in degrees, that it has reached.
float reached(uint seed, float2 m, float south, float t) {
    const float edge = 6.0 * (noise(seed + 5u, float3(m.x * 0.05, m.y * 0.03, t * 0.12), 0.0, 3) - 0.5);
    return smoothstep(-1.6, 2.4, m.y - south * kDegree + edge);
}

struct Curtains : IDataTexel {
    struct Params {
        float t;                    // the aurora's own time
        float south;                // how far it has come, degrees
        [Range(0, 1)] float power;  // 0 a quiet night, 1 the storm
        [Range(0, 99)] int lot;     // which curtains, of all that chance has
    };
    typealias Texel = float4;       // green curtains, red above them, how high the rays go, the hot lower edge

    // Curtains lie where this is a whole number: one behind the other from the south, bent, folded and curled.
    static float order(uint seed, float2 m, float t, float power, float wide) {
        const float a = noise(seed + 1u, float3(m * float2(0.045, 0.060), 0.10 * t), 0.06 * wide, 3) - 0.5;
        const float b = noise(seed + 2u, float3(m * float2(0.15, 0.24), 0.26 * t + 3.0), 0.24 * wide, 3) - 0.5;
        const float c = noise(seed + 3u, float3(m * float2(0.70, 0.90), 0.60 * t + 7.0), 0.9 * wide, 4) - 0.5;
        return (m.y + (4.0 + 5.0 * power) * a + (1.0 + 5.0 * power) * b + (0.20 + 1.7 * power) * c) / 3.1 + 0.20 * t;
    }

    static float4 eval(Params p, uint2 xy, uint2 extent, uint unused) {
        const uint seed = 100u * uint(p.lot);
        const float2 q = lerp(kOuter.xy, kOuter.zw, (float2(xy) + 0.5) / float2(extent));
        const float2 m = magnetic(ball(q));
        const float far = m.y - p.south * kDegree;
        const float over = reached(seed, m, p.south, p.t) * (1.0 - smoothstep(9.0 + 16.0 * p.power, 20.0 + 26.0 * p.power, far));
        if (over <= 0.0) return 0.0;
        const float wide = (kOuter.z - kOuter.x) / float(extent.x) * 63.71, e = 1.5 * wide;
        const float f = order(seed, m, p.t, p.power, wide);
        const float2 slope = float2(order(seed, m + float2(e, 0.0), p.t, p.power, wide), order(seed, m + float2(0.0, e), p.t, p.power, wide)) - f;
        const float arc = floor(f + 0.5), steep = max(length(slope) / e, 0.10);
        const float d = (f - arc) / steep;  // hundreds of kilometres from the middle of the curtain, above 0 on its polar side

        const float own = random(seed, 9u, int3(int(arc), 0, 0));
        const float along = m.x + 4.0 * own;
        const float lit = smoothstep(0.42 - 0.04 * p.power, 0.70, noise(seed + 11u, float3(along * 0.085 + 0.25 * p.t, arc * 5.3, 0.22 * p.t), 0.0, 3)) * (0.35 + 0.95 * own);
        const float slide = (own - 0.5) * 4.0 * p.t;
        const float rays = noise(seed + 12u, float3((along + slide) * 2.2, arc * 7.1, 0.9 * p.t), 2.2 * wide, 3);
        const float fine = noise(seed + 13u, float3((along + 1.7 * slide) * 8.0, arc * 3.7, 1.7 * p.t), 8.0 * wide, 2);
        const float some = saturate(1.9 * rays - 0.45);
        const float ray = some * some * (0.35 + 1.3 * fine);
        const float sharp = max(0.050, 0.7 * wide);
        const float line = (1.0 - smoothstep(0.26, 0.48, abs(f - arc))) * (d < 0.0 ? exp(-d * d / (sharp * sharp)) : 0.8 * exp(-d / 0.10) + 0.2 * exp(-d / 0.45));
        const float veil = noise(seed + 14u, float3(m * float2(0.16, 0.30), 0.3 * p.t), 0.0, 4);
        const float haze = smoothstep(0.45, 0.85, veil);
        const float patch = 0.30 + 1.05 * smoothstep(0.36, 0.62, noise(seed + 16u, float3(m.x * 0.055 + 0.16 * p.t, m.y * 0.02, 0.13 * p.t), 0.0, 2));
        const float green = over * patch * (line * lit * (0.55 + 1.9 * ray) + 0.024 * haze);
        const float tall = noise(seed + 15u, float3(m * float2(0.30, 0.12) + float2(0.5 * p.t, 0.0), 0.2 * p.t), 0.0, 3);
        const float red = over * patch * p.power * (0.05 * haze + lit * exp(-abs(d) / 0.28) * (0.08 + 1.7 * some)) * smoothstep(0.36, 0.66, tall);
        return float4(green, red, 0.28 + 1.1 * some * tall, over * patch * line * lit * smoothstep(0.20, 0.9, ray) * p.power);
    }
};

// The same, each texel the mean of what lies about it: for steps longer than a curtain is thick.
struct Wider : IDataTexel {
    struct Params { Tex2D fine; Sampler smooth; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 h = 1.0 / float2(extent), uv = (float2(xy) + 0.5) * h;
        float4 sum = 0.0;
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 4; ++i) sum += p.fine.SampleLevel(p.smooth, uv + (float2(i, j) - 1.5) * 0.25 * h, 0.0);
        return sum / 16.0;
    }
};

// ---- The ground ---------------------------------------------------------------------------------------------------------------
struct Night : ISurfaceMaterial {
    struct Params {
        Tex2D light0, light1, light2;  // the lights of the inner sheet, each half as fine as the one before
        Tex2D far0, far1;              // and of the outer
        Tex2D land, high, fails;
        Tex2D glow;                    // the aurora, wide
        Sampler smooth;
        float t, south, power;
        [Range(0, 99)] int lot;
        float3 moon, eye;              // where it stands, and we
        float lamps, shine;            // how bright the towns are, and how much of the aurora falls on the ground
    };
    static const uint reads = 0;

    static int2 district(float2 q) {  // the few streets that a place belongs to: the nearest of points strewn over the sheet, 4 km apart
        const float2 at = q / 0.00065;
        const int2 cell = int2(floor(at));
        int2 best = cell;
        float least = 9.0;
        for (int k = 0; k < 9; ++k) {
            const int2 other = cell + int2(k % 3 - 1, k / 3 - 1);
            const float2 off = float2(other) + float2(random(39u, 0u, int3(other, 0)), random(39u, 1u, int3(other, 0))) - at;
            if (dot(off, off) < least) { least = dot(off, off); best = other; }
        }
        return best;
    }

    static float lights(Params p, float2 q, float wide) {
        const float2 a = within(kInner, q), b = within(kOuter, q);
        const float2 edge = min(a, 1.0 - a);
        const float in_ = saturate(min(edge.x, edge.y) * 30.0);
        const float fine = log2(max(wide / (0.72 / 5760.0), 1.0));
        float v = 0.0;
        if (in_ > 0.0) {
            const float l0 = p.light0.SampleLevel(p.smooth, a, 0.0).x, l1 = p.light1.SampleLevel(p.smooth, a, 0.0).x, l2 = p.light2.SampleLevel(p.smooth, a, 0.0).x;
            v = fine < 1.0 ? lerp(l0, l1, fine) : lerp(l1, l2, saturate(fine - 1.0));
        }
        if (in_ < 1.0) v = lerp(lerp(p.far0.SampleLevel(p.smooth, b, 0.0).x, p.far1.SampleLevel(p.smooth, b, 0.0).x, saturate(fine - 2.0)), v, in_);
        return v;
    }

    static float3 whirl(float3 n, float3 eye, float reach, float turn) {  // the air round a low, wound up
        const float r = length(n - eye) / reach, a = turn * exp(-r * r) + 0.7 * turn * exp(-3.0 * r);
        return n * cos(a) + cross(eye, n) * sin(a) + eye * dot(eye, n) * (1.0 - cos(a));
    }

    static float cloud(float3 n, float t, float wide) {      // how thick it is, from 0
        const float3 wound = whirl(whirl(n, float3(0.598, -0.189, 0.779), 0.17, 2.9), float3(0.548, 0.440, 0.711), 0.12, 2.3);
        const float3 drift = float3(0.0, 0.0011 * t, 0.0);
        const float3 bend = float3(noise(31u, wound * 9.0, 0.0, 4), noise(32u, wound * 9.0, 0.0, 4), noise(33u, wound * 9.0, 0.0, 4)) - 0.5;
        const float cover = noise(34u, (wound + drift) * 9.5 + 1.3 * bend, 0.0, 4);
        const float torn = noise(35u, (n + drift) * 40.0 + 2.4 * bend, 40.0 * wide, 9);
        const float cells = noise(36u, (n + drift) * 260.0, 260.0 * wide, 4);
        const float3 here = n - float3(0.727, 0.161, 0.668);                 // Italy lies clear
        return max(2.0 * cover + 2.2 * torn + 0.45 * cells - 2.52 - 0.30 * exp(-dot(here, here) / 0.022), 0.0);
    }

    static Material eval(Params p, MaterialPoint at) {
        const float3 n = normalize(at.own);
        const float2 q = sheet(n), dx = sheet(normalize(n + at.ownX)) - q, dy = sheet(normalize(n + at.ownY)) - q;
        const bool flip = dot(dx, dx) > dot(dy, dy);
        const float2 major = flip ? dx : dy;
        const float2 other = flip ? dy : dx;
        const float longer = max(length(major), 1e-7), shorter = max(abs(major.x * other.y - major.y * other.x) / longer, 1e-7);
        const int taps = clamp(int(ceil(longer / shorter)), 1, 12);
        const float wide = max(shorter, longer / float(taps));
        const float2 b = within(kOuter, q);

        const float land = p.land.SampleLevel(p.smooth, b, 0.0).x, high = p.high.SampleLevel(p.smooth, b, 0.0).x;
        const float pixel = length(at.ownY);
        const float thick = cloud(n, p.t, pixel), c = 1.0 - exp(-1.9 * thick);
        const float3 toMoon = normalize(p.moon);
        const float3 side = normalize(toMoon - n * dot(toMoon, n) + 1e-5);
        const float shade = clamp(0.30 + 0.75 * thick + 1.9 * (thick - cloud(normalize(n + 0.0030 * side), p.t, pixel)), 0.26, 1.5) * (0.55 + 0.9 * noise(46u, n * 170.0, 170.0 * pixel, 5));

        // The towns: by districts they flare, stutter and go out.
        float seen = 0.0;
        for (int i = 0; i < 12; ++i) {
            if (i >= taps) break;
            seen += lights(p, q + major * ((float(i) + 0.5) / float(taps) - 0.5), wide);
        }
        seen /= float(taps);
        const float haze = lights(p, q, 0.0011) * 0.5 + 0.5 * p.far1.SampleLevel(p.smooth, b, 0.0).x;
        const int2 own = district(q);
        const float since = p.t - p.fails.SampleLevel(p.smooth, b, 0.0).x + 0.42 * (random(40u, 0u, int3(own, 0)) - 0.5);
        const float chance = random(41u, 0u, int3(own, int(floor(p.t * 20.0))));
        const float before = smoothstep(-0.38, -0.08, since) * step(since, 0.0);
        const float on = since < 0.0 ? 1.0 - 0.35 * smoothstep(-0.75, -0.2, since) + before * (1.5 * chance - 0.50) : 0.0;
        const float flash = 1.5 * smoothstep(-0.05, 0.0, since) * exp(-max(since, 0.0) / 0.040);
        const float ember = 0.010 * step(0.0, since);
        const float hue = noise(42u, n * 55.0, 0.0, 3);
        const float3 amber = float3(1.0, 0.50, 0.16), white = float3(1.0, 0.80, 0.55), spark = float3(0.55, 0.85, 1.0);
        float3 lamp = lerp(amber, white, saturate(1.8 * (hue - 0.42) + 0.55 * saturate(seen)));
        lamp = lerp(lamp, spark, saturate(0.9 * flash));
        const float3 towns = p.lamps * lamp * (seen * (1.0 - 0.80 * c) + 0.16 * haze * (0.5 + 1.2 * c)) * (on + flash + ember);

        // Moonlight, and the aurora's own.
        const float moon = saturate(dot(n, toMoon));
        const float grain = noise(43u, n * 90.0, 90.0 * pixel, 5);
        const float3 soil = lerp(float3(0.0016, 0.0036, 0.0085), float3(0.010, 0.0125, 0.0155) * (0.5 + grain), land);
        const float rock = noise(47u, n * 230.0, 230.0 * pixel, 7), beside = noise(47u, (n + 0.0010 * side) * 230.0, 230.0 * pixel, 7);
        const float white_ = smoothstep(0.40, 0.85, high * (0.45 + 0.75 * rock)) * clamp(0.50 + 4.5 * (rock - beside), 0.06, 1.5);
        const float3 snow = float3(0.050, 0.060, 0.078) * white_;
        float3 light = (soil + snow * land) * (0.35 + moon);
        light = lerp(light, float3(0.060, 0.073, 0.096) * (0.25 + moon) * shade, 0.85 * c);

        const float4 sky = p.glow.SampleLevel(p.smooth, b, 0.0);
        const float over = reached(100u * uint(p.lot), magnetic(n) + float2(0.0, 2.0), p.south, p.t) * p.power;
        const float3 fall = float3(0.06, 0.60, 0.24) * (0.035 * over + 1.3 * sky.x) + float3(0.62, 0.03, 0.08) * (0.030 * over + 0.5 * sky.y);
        light += p.shine * fall * (lerp(0.02, 0.10, land) + 0.55 * c * shade + 0.35 * land * white_);

        // The sea mirrors the moon, and the aurora once it stands behind it.
        const float3 half_ = normalize(toMoon + normalize(p.eye - n) + 1e-5);
        const float swell = noise(44u, n * 420.0, 420.0 * pixel, 3), slick = noise(45u, n * 26.0, 0.0, 4);
        const float glint = exp(-(1.0 - saturate(dot(n, half_))) / 0.016) * (0.62 + 0.76 * slick) * (0.95 + 0.10 * swell);
        light += (1.0 - land) * (1.0 - 0.9 * c) * glint * (float3(0.026, 0.035, 0.050) + p.shine * over * float3(0.010, 0.028, 0.021));
        return metalRough(float3(0.0), 0.0, 1.0).emitting(light + towns);
    }
};

// ---- The air: dawn behind the edge of the world, the aurora, the stars -----------------------------------------------------------
struct Sky : IAlongRay {
    struct Params {
        Tex2D fine, wider;
        Sampler smooth;
        float3 sun;                 // where it stands
        float dawn, flare, disc;    // how bright its light in the air is, the flash, and the sun itself
        float green, red, violet;
        float stars;
        float3 ahead, side;         // the way we look, and what is right of it
        float tick;                 // the frame's number
        float wave, burst;          // how far the plasma has come from the sun, in radians, and how bright it is
    };

    static float2 sphere(float3 o, float3 d, float r) {  // where a ray enters and leaves a ball about the middle; the first above the second where it misses
        const float b = dot(o, d), h = b * b - dot(o, o) + r * r;
        if (h <= 0.0) return float2(1e9, -1e9);
        const float s = sqrt(h);
        return float2(-b - s, -b + s);
    }

    // What a curtain sends at a height, in radii.
    static float3 burn(Params p, float3 at, float stride, float aloft) {  // `aloft`: 1 before the sky, 0 before the ground
        const float r = length(at), h = (r - 1.0) * kKm / 1.45;  // drawn 1.45 times as high as it is
        const float2 uv = within(kOuter, sheet(at / r + kPole * (h - 110.0) * 0.000035));
        if (any(uv < 0.0) || any(uv > 1.0)) return 0.0;
        const float4 v = lerp(p.fine.SampleLevel(p.smooth, uv, 0.0), p.wider.SampleLevel(p.smooth, uv, 0.0), saturate(stride * 200.0 - 0.7));
        const float low = smoothstep(92.0, 106.0, h);
        const float green = low * (exp(-max(h - 106.0, 0.0) / (9.0 + 40.0 * v.z)) + 1.1 * exp(-max(h - 106.0, 0.0) / 5.0));
        const float red = smoothstep(125.0, 225.0, h) * exp(-max(h - 215.0, 0.0) / (30.0 + 75.0 * v.z));
        const float hot = exp(-(h - 97.0) * (h - 97.0) / 36.0);
        const float tips = smoothstep(130.0, 220.0, h) * exp(-max(h - 200.0, 0.0) / 80.0) * v.z;
        return p.green * float3(0.10, 1.0, 0.36) * v.x * green + p.red * (0.35 + 0.65 * aloft) * float3(1.0, 0.02, 0.08) * v.y * red
               + p.violet * (float3(1.0, 0.14, 0.60) * v.w * hot + float3(0.40, 0.10, 0.9) * 0.12 * v.x * tips);
    }

    static Along eval(Params p, Ray ray, uint seed) {
        const float3 o = ray.at(0.0), d = normalize(ray.at(1.0) - o);
        const float unit = length(ray.at(1.0) - o);
        const float2 globe = sphere(o, d, 1.0);
        const bool hits = globe.x < globe.y;
        float3 light = 0.0, through = 1.0;
        const float3 front = normalize(p.ahead), right = normalize(p.side), head = cross(right, front);
        const float2 screen = float2(dot(d, right), dot(d, head)) / (max(dot(d, front), 0.1) * max(ray.pixel(1.0) / unit, 1e-6));
        const float dither = frac(52.9829189 * frac(dot(floor(screen) + 4000.0 + 5.588238 * float(int(p.tick) % 64), float2(0.06711056, 0.00583715))));
        const float middle = -dot(o, d);  // where the ray passes nearest to the middle of the Earth, and how high it passes there
        const float close = sqrt(max(dot(o, o) - middle * middle, 0.0)) - 1.0;
        const float past = smoothstep(0.0, 1.6 * max(ray.pixel(1.0) / unit, 1e-5) * max(middle, 0.1), close);  // what lies beyond that comes in over a pixel

        // The aurora: down through its shell, and up again behind the horizon.
        const float top = 1.0 + 620.0 * 1.45 / kKm, foot = 1.0 + 90.0 * 1.45 / kKm;
        const float2 shell = sphere(o, d, top), under = sphere(o, d, foot);
        if (shell.x < shell.y) {
            const bool sinks = under.x < under.y;
            const float a = max(shell.x, 0.0), b = max(sinks ? under.x : shell.y, a);
            const int count = hits ? 220 : 520;
            const float stride = (b - a) / float(count);
            float3 sum = 0.0;
            for (int i = 0; i < 520; ++i) {
                if (i >= count) break;
                sum += stride * burn(p, o + d * (a + (float(i) + dither) * stride), stride, hits ? 0.0 : 1.0);
            }
            if (sinks && !hits) {
                const float again = max(shell.y - under.y, 0.0) / 240.0;
                for (int i = 0; i < 240; ++i) sum += past * again * burn(p, o + d * (under.y + (float(i) + dither) * again), again, 1.0);
            }
            const float most = max(max(sum.r, sum.g), max(sum.b, 1e-5));       // where many curtains lie behind one another they keep their colour
            light += sum * (1.0 - exp(-most / 1.1)) * 1.1 / most;
        }

        // The air itself: what of the sun's light gets round the edge of the world, and the thin glow that it has all night.
        const float deep = 13.0 / kKm;                      // its height of a third, drawn 1.6 times as deep
        const float2 air = sphere(o, d, 1.0 + 9.0 * deep);
        if (air.x < air.y) {
            const float a = max(air.x, 0.0), b = max(hits ? globe.x : air.y, a);
            const float stride = (b - a) / 40.0;
            const float3 sun = normalize(p.sun), blue = float3(0.048, 0.118, 0.285);
            const float ahead = saturate(dot(d, sun));
            const float round = 0.16 + 0.60 * pow(ahead + 1e-4, 9.0) + 2.6 * pow(ahead + 1e-4, 60.0) + 9.0 * pow(ahead + 1e-4, 700.0);
            float3 lit = 0.0, thick = 0.0;
            for (int i = 0; i < 40; ++i) {
                const float3 at = o + d * (a + (float(i) + 0.5) * stride);
                const float r = length(at), much = exp(-(r - 1.0) / deep) * stride / deep * (a + (float(i) + 0.5) * stride > middle ? past : 1.0);
                const float to = dot(at, sun), pass = length(at - to * sun) - 1.0;
                const float long_ = to < 0.0 ? 56.0 * exp(-max(pass, -0.01) / deep) : 20.0 * exp(-(r - 1.0) / deep);
                const float shadow = to < 0.0 ? smoothstep(-0.0012, 0.0006, pass) : 1.0;
                thick += blue * much;
                lit += (blue + 0.030 * round) * much * exp(-blue * long_ - thick) * shadow;
            }
            light += p.dawn * (1.0 + p.flare * (0.15 + pow(ahead + 1e-4, 24.0))) * round * lit;
            through *= exp(-0.55 * thick);
        }
        const float2 edge = sphere(o, d, 1.0 + 100.0 * 1.45 / kKm);
        
        if (!hits && dot(o, d) < 0.0) light += float3(0.10, 0.13, 0.045) * 0.13 * exp(-(close * kKm / 1.45 - 88.0) * (close * kKm / 1.45 - 88.0) / 81.0) + float3(0.10, 0.13, 0.045) * 0.030 * smoothstep(100.0, 80.0, close * kKm / 1.45);

        if (!hits) {
            for (int k = 0; k < 2; ++k) {
                const float many = k == 0 ? 62.0 : 128.0;
                const float3 cell = floor(d * many);
                const int3 id = int3(cell);
                const uint lot = 77u + uint(k);
                const float3 spot = normalize(cell + 0.15 + 0.7 * float3(random(lot, 0u, id), random(lot, 1u, id), random(lot, 2u, id)));
                const float size = max(0.62 * ray.pixel(1.0) / unit, 0.00022);
                const float away = length(cross(d, spot)) / size;
                const float bright = (k == 0 ? 0.013 : 0.007) * pow(random(lot, 3u, id) + 0.02, k == 0 ? -1.2 : -0.7) * step(random(lot, 4u, id), 0.75);
                const float tint = random(lot, 5u, id);
                light += p.stars * min(bright, 1.4) * exp(-0.5 * away * away) * lerp(float3(1.0, 0.82, 0.62), float3(0.72, 0.84, 1.0), tint) * through * smoothstep(0.0, 0.03, close);
            }
            if (p.burst > 0.0 && p.wave > 0.001) {
                const float3 toSun = normalize(p.sun), off = d - toSun;
                const float far = length(off) / p.wave;
                const float3 turn = float3(dot(off, right), dot(off, head), 0.0) / max(length(off), 1e-5);
                const float threads = noise(91u, turn * 9.0 + float3(0.0, 0.0, 1.3 * far), 0.0, 6), loops = noise(92u, turn * 1.3 + float3(0.0, 0.0, 0.8 * far), 0.0, 3);
                const float reach = 0.78 + 0.44 * loops, gap = far - reach;
                const float skin = gap < 0.0 ? 0.75 * exp(gap / 0.07) + 0.25 * exp(gap / 0.35) : exp(-gap * gap / 0.010);     // its front, bright, with a soft edge
                const float heart = exp(-(far - 0.42 - 0.3 * (loops - 0.5)) * (far - 0.42 - 0.3 * (loops - 0.5)) / 0.012);      // and the cloud that it drives before it
                const float thread = 1.0 - abs(2.0 * threads - 1.0);
                const float uneven = 0.45 + 1.1 * smoothstep(0.25, 0.75, noise(93u, turn * 1.7 + 5.0, 0.0, 3));
                const float shine = uneven * (0.62 * skin * (0.45 + 0.75 * thread * thread * thread) + 0.42 * heart * (0.30 + 1.0 * thread * thread * thread));
                light += p.burst * shine * lerp(float3(1.0, 0.80, 0.56), float3(1.0, 0.52, 0.34), saturate(far)) * through * past;
            }
        }

        // The sun itself, and what a lens makes of it: a veil, rays, a streak.
        const float3 sun = normalize(p.sun);
        const float angle = length(cross(d, sun)) + 4.0 * step(dot(d, sun), 0.0), pixel = max(ray.pixel(1.0) / unit, 1e-5);
        if (!hits) light += p.disc * (1.0 + p.flare) * float3(1.0, 0.90, 0.74) * smoothstep(0.0050 + pixel, 0.0050 - pixel, angle) * through;
        const float pass = sqrt(max(dot(o, o) - dot(o, sun) * dot(o, sun), 0.0)) - 1.0;
        const float seen = smoothstep(-0.0055, 0.0055, pass);
        if (seen > 0.0) {
            const float3 across = right, up = head, off = d - sun;
            const float x = dot(off, across), y = dot(off, up);
            float star = 0.0;
            for (int k = 0; k < 4; ++k) {
                const float a = 0.32 + 0.7853982 * float(k), l = abs(x * cos(a) + y * sin(a)), w = abs(y * cos(a) - x * sin(a));
                star += ((k & 1) == 0 ? 1.0 : 0.45) * exp(-l / 0.030) * exp(-w / (0.00045 + 0.018 * l));
            }
            const float veil = 0.00016 / (angle * angle + 0.00016) + 0.020 * exp(-angle / 0.10) + 0.006 * exp(-angle / 0.45);
            const float streak = 0.10 * exp(-abs(y) / 0.0011) * exp(-abs(x) / 0.16);
            const float3 warm = lerp(float3(1.0, 0.52, 0.22), float3(1.0, 0.93, 0.84), smoothstep(-0.002, 0.007, pass));
            light += seen * (0.35 + p.flare) * (warm * (0.55 * veil + 0.38 * star) + float3(0.45, 0.65, 1.0) * streak);
        }
        return Along(light, saturate(through));
    }
};
