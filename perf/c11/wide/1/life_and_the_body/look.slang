import palladion.shader;

// ---------------------------------------------------------------- the water everything stands in
static const float3 kSun = normalize(float3(-0.50, 0.78, 0.42));   // where the light comes from, behind the giant
static const float3 kDeep = float3(0.0014, 0.0035, 0.015), kMid = float3(0.0025, 0.020, 0.050), kHalo = float3(0.055, 0.50, 0.66);
static const float3 kGold = float3(1.0, 0.50, 0.13);

float hash(float3 p) { p = frac(p * float3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yxz + 33.33); return frac((p.x + p.y) * p.z); }
float noise(float3 x) {
    const float3 i = floor(x), f = frac(x), u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(lerp(hash(i), hash(i + float3(1, 0, 0)), u.x), lerp(hash(i + float3(0, 1, 0)), hash(i + float3(1, 1, 0)), u.x), u.y),
                lerp(lerp(hash(i + float3(0, 0, 1)), hash(i + float3(1, 0, 1)), u.x), lerp(hash(i + float3(0, 1, 1)), hash(i + float3(1, 1, 1)), u.x), u.y), u.z);
}
float fbm(float3 x) {
    float sum = 0.0, most = 0.54;
    for (int k = 0; k < 3; ++k) { sum += most * noise(x); x = x * 2.07 + 5.3; most *= 0.55; }
    return sum + 0.5 * most;
}

float3 water(float3 dir, float time) {
    float3 c = lerp(kDeep, kMid, smoothstep(-0.65, 0.75, dir.z));
    const float g = saturate(dot(dir, normalize(float3(-0.20, 0.95, 0.13))));
    const float murk = fbm(dir * float3(2.6, 2.6, 3.6) + float3(0.02 * time, 0.0, -0.03 * time));
    c += kHalo * (0.10 * pow(g, 6.0) + 0.42 * pow(g, 30.0)) * (0.55 + 0.9 * murk);
    // Shafts from above: streaks round the place the light comes from.
    const float3 top = normalize(float3(-0.42, 0.74, 0.62)), u = normalize(cross(top, float3(0, 0, 1))), w = cross(top, u);
    const float2 q = normalize(float2(dot(dir, u), dot(dir, w)) + 1e-5);
    const float streak = smoothstep(0.36, 0.78, noise(float3(q * 7.0, 0.16 * time)) * 0.65 + noise(float3(q * 19.0, 5.0 + 0.22 * time)) * 0.35);
    c += kHalo * float3(1.1, 1.0, 0.95) * streak * 0.26 * pow(saturate(dot(dir, top)), 7.0);
    return c;
}

float3 haze(float3 dir) {
    const float g = saturate(dot(dir, normalize(float3(-0.20, 0.95, 0.13))));
    const float g2 = g * g, g6 = g2 * g2 * g2, g30 = pow(g6, 5.0);
    return lerp(kDeep, kMid, smoothstep(-0.65, 0.75, dir.z)) + kHalo * (0.10 * g6 + 0.42 * g30);
}

// The light of the open gate in the water between the eye and a point: single scattering from one lamp, in closed form.
float3 gateGlow(float3 eye, float3 at, float3 gate, float lum) {
    const float3 r = at - eye;
    const float far = max(length(r), 1e-3);
    const float3 d = r / far, g = gate - eye;
    const float b = dot(g, d), h = sqrt(max(dot(g, g) - b * b, 0.0) + 0.35);
    return float3(1.0, 0.36, 0.09) * lum * 0.032 * (atan((far - b) / h) + atan(b / h)) / h;
}
float dimmed(float lum) { return 1.0 - 0.55 * saturate(lum); }          // the eye closes a little as the gate opens
float sunSeen(float3 at) {
    const float b = dot(at, kSun), h = length(at - b * kSun);
    return b > 0.0 ? 1.0 : smoothstep(4.2, 5.9, h);
}
// What a surface sends to the eye through the water.
Material through(float3 eye, float3 at, float3 gate, float lum, float time, float fog, float3 albedo, float rough, float3 light) {
    const float far = length(at - eye);
    const float seen = exp(-fog * far);
    const float3 dir = (at - eye) / far;
    return metalRough(albedo * seen, 0.0, rough).emitting(light * seen + haze(dir) * dimmed(lum) * (1.0 - seen) + gateGlow(eye, at, gate, lum));
}

