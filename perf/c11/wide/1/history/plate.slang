// A night cut in copper: every surface is ink, and light on it is lines, thicker where there is more. The lines lie on
// the things and go with them; their number is halved or doubled with the distance, so that they stay as far apart in
// the picture. Moonlight is the paper's colour, the lanterns' is gold.
import palladion.shader;

static const float3 INK = float3(0.0040, 0.0068, 0.0140);
static const float3 PAPER = float3(0.800, 0.720, 0.540);
static const float3 GOLD = float3(0.800, 0.345, 0.050);
static const float3 AIR = float3(0.0300, 0.0480, 0.0720);     // what the distance and the mist are washed with

// ---------------------------------------------------------------- what the look does to light, undone: `c` is what is seen
float3 seen(float3 c) {
    const float low = min(c.r, min(c.g, c.b));
    const float x = low < 0.04 ? sqrt(max(low, 0.0) / 6.25) : low + 0.04;
    float3 e = c + (x - low);
    const float peak = max(e.r, max(e.g, e.b));
    if (peak > 0.76) e *= (0.0576 / (1.0 - min(peak, 0.985)) + 0.52) / peak;
    return e / 0.833;
}

// ---------------------------------------------------------------- noise
float field(float2 p, uint number) {
    const int2 i = int2(floor(p));
    const float2 f = p - floor(p), t = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float4 v;
    for (int k = 0; k < 4; ++k) v[k] = random(1775u, number, int3(i + int2(k & 1, k >> 1), 0));
    return lerp(lerp(v.x, v.y, t.x), lerp(v.z, v.w, t.x), t.y);
}
float cloudy(float2 p, uint number, int octaves) {
    float sum = 0.0, part = 0.5, all = 0.0;
    float2 q = p;
    for (int k = 0; k < 6; ++k) {
        if (k >= octaves) break;
        sum += part * field(q, number + uint(k));
        all += part;
        part *= 0.5;
        q = float2(1.62 * q.x + 1.18 * q.y, -1.18 * q.x + 1.62 * q.y) + 7.3;
    }
    return sum / all;
}

// ---------------------------------------------------------------- lines
// How much of a pixel, `w` wide, a line covers whose middle is `d` away and which is 2 h thick.
float stroke(float d, float h, float w) { return saturate((min(h, d + 0.5 * w) - max(-h, d - 0.5 * w)) / w); }

struct Ruling { float wide; float between; };  // from line to line, and how strong each second line is
Ruling ruling(float apart) {
    const float level = log2(max(apart, 1e-6)), whole = floor(level);
    Ruling r;
    r.wide = exp2(whole + 1.0);
    r.between = 1.0 - smoothstep(0.1, 0.9, level - whole);
    return r;
}
// The share of light at `c`, which counts metres across the lines; `w` is its change over a pixel, `apart` the lines' in pixels.
float engraved(float c, float w, float apart, float tone) {
    const Ruling r = ruling(apart * w);
    const float t = saturate(tone);
    const float main = t * r.wide / (1.0 + r.between);
    const float d = abs(c - r.wide * round(c / r.wide));
    return saturate(stroke(d, 0.5 * main, w) + stroke(0.5 * r.wide - d, 0.5 * main * r.between, w));
}

float3 toned(float cover, float gold, float3 ink) { return lerp(ink, lerp(PAPER, GOLD, saturate(gold)), cover); }

float pixel(float3 eye, MaterialPoint at) {  // the angle that a pixel sees
    return max(length(normalize(at.position + at.positionX - eye) - normalize(at.position - eye)), 1e-7);
}

// ---------------------------------------------------------------- things: hulls, houses, people
struct Cut : ISurfaceMaterial {
    struct Params {
        float3 eye;
        float apart;        // the lines' distance, an angle
        float moon;
        float2 lamps;       // how bright each lantern is
        float4 lampA, lampB;
        float near;         // 1 for what is close: more shape, a rim of light, no air before it
        float glow;         // gold from the steeple on what looks that way
        float air;          // how much of the night's air lies before it
        float gain;
        float time;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 P = at.position, V = normalize(P - p.eye), N = at.normal;
        const float away = length(P - p.eye), mark = at.uv.y;
        const float facing = dot(N, normalize(float3(-0.74, 0.22, 0.64)));
        const float edge = 1.0 - saturate(-dot(N, V));
        const float rim = pow(edge, 2.2) * saturate(0.35 - 0.9 * N.x + 0.5 * N.z);
        // the burin presses harder here and lighter there
        const float hand = lerp(cloudy(P.xz * 0.16 + P.y * 0.11, 30u, 3), cloudy(at.own.xz * 5.0 + at.own.y * 4.0, 30u, 3), p.near);
        const float press = 0.45 + 1.10 * hand;
        float light = p.moon * (p.gain * 0.95 * smoothstep(-0.05, 0.95, facing) * press + p.near * 0.75 * rim);