struct Water : ISurfaceMaterial {
    struct Params { float3 eye, gate; float lum, time, fog; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 d = normalize(at.position - p.eye);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(water(d, p.time) * dimmed(p.lum) + gateGlow(p.eye, at.position, p.gate, p.lum));
    }
};

// Light that comes round an edge and through what is thin, from the sun behind and from the open gate.
float3 edges(float3 eye, MaterialPoint at, float3 gate, float lum, float3 tint, float sheer, float3 sheen, float gain) {
    const float3 v = normalize(eye - at.position), n = at.normal;
    const float rim = pow(1.0 - saturate(dot(n, v)), 3.0);
    const float ahead = saturate(0.5 - 0.5 * dot(v, kSun));
    float3 e = dimmed(lum) * sunSeen(at.position) * (float3(0.35, 0.95, 1.0) * rim * (0.15 + 1.5 * ahead * ahead) + 1.7 * sheer * ahead * ahead * tint * sheen);
    const float3 g = gate - at.position;
    const float d2 = dot(g, g);
    const float3 to = g / sqrt(d2);
    const float wrap = saturate(0.55 * dot(n, to) + 0.45);
    e += lum * kGold * (tint * (0.15 * sheer + wrap) + 0.6 * rim) * 1.9 * gain / (1.0 + 0.11 * d2);
    return e;
}

// The fibres: uv.x names one, uv.y runs from its root to its tip.
struct Fibre : ISurfaceMaterial {
    struct Params { float3 eye, gate; float lum, time, fog, wave, woken; float3 axis; [Color] float3 root, mid, tip; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float s = at.uv.y, one = at.uv.x;
        float3 c = lerp(lerp(p.root, p.mid, smoothstep(0.05, 0.55, s)), p.tip, smoothstep(0.5, 1.0, s));
        c *= 0.65 + 0.7 * one;
        const float deep = smoothstep(0.10, 0.92, s);
        float3 e = edges(p.eye, at, p.gate, p.lum, c * 2.2, 0.55 * deep, float3(0.95, 0.62, 0.95), 1.0) * deep * deep;
        const float away = acos(clamp(dot(at.position / max(length(at.position), 0.01), p.axis), -1.0, 1.0)) - p.wave + 0.10 * (one - 0.5);
        const float lit = exp(-away * away * (away > 0.0 ? 160.0 : 9.0)) * p.woken * smoothstep(0.55, 1.0, s);
        e += lit * float3(1.0, 0.42, 0.55) * (0.6 + 1.8 * one * one);
        return through(p.eye, at.position, p.gate, p.lum, p.time, p.fog, c * (0.05 + 0.95 * deep * deep), 0.42, e);
    }
};

// The giant's shell. uv.x: which part, and a number of its own; uv.y: a place across the part.
struct Shell : ISurfaceMaterial {
    struct Params { float3 eye, gate; float lum, seam, ajar, time, fog; [Color] float3 plate, cup, star, inner; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float k = at.uv.x * 8.0, part = floor(k), own = frac(k), s = at.uv.y;
        float3 c = p.plate, light = 0.0; float rough = 0.42, sheer = 0.0;
        if (part < 0.5) {            // a capsomer
            c = lerp(p.cup, p.plate, smoothstep(0.05, 0.8, s)) * (0.75 + 0.5 * own);
        } else if (part < 1.5) {     // what lies under them
            c = p.plate * 0.42; rough = 0.7;
        } else if (part < 2.5) {     // the star: own runs from its middle to the end of an arm, s from the seam outwards
            c = p.star * (0.50 + 0.50 * smoothstep(0.0, 0.35, s)) * (0.90 + 0.10 * sin(own * 150.0));
            rough = 0.3;
            const float run = smoothstep(0.0, 0.16, p.seam * 1.25 - (1.0 - own));   // it lights from the tips inwards
            const float beat = 0.8 + 0.2 * sin(own * 26.0 + p.time * 14.0);
            light = kGold * float3(1.0, 1.05, 1.2) * run * beat * min(p.seam, 1.0) * (1.0 - 0.93 * p.ajar) * (7.0 * exp(-s * 26.0) + 0.55 * exp(-s * 5.0));
        } else if (part < 3.5) {     // the inside of a petal
            c = lerp(p.inner * 0.35, p.inner, s) * (0.8 + 0.4 * own); rough = 0.35;
        } else if (part < 4.5) {     // the walls within
            c = p.inner * 0.5; rough = 0.6;
        } else {                     // the thickness of a petal, along the seam
            c = p.inner * float3(0.80, 0.55, 0.95) * (0.88 + 0.12 * sin(own * 150.0)); rough = 0.4;
            const float run = smoothstep(0.0, 0.16, p.seam * 1.25 - (1.0 - own));
            light = float3(1.0, 0.34, 0.07) * run * (1.0 - p.ajar) * 2.2;
        }
        const float3 e = edges(p.eye, at, p.gate, p.lum, c, sheer, 1.0, 1.0) + light;
        return through(p.eye, at.position, p.gate, p.lum, p.time, p.fog, c, rough, e);
    }
};

// An ordinary virus. uv.x mixes its three colours, uv.y is how much light gets there.
struct Small : ISurfaceMaterial {
    struct Params { float3 eye, gate; float lum, time, fog, shade; [Color] float3 a, b, c; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float k = at.uv.x * 2.0;
        float3 c = k < 1.0 ? lerp(p.a, p.b, k) : lerp(p.b, p.c, k - 1.0);
        c *= (0.86 + 0.28 * noise(at.own * 26.0)) * p.shade;
        const float3 e = edges(p.eye, at, p.gate, p.lum, c, 0.18, float3(0.35, 0.95, 1.0), 2.4) * at.uv.y;
        return through(p.eye, at.position, p.gate, p.lum, p.time, p.fog, c * (0.15 + 0.85 * at.uv.y), 0.34, e);
    }
};

// What it keeps: uv.y 1 on the threads, 0 on what they are wound upon.
struct Core : ISurfaceMaterial {
    struct Params { float3 eye, gate; float lum, time, fog, heat; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 v = normalize(p.eye - at.position);
        const float face = saturate(dot(v, at.normal));
        const float boil = fbm(at.own * 1.3 + float3(0, 0, 0.45 * p.time)), fine = fbm(at.own * 4.0 - float3(0, 0, 0.6 * p.time));
        const float heat = pow(face, 2.6) * (0.66 + 0.75 * boil) + 0.22 * (fine - 0.4) * face;
        float3 deep = lerp(float3(0.30, 0.018, 0.010), float3(1.0, 0.20, 0.028), smoothstep(0.0, 0.42, heat));
        deep = lerp(deep, float3(2.0, 0.78, 0.13), smoothstep(0.34, 1.05, heat));
        const float3 thread = lerp(float3(0.9, 0.22, 0.05), float3(3.0, 1.65, 0.55), smoothstep(0.1, 0.95, heat));
        const float3 e = lerp(deep, thread, at.uv.y) * p.heat;
        return metalRough(float3(0.02), 0.0, 0.6).emitting(e + gateGlow(p.eye, at.position, p.gate, p.lum));
    }
};

// ---------------------------------------------------------------- the picture
struct Glow : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 4.0)] float radius; float amount; float above; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb *= smoothstep(p.above, 1.0, max(c.r, max(c.g, c.b)));
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb * (1.0 - 0.6 * own.rgb), own.a);
    }
};