        // the lanterns, on the steeple about them and, from afar, on whoever looks at them
        const float3 toA = p.lampA.xyz - P, toB = p.lampB.xyz - P;
        const float a = length(toA), b = length(toB);
        float gold = p.lamps.x * (0.35 + 0.65 * saturate(dot(N, toA / a))) * exp(-a / 2.4) * 1.5;
        gold += p.lamps.y * (0.35 + 0.65 * saturate(dot(N, toB / b))) * exp(-b / 2.4) * 1.5;
        gold += (p.lamps.x + p.lamps.y) * 0.06 * exp(-min(a, b) / 11.0);
        gold += p.glow * 0.45 * (p.lamps.x + p.lamps.y) * pow(edge, 1.8) * saturate(0.25 + 0.8 * N.x + 0.35 * N.z);

        float3 colour;
        if (mark < -5.0) {
            colour = toned(saturate(gold * 0.30), 1.0, INK * 0.5);
        } else {
            const bool flat = mark > 5.0, spar = mark > 15.0;
            const float own = flat ? mark - 10.0 : mark;
            float tone;
            if (spar) tone = 0.95 * p.moon * smoothstep(0.62, 0.90, facing);
            else if (flat) tone = 1.4 * own * (0.25 + 0.75 * p.moon) * (0.50 + 0.85 * saturate(facing + 0.15));
            else tone = (0.115 + 0.8 * own) * press * press * p.gain * (0.30 + 0.70 * p.moon) * (0.55 + 0.45 * saturate(facing + 0.5)) + light;
            tone = saturate(tone);
            const float all = saturate(tone + gold), share = gold / max(tone + gold, 1e-4);
            const float w = max(length(float2(at.uvX.x, at.uvY.x)), 1e-6);
            const float wobble = p.near > 0.5 ? 0.004 * field(at.own.xz * 6.0, 40u) : 0.10 * field(P.xz * 0.35 + P.y, 40u);
            const float cover = flat ? all : engraved(at.uv.x + wobble, w, p.apart / pixel(p.eye, at), all);
            colour = toned(cover, share, INK);
        }
        // air
        const float veil = p.air * (0.16 + 0.50 * saturate((away - 150.0) / 220.0) + 0.95 * exp(-max(P.z - 0.5, 0.0) / (1.2 + 7.0 * cloudy(float2(P.x * 0.030 - 0.045 * p.time, P.y * 0.02), 35u, 3))));
        const float across = max(length(float2(at.positionX.z, at.positionY.z)), pixel(p.eye, at) * away * 0.5);
        const float mist = engraved(P.z + 0.10 * field(P.xy * 0.12, 41u), across, p.apart / pixel(p.eye, at), (0.05 + 0.11 * cloudy(float2(P.x * 0.022 - 0.05 * p.time, P.z * 0.10), 36u, 3)) * (0.3 + 0.7 * p.moon));
        colour = lerp(colour, lerp(AIR * (0.30 + 0.45 * p.moon), PAPER * 0.55, mist * smoothstep(0.40, 0.85, veil)), saturate(veil));
        return metalRough(float3(0.0), 0.0, 1.0).emitting(seen(colour));
    }
};

// ---------------------------------------------------------------- his cloak: its lines go round him and sag between the folds
struct Cloth : ISurfaceMaterial {
    struct Params {
        float3 eye;
        float apart;
        float moon;
        float2 lamps;
        float4 lampA, lampB;
        float cape;
        float girth;        // metres round it
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 P = at.position, V = normalize(P - p.eye), N = at.normal;
        const float facing = dot(N, normalize(float3(-0.86, -0.10, 0.50)));
        const float edge = 1.0 - saturate(-dot(N, V));
        const float rim = pow(edge, 2.4) * saturate(0.10 - 1.0 * N.x + 0.35 * N.z);
        const float moon = p.moon * (0.26 * smoothstep(0.45, 1.0, facing) + 0.95 * rim) + 0.02 * p.cape * p.moon;
        const float gold = 0.46 * (p.lamps.x + p.lamps.y) * pow(edge, 1.5) * saturate(0.10 + 0.95 * N.x + 0.25 * N.z);
        const float c = at.uv.x * p.girth, w = max(length(float2(at.uvX.x, at.uvY.x)) * p.girth, 1e-6);
        const float all = saturate(moon + gold);
        const float cover = engraved(c + 0.02 * at.uv.y, w, 0.62 * p.apart / pixel(p.eye, at), all);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(seen(toned(cover, gold / max(moon + gold, 1e-4), INK * 0.8)));
    }
};

// ---------------------------------------------------------------- the sky
struct Sky : ISurfaceMaterial {
    struct Params {
        float3 eye;
        float apart;
        float moon;
        float time;
        float2 at_moon;     // where the moon stands: across and up for each metre away
        float2 at_lamp;
        float bare;         // how far the cloud has gone from before the moon
        float gold;
        float reach;        // how far the gold has gone
    };
    static const uint reads = 0;

    static float cover(float2 q, float time) {  // how thick the cloud is
        const float2 p = float2(q.x * 0.55 - 0.020 * time, q.y * 1.25);
        const float2 bend = float2(cloudy(p * 0.9 + 3.1, 60u, 3), cloudy(p * 0.9 + 11.7, 70u, 3)) - 0.5;
        return cloudy(p + 1.3 * bend, 50u, 5);
    }
    static float rings(float2 q, float2 m, float c) { return length(q - m) + 0.42 * (c - 0.5) + 0.05 * (field(q * 2.3, 90u) - 0.5); }
    static Material eval(Params p, MaterialPoint at) {
        const float k = 14.93;
        const float3 d = at.position - p.eye;
        const float2 q = d.xz / d.y * k, m = p.at_moon * k, l = p.at_lamp * k;
        const float w = length(at.positionX) / d.y * k;
        const float2 v = q - m;
        const float r = length(v);

        const float c = cover(q, p.time), toward = cover(q - v / max(r, 0.2) * 0.22, p.time);
        const float cloud = smoothstep(0.42, 0.66, c), lit = saturate(0.5 + 6.0 * (c - toward));
        const float halo = exp(-r / 1.7), wide = exp(-r / 5.5);
        float tone = 0.040 + 0.05 * exp(-max(q.y, 0.0) / 1.2) + 0.05 * wide;
        tone += halo * 0.40 * (1.0 - 0.55 * cloud);
        tone += cloud * lit * (0.50 * halo + 0.30 * wide) + cloud * 0.03;
        tone *= (0.16 + 0.84 * p.moon) * lerp(1.0, 0.66, smoothstep(1.5, 7.0, r));

        const float g = length(q - l);
        const float gold = p.gold * (0.55 * exp(-g / 0.42) + 0.16 * exp(-g / 1.5)) * smoothstep(0.0, 0.8, p.reach - g);

        // the lines run round the moon and bend with the clouds
        const float bent = rings(q, m, c);
        const float2 qx = (at.positionX.xz) / d.y * k, qy = (at.positionY.xz) / d.y * k;
        const float wide_x = rings(q + qx, m, cover(q + qx, p.time)) - bent, wide_y = rings(q + qy, m, cover(q + qy, p.time)) - bent;
        const float lw = max(length(float2(wide_x, wide_y)), 0.3 * w);
        const float all = saturate(tone + gold);
        const float apart = p.apart * k;
        const float f = abs(bent / apart - round(bent / apart)) * apart;
        float3 colour = toned(stroke(f, 0.5 * all * apart, lw), gold / max(tone + gold, 1e-4), INK * float3(1.0, 1.25, 1.6));

        // stars, where it is clear and dark
        const int2 cell = int2(floor(q * 1.6));
        for (int i = 0; i < 1; ++i) {
            const float2 s = (float2(cell) + 0.2 + 0.6 * float2(random(5u, 1u, int3(cell, 0)), random(5u, 2u, int3(cell, 0)))) / 1.6;
            const float size = 0.007 + 0.016 * pow(random(5u, 3u, int3(cell, 0)), 5.0);
            const float shows = step(0.45, random(5u, 4u, int3(cell, 0))) * (1.0 - smoothstep(0.35, 0.55, c)) * smoothstep(0.8, 2.6, r) * smoothstep(0.3, 1.8, q.y);
            colour = lerp(colour, PAPER, shows * saturate((size - length(q - s)) / w + 0.5));
        }

        // the moon: its face in lines of its own
        const float R = 0.40;
        const float disc = saturate((R - r) / w + 0.5);
        const float2 n = v / R;
        const float sea = smoothstep(0.46, 0.62, cloudy(n * 1.25 + 4.4, 80u, 4));
        const float shade = saturate(1.08 - 0.42 * sea - 0.5 * smoothstep(0.2, 1.05, dot(n, normalize(float2(0.85, -0.5)))));
        const float mapart = apart * 0.72, across = v.y + 0.25 * v.x + 0.10 * r * r / R;
        const float mf = abs(across / mapart - round(across / mapart)) * mapart;
        const float3 face = lerp(PAPER * float3(0.42, 0.44, 0.50), PAPER * 1.14, stroke(mf, 0.5 * shade * mapart, w));
        const float over = smoothstep(0.50, 0.72, c) * 0.8;
        const float gone = smoothstep(-0.22, 0.22, p.bare + 0.75 * v.x + 0.35 * v.y + 1.6 * (c - 0.5));
        const float show = lerp(0.03, 1.0, gone) * (1.0 - over * 0.6);
        colour = lerp(colour, lerp(colour, face, show), disc);
        const float ring = saturate((0.012 - abs(r - R - 0.02)) / w + 0.5);
        colour = lerp(colour, INK, ring * 0.7);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(seen(colour));
    }
};