// Shafts of light out of the gate: what is bright, drawn out away from it, three times over.
struct Shafts : IFramePasses {
    struct Params { float2 from; float amount; float length; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 4; }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 size = float2(before.extent);
        const float2 per = float2(1.0, -1.0) / (at.step * size);                 // from the frame's units to uv
        const float2 back = (p.from - at.position) * per;
        if (pass.last) {
            const float4 own = frame.load(at.pixel);
            const float away = length(p.from - at.position);
            const float3 fade = float3(1.0, 0.62, 0.24) * exp(-0.13 * away) * smoothstep(0.7, 2.4, away);
            return float4(own.rgb + p.amount * before.sample(p.smooth, at.uv).rgb * fade * (1.0 - 0.7 * own.rgb), own.a);
        }
        const float share = pass.index == 0 ? 1.0 : pass.index == 1 ? 0.125 : 0.015625;      // each fills the steps of the one before
        float4 sum = 0.0; float all = 0.0;                                  // fading as it goes out
        for (int k = 0; k < 8; ++k) {
            const float t = float(k) / 8.0;
            float4 c = before.sample(p.smooth, at.uv + back * (1.0 - pow(p.length, share * t)));
            if (pass.first) {
                const float warm = saturate(2.2 * (c.r - 0.55)) * saturate(3.0 * (c.r - 0.8 * c.b));
                c.rgb = c.rgb * warm;
            }
            const float w = exp(-3.2 * share * t);
            sum += w * c; all += w;
        }
        return sum / all;
    }
};

// What floats between the camera and all else, out of focus: a box of it goes with the eye, and each mote stays in its place.
struct Motes : IFrameEffect {
    struct Params { float3 eye, right, up, ahead; float zoom, span, time, amount; float2 gate; float lum; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float3 sum = 0.0;
        for (int k = 0; k < 44; ++k) {
            const float3 r = float3(random(seed, 1, int3(k, 0, 0)), random(seed, 2, int3(k, 0, 0)), random(seed, 3, int3(k, 0, 0)));
            const float size = p.span;
            const float3 place = r * 5.0 + 0.05 * p.time * (r.yzx - 0.5);
            const float3 off = (frac(place / 5.0 - p.eye / (5.0 * size)) - 0.5) * 5.0 * size;     // near the eye, wherever it is
            const float far = dot(off, p.ahead);
            const float near = smoothstep(0.12, 0.45, far / size) * smoothstep(2.4, 1.2, far / size);
            const float2 xy = float2(dot(off, p.right), dot(off, p.up)) * p.zoom / max(far, 0.05 * size);
            const float wide = 0.012 + 0.075 * (0.4 + r.x) / max(far / size, 0.2);
            const float d = length(at.position - xy) / wide;
            const float disc = smoothstep(1.0, 0.72, d) * (0.65 + 0.35 * smoothstep(0.5, 0.95, d));
            const float2 g = xy - p.gate;
            const float3 tint = lerp(float3(0.10, 0.50, 0.62), kGold * float3(1.0, 1.1, 1.3), saturate(p.lum * 1.4 / (1.0 + 0.16 * dot(g, g))));
            sum += disc * near * tint * (0.35 + r.y) * 0.006 / (wide * wide + 0.012);
        }
        return float4(colour.rgb + p.amount * sum, colour.a);
    }
};

struct Finish : IFrameEffect {
    struct Params { float time; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 q = at.position / float2(7.11, 4.0);
        float3 c = colour.rgb * (1.0 - 0.42 * smoothstep(0.35, 1.9, dot(q, q)));
        const float g = random(seed, 0, int3(int2(floor(at.position / 0.0075)), int(p.time * 24.0))) - 0.5;
        float3 e = encoded(saturate(c));
        e = lerp(e, smoothstep(0.0, 1.0, e), 0.50);                                   // a little more contrast, and colour
        e = lerp(float3(dot(e, float3(0.3, 0.59, 0.11))), e, 1.12);
        return float4(linear(saturate(e + 0.014 * g)), colour.a);
    }
};