// ---------------------------------------------------------------- the water
struct Water : ISurfaceMaterial {
    struct Params {
        float3 eye;
        float apart;
        float moon;
        float sweep;            // how near the moonlight has come, from the far shore (0) to us (1)
        float time;
        float3 to_moon;
        float2 lamps;
        float4 lampA, lampB;
        float4 boat;            // where it is (x, y) and which way it looks (cosine, sine)
        float4 man;             // the one who stands: how far along the boat, how high, half as wide; and the boat's speed
        float4 rowers;          // how far along the boat each is, and how far each leans
        float4 waves[14];       // two wave numbers, a steepness, a phase
        float4 dips[10];        // where an oar went in, when, how hard
        float4 ship_box;        // the ship's picture: its left and right, its height, how far away it stands
        float4 town_box;
        Tex2D ship, town;
        Sampler smooth;
    };
    static const uint reads = 0;

    struct Swell { float h; float2 s; float2 bend; float rough; float foam; };  // height; slope, as light meets it; slope of the height; what is too fine to see; broken water

    static Swell swell(Params p, float2 P, float2 foot) {
        Swell o;
        o.h = 0.0; o.s = 0.0; o.rough = 0.0; o.foam = 0.0;
        const float gust = 0.55 + 0.9 * smoothstep(0.30, 0.72, cloudy(P * float2(0.035, 0.022) + float2(0.02 * p.time, 0.0), 20u, 3));
        for (int i = 0; i < 14; ++i) {
            const float2 k = p.waves[i].xy;
            const float len = length(k), steep = p.waves[i].z * gust;
            const float keep = exp(-0.5 * (k.x * k.x * foot.x * foot.x + k.y * k.y * foot.y * foot.y) * 0.7);
            const float phase = dot(k, P) + p.waves[i].w - sqrt(9.81 * len) * p.time;
            o.h += keep * steep / len * sin(phase);
            o.s += keep * steep * k / len * cos(phase);
            o.rough += (1.0 - keep * keep) * 0.5 * steep * steep;
        }
        o.bend = o.s;
        // the boat's wake: ridges that leave its bow and its stern
        const float2 rel = P - p.boat.xy;
        const float along = dot(rel, p.boat.zw), side = dot(rel, float2(-p.boat.w, p.boat.z));
        const float2 out_way = float2(-p.boat.w, p.boat.z) * sign(side);
        for (int j = 0; j < 2; ++j) {
            const float back = (j == 0 ? 3.0 : -2.2) - along;
            if (back > 0.0) {
                const float crest = abs(side) - (j == 0 ? 0.12 : 0.30) - 0.30 * back;
                const float wide = 0.16 + 0.035 * back, fine = 3.0 / wide * foot.y, fade = p.man.w * exp(-back / 7.0) * smoothstep(0.0, 0.5, back) * exp(-0.5 * fine * fine);
                const float x = crest / wide;
                const float shape = exp(-0.22 * (x + 1.6) * (x + 1.6));
                o.s += out_way * 0.20 * fade * shape * sin(3.0 * x);
                o.h += 0.004 * fade * shape * cos(3.0 * x);
                o.bend -= out_way * 0.012 / wide * fade * shape * sin(3.0 * x);
                o.foam += (j == 0 ? 0.50 : 0.34) * fade * shape * pow(saturate(cos(3.0 * x)), 3.0) * (0.35 + 1.1 * field(P * float2(1.3, 2.2), 25u));
            }
        }
        for (int n = 0; n < 10; ++n) {  // rings where an oar went in
            const float age = p.time - p.dips[n].z;
            if (age > 0.0 && age < 6.0) {
                const float2 v = P - p.dips[n].xy;
                const float r = length(v), front = 0.25 + 0.55 * age, x = (r - front) / (0.13 + 0.07 * age);
                const float fine = 3.6 / (0.13 + 0.07 * age) * foot.y;
                const float a = p.dips[n].w * exp(-age / 1.9) * saturate(age * 5.0) * exp(-0.35 * x * x - 0.5 * fine * fine);
                o.s += v / max(r, 0.05) * 0.26 * a * sin(3.6 * x);
                o.h += 0.004 * a * cos(3.6 * x);
                o.bend -= v / max(r, 0.05) * 0.0144 / (0.13 + 0.07 * age) * a * sin(3.6 * x);
                o.foam += 0.55 * a * pow(saturate(cos(3.6 * x)), 2.0) + 0.9 * p.dips[n].w * exp(-age / 0.45) * exp(-r * r / 0.16) * field(P * float2(5.0, 3.0) + 3.0 * age, 26u);
            }
        }
        return o;
    }

    static float pictured(Tex2D t, Sampler s, float4 b, float3 P, float3 way) {  // what stands between P and where it looks
        if (way.y < 1e-3) return 0.0;
        const float3 Q = P + way * ((b.w - P.y) / way.y);
        const float2 uv = float2((Q.x - b.x) / (b.y - b.x), 1.0 - Q.z / b.z);
        const float in_it = step(0.0, uv.x) * step(uv.x, 1.0) * step(0.0, uv.y) * step(0.0, b.w - P.y);
        return in_it * t.SampleLevel(s, float2(uv.x, min(uv.y, 0.995)), 0.0).x;
    }
    static float boat_between(Params p, float3 P, float3 way) {
        const float2 across = float2(-p.boat.w, p.boat.z);
        const float go = dot(way.xy, across), t = dot(p.boat.xy - P.xy, across) / (abs(go) < 1e-4 ? 1e-4 : go);
        if (t < 0.0) return 0.0;
        const float3 Q = P + way * t;
        const float a = dot(Q.xy - p.boat.xy, p.boat.zw), z = Q.z;
        const float top = 0.47 + 0.34 * pow(saturate(a / 3.2), 2.2) + 0.16 * pow(saturate(-a / 3.2), 2.4);
        float d = max(z - top, abs(a) - 3.1 - 0.35 * z);
        for (int i = 0; i < 2; ++i) {
            const float x0 = p.rowers[2 * i], lean = p.rowers[2 * i + 1];
            const float h = saturate((z - 0.3) / 0.85);
            const float x = a - x0 + 0.55 * sin(lean) * h;
            d = min(d, length(float2(x, z - 0.3 - 0.85 * h)) - lerp(0.24, 0.15, h));
        }
        const float hm = saturate((z - 0.2) / max(p.man.y - 0.38, 0.1));
        d = min(d, length(float2(a - p.man.x, z - 0.2 - (p.man.y - 0.38) * hm)) - lerp(p.man.z * 1.15, 0.15, hm * hm));
        return smoothstep(0.05, -0.07, d) * step(0.0, z);
    }

    static float glint(float3 to_eye, float3 to_light, float2 s, float2 rough) {
        const float3 H = normalize(to_eye + to_light);
        const float2 e = (s + H.xy / H.z) / rough;
        return exp(-0.5 * dot(e, e));
    }

    // how light the water is at a place, by the moon (x) and by the lanterns (y)
    static float2 tones(Params p, float3 P, float2 foot) {
        const Swell w = swell(p, P.xy, foot);
        const float3 to_eye = normalize(p.eye - P);
        const float3 N = normalize(float3(-w.s * float2(0.8, 0.9), 1.0));
        float3 R = reflect(-to_eye, N);
        R = normalize(float3(R.xy, max(abs(R.z), 0.004)));
        const float turned = pow(1.0 - saturate(dot(to_eye, N)), 5.0);
        const float hidden = max(max(pictured(p.ship, p.smooth, p.ship_box, P, R), pictured(p.town, p.smooth, p.town_box, P, R)), 0.0);
        const float near_moon = exp(-length(R.xz / max(R.y, 0.1) - p.to_moon.xz / p.to_moon.y) * 6.5);
        float sky = turned * (0.05 + 0.30 * exp(-R.z * 9.0) + 0.60 * near_moon) * (1.0 - 0.88 * hidden) + 0.012;
        const float boat = boat_between(p, P, R);
        sky *= 1.0 - 0.95 * boat;

        const float far = smoothstep(20.0, 130.0, P.y);
        const float came = smoothstep(-0.10, 0.22, p.sweep * 1.32 - (1.0 - saturate(log2(max(P.y - p.eye.y, 1.0) / 12.0) / 3.6)) - 0.10);
        const float2 rough = sqrt(float2(0.036 * 0.036, 0.046 * 0.046) + w.rough * float2(0.55, 1.0));
        float moon = 1.45 * glint(to_eye, p.to_moon, w.s, rough);
        moon *= 1.0 - 0.93 * max(pictured(p.ship, p.smooth, p.ship_box, P, p.to_moon), boat_between(p, P, p.to_moon));

        float gold = 0.0;
        const float aside = lerp(0.100, 0.030, pow(saturate((P.y - p.eye.y - 8.0) / 45.0), 0.6));
        for (int i = 0; i < 2; ++i) {
            const float3 to = normalize((i == 0 ? p.lampA.xyz : p.lampB.xyz) - P);
            const float2 tight = sqrt(float2(aside * aside, 0.050 * 0.050) + w.rough * float2(0.12, 1.0));
            gold += p.lamps[i] * 1.10 * glint(to_eye, to, w.s * float2(1.0, 1.35), tight) * (1.0 - 0.97 * boat_between(p, P, to));
        }
        const float mist = far * 0.10 * smoothstep(60.0, 135.0, P.y);
        return float2((sky + 0.75 * w.foam * (1.0 - 0.8 * boat)) * (0.25 + 0.75 * p.moon) + moon * p.moon * came + mist * p.moon, gold);
    }

    static Material eval(Params p, MaterialPoint at) {
        const float3 P = at.position;
        const float away = P.y - p.eye.y;
        const float2 foot = float2(abs(at.positionX.x) + abs(at.positionY.x), abs(at.positionX.y) + abs(at.positionY.y));
        const float apart = p.apart / pixel(p.eye, at);
        const Swell w = swell(p, P.xy, foot);
        const float lift = 11.0 * (1.0 - exp(-away / (11.0 * p.eye.z)));      // a wave this high shows as far up as one this far off; far away less, or the lines would cross
        const float c = P.y + lift * w.h;
        const Ruling r = ruling(apart * foot.y);
        const float half_way = 0.5 * r.wide;
        const float n = round(c / half_way);
        const bool second = frac(abs(n) * 0.5) > 0.25;
        const float2 t = tones(p, float3(P.x, P.y + (n * half_way - c), 0.0), foot);
        const float all = saturate(t.x + t.y);
        const float thick = all * r.wide / (1.0 + r.between) * (second ? r.between : 1.0);
        const float2 slope = float2(lift * w.bend.x, 1.0 + lift * w.bend.y);
        const float wide = max(length(float2(dot(slope, at.positionX.xy), dot(slope, at.positionY.xy))), 0.35 * foot.y);
        const float cover = stroke(abs(c - n * half_way), 0.5 * thick, wide);
        float3 colour = toned(cover, t.y / max(t.x + t.y, 1e-4), INK * float3(0.7, 1.05, 1.15));
        const float veil = 0.42 * smoothstep(70.0, 150.0, P.y);
        colour = lerp(colour, AIR * (0.35 + 0.65 * p.moon), veil);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(seen(colour));
    }
};

// ---------------------------------------------------------------- a flame, or whatever shines by itself
struct Flame : ISurfaceMaterial {
    struct Params { float bright; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(float3(0.0), 0.0, 1.0).emitting(seen(lerp(INK, float3(0.98, 0.80, 0.40), saturate(p.bright))));
    }
};

// ---------------------------------------------------------------- the lantern's chamber: rays cut round the flame
struct Chamber : ISurfaceMaterial {
    struct Params { float3 eye; float apart; float bright; float3 flame; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 v = at.position.xz - p.flame.xz;
        const float r = length(v), w = max(length(at.positionX), 1e-5);
        const float c = atan2(v.y, v.x) / 6.2832 * 26.0;
        const float tone = p.bright * (0.16 + 1.35 * exp(-r / 1.35));
        const float cover = stroke(abs(c - round(c)) * 6.2832 * r / 26.0, 0.5 * saturate(tone) * 6.2832 * r / 26.0, w);
        const float3 colour = lerp(INK * 0.6, lerp(GOLD, float3(0.90, 0.62, 0.26), exp(-r / 0.8)), cover);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(seen(colour));
    }
};

// ---------------------------------------------------------------- the sheet it is printed on
struct Sheet : IFrameEffect {
    struct Params {
        float2 lampA, lampB;    // where the flames are in the picture
        float2 lamps;
        float moon;
        float2 at_moon;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 q = at.position;
        float3 c = colour.rgb;
        // light spills over the lines: a wash of colour, laid on by hand
        for (int i = 0; i < 2; ++i) {
            const float2 v = q - (i == 0 ? p.lampA : p.lampB);
            const float r = length(v);
            c += p.lamps[i] * float3(1.0, 0.42, 0.075) * (1.15 * exp(-r / 0.070) + 0.085 * exp(-r / 0.30) + 0.012 * exp(-r / 1.2));
        }
        c += p.moon * float3(0.75, 0.72, 0.62) * 0.05 * exp(-length(q - p.at_moon) / 1.1);
        // the paper's tooth, and where the ink was wiped less clean
        const float tooth = 0.5 * (cloudy(q * 26.0, 100u, 2) + cloudy(q * float2(9.0, 60.0), 104u, 2));
        const float wiped = cloudy(q * 0.55 + 4.0, 110u, 3);
        c *= 0.90 + 0.20 * tooth;
        c += float3(0.010, 0.012, 0.014) * (wiped - 0.35) + float3(0.004, 0.0045, 0.005) * tooth;
        const float2 u = q / float2(7.1, 4.0);
        c *= 1.0 - 0.42 * smoothstep(0.55, 1.65, dot(u, u));
        return float4(max(c, 0.0), colour.a);
    }
};

// Where one thing ends before another the picture has steps of a whole pixel: each pixel is mixed with its neighbours along
// the edge that runs through it (as in Lottes's FXAA, 2009). The engraved lines themselves are smooth already and stay.
struct Burnish : IFramePasses {
    struct Params { Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 1; }
    static float light(float3 c) { return sqrt(max(dot(c, float3(0.30, 0.59, 0.11)), 0.0)); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 px = 1.0 / float2(frame.extent);
        const float4 own = frame.load(at.pixel);
        const float nw = light(frame.sample(p.smooth, at.uv + px * float2(-0.5, -0.5)).rgb), ne = light(frame.sample(p.smooth, at.uv + px * float2(0.5, -0.5)).rgb);
        const float sw = light(frame.sample(p.smooth, at.uv + px * float2(-0.5, 0.5)).rgb), se = light(frame.sample(p.smooth, at.uv + px * float2(0.5, 0.5)).rgb);
        const float m = light(own.rgb);
        const float low = min(m, min(min(nw, ne), min(sw, se))), high = max(m, max(max(nw, ne), max(sw, se)));
        if (high - low < max(0.04, 0.10 * high)) return own;
        float2 way = float2((sw + se) - (nw + ne), (nw + sw) - (ne + se));
        way /= max(length(way), 1e-4);
        const float3 a = 0.5 * (frame.sample(p.smooth, at.uv - way * px * 0.5).rgb + frame.sample(p.smooth, at.uv + way * px * 0.5).rgb);
        const float2 far = clamp(way / max(min(abs(way.x), abs(way.y)) * 8.0, 1e-3), -2.0, 2.0);
        const float3 b = 0.5 * a + 0.25 * (frame.sample(p.smooth, at.uv - far * px).rgb + frame.sample(p.smooth, at.uv + far * px).rgb);
        const float seen_b = light(b);
        return float4(seen_b < low || seen_b > high ? a : b, own.a);
    }
};
