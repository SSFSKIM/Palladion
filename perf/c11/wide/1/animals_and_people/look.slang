import palladion.shader;

// ------------------------------------------------------------------ noise
uint hashed(int3 q) {
    uint h = uint(q.x) * 0x9E3779B1u ^ uint(q.y) * 0x85EBCA77u ^ uint(q.z) * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
float rnd(int3 q) { return float(hashed(q) >> 8) / 16777216.0; }
float noise2(float2 p, int k) {
    const float2 f = floor(p); const int2 i = int2(f); const float2 r = p - f;
    const float2 w = r * r * (3.0 - 2.0 * r);
    return lerp(lerp(rnd(int3(i, k)), rnd(int3(i + int2(1, 0), k)), w.x), lerp(rnd(int3(i + int2(0, 1), k)), rnd(int3(i + int2(1, 1), k)), w.x), w.y);
}
float noise3(float3 p) {
    const float3 f = floor(p); const int3 i = int3(f); const float3 r = p - f;
    const float3 w = r * r * (3.0 - 2.0 * r);
    const float4 a = float4(rnd(i), rnd(i + int3(1, 0, 0)), rnd(i + int3(0, 1, 0)), rnd(i + int3(1, 1, 0)));
    const float4 b = float4(rnd(i + int3(0, 0, 1)), rnd(i + int3(1, 0, 1)), rnd(i + int3(0, 1, 1)), rnd(i + int3(1, 1, 1)));
    const float4 c = lerp(a, b, w.z);
    return lerp(lerp(c.x, c.y, w.x), lerp(c.z, c.w, w.x), w.y);
}
float fbm3(float3 p) { return 0.5 * noise3(p) + 0.27 * noise3(p * 2.03 + 7.1) + 0.15 * noise3(p * 4.1 + 3.7) + 0.08 * noise3(p * 8.3 + 1.9); }

// ------------------------------------------------------------------ the water, seen from inside
static const float3 SUNWARD = normalize(float3(-0.50, -0.20, 0.80));   // to the sun, bent by the surface
static const float3 SINK = float3(0.140, 0.052, 0.038);              // what a metre of depth takes
static const float3 HAZE = float3(0.120, 0.046, 0.036);              // what a metre of distance takes

float3 waterColor(float3 d) {
    const float up = d.z;
    float3 c = lerp(float3(0.0022, 0.022, 0.046), float3(0.0004, 0.0032, 0.0105), smoothstep(0.05, -0.70, up));
    c = lerp(c, float3(0.010, 0.085, 0.125), smoothstep(-0.15, 0.80, up));
    const float s = saturate(dot(d, SUNWARD));
    return c + float3(0.010, 0.050, 0.058) * pow(s, 3.0) + float3(0.10, 0.17, 0.13) * pow(s, 16.0);
}
float2 underSun(float3 p) { return p.xy - SUNWARD.xy / SUNWARD.z * p.z; }
float shaft(float3 p, float t) {
    const float2 q = underSun(p);
    const float a = noise2(q * 0.50 + float2(0.21, 0.13) * t, 1), b = noise2(q * float2(1.25, 1.1) + float2(-0.32, 0.24) * t + 4.0, 2);
    return smoothstep(0.24, 0.66, a * b) * 4.0;
}
float caustic(float2 uv, float t) {
    const float2 p = uv * 6.2832 - 250.0;
    float2 i = p; float c = 1.0;
    for (int n = 0; n < 4; ++n) {
        const float s = t * (1.0 - 3.5 / float(n + 1));
        i = p + float2(cos(s - i.x) + sin(s + i.y), sin(s - i.y) + cos(s + i.x));
        c += 1.0 / length(float2(p.x / (sin(i.x + s) / 0.005), p.y / (cos(i.y + s) / 0.005)));
    }
    c = 1.17 - pow(c / 4.0, 1.4);
    return pow(abs(c), 8.0);
}
// The picture of a thing of colour `c` at `p`, through the water between, with the shafts of light on the way.
float3 through(float3 c, float3 p, float3 eye, float t) {
    const float3 way = p - eye;
    const float far = length(way);
    const float3 d = way / max(far, 1e-4);
    const float3 T = exp(-far * HAZE);
    float3 light = 0.0;
    const float reach = min(far, 36.0);
    for (int k = 0; k < 16; ++k) {
        const float x = (float(k) + 0.5) / 16.0, at = reach * x * x, step = reach * 2.0 * x / 16.0;
        const float3 q = eye + d * at;
        if (q.z < 0.0) light += shaft(q, t) * exp(-at * HAZE + q.z * SINK * 1.5) * step;
    }
    const float s = saturate(dot(d, SUNWARD));
    return c * T + waterColor(d) * (1.0 - T) + light * float3(0.42, 0.80, 0.72) * (0.0040 + 0.020 * pow(s, 4.0));
}

// The light on a thing in the water: from the bright surface above, and the net of light the waves throw.
float3 skyInWater(float3 p, float3 n) {
    return exp(min(p.z, 0.0) * SINK * 1.2) * (0.05 + 0.95 * pow(saturate(0.5 + 0.5 * n.z), 2.0)) * float3(0.16, 0.40, 0.45);
}
float3 sunInWater(float3 p, float3 n, float t, float wrap) {
    const float2 q = underSun(p);
    const float c = 0.18 + 1.5 * caustic(q * 0.17, t * 0.8) + 0.9 * caustic(q * 0.29 + 0.37, t);
    return exp(min(p.z, 0.0) * SINK * 1.2) * saturate((dot(n, SUNWARD) + wrap) / (1.0 + wrap)) * min(c, 5.0) * float3(1.7, 1.6, 1.2);
}
float3 bumped(MaterialPoint at, float h, float hx, float hy) {
    const float3 n = at.normal, a = cross(at.positionY, n), b = cross(n, at.positionX);
    const float det = dot(at.positionX, a);
    const float3 g = sign(det) * ((hx - h) * a + (hy - h) * b);
    return normalize(abs(det) * n - g);
}
Material shown(float3 c) { return metalRough(float3(0.0), 0.0, 1.0).emitting(max(c, 0.0)); }

struct Deep : ISurfaceMaterial {
    struct Params { float3 eye; float t; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return shown(through(float3(0.0), at.position, p.eye, p.t)); }
};

// The surface from below: a window on the sky overhead, and beyond it a mirror of the deep.
struct Under : ISurfaceMaterial {
    struct Params { float3 eye; float t; };
    static const uint reads = 0;
    static float height(float2 q, float t) {
        return 0.55 * noise2(q * 0.33 + float2(0.25, 0.1) * t, 11) + 0.30 * noise2(q * 0.8 + float2(-0.3, 0.35) * t, 12)
             + 0.12 * noise2(q * 1.9 + float2(0.6, -0.4) * t, 13) + 0.045 * noise2(q * 4.6 + float2(-0.9, 0.7) * t, 14);
    }
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.position.xy;
        const float far = length(at.position - p.eye);
        const float e = max(0.03, 0.004 * far);
        const float h = height(q, p.t);
        const float2 slope = float2(height(q + float2(e, 0), p.t) - h, height(q + float2(0, e), p.t) - h) / e;
        const float3 n = normalize(float3(slope, -1.0));
        const float3 d = normalize(at.position - p.eye);
        const float c = saturate(dot(-d, n)), k = 1.0 - 1.777 * (1.0 - c * c);
        float3 seen = waterColor(reflect(d, n)) * 1.1;
        if (k > 0.0) {
            const float3 out = 1.333 * d + (1.333 * c - sqrt(k)) * n;
            const float s = saturate(dot(normalize(out), normalize(float3(-0.67, -0.27, 0.70))));
            const float3 sky = float3(0.14, 0.42, 0.48) + float3(0.60, 0.72, 0.55) * pow(s, 4.0) + float3(12.0, 11.0, 7.0) * pow(s, 60.0);
            seen = lerp(seen, sky, smoothstep(0.0, 0.18, k));
        }
        return shown(through(seen, at.position, p.eye, p.t));
    }
};

// Fur in the water. uv: how open the place is, and how far along a hair.
struct WetCoat : ISurfaceMaterial {
    struct Params { float3 eye; float t; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal, d = normalize(at.position - p.eye);
        const float open = at.uv.x, tip = at.uv.y;
        const float3 coat = lerp(float3(0.52, 0.47, 0.37), float3(0.92, 0.88, 0.76), tip) * lerp(0.45, 1.0, open);
        float3 c = coat * (skyInWater(at.position, n) * 1.5 + sunInWater(at.position, n, p.t, 0.35) * lerp(0.5, 1.0, open));
        const float rim = pow(1.0 - saturate(abs(dot(d, n))), 2.5) * (0.35 + 0.30 * tip);
        c += rim * exp(min(at.position.z, 0.0) * SINK) * (0.25 + saturate(dot(d, SUNWARD))) * float3(0.55, 0.85, 0.75);
        return shown(through(c, at.position, p.eye, p.t));
    }
};
// A dark wet bead: eyes, nose, claws.
struct WetBead : ISurfaceMaterial {
    struct Params { float3 eye; float t; float shine; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal, d = normalize(at.position - p.eye), r = reflect(d, n);
        const float glint = smoothstep(0.90, 0.97, dot(r, normalize(float3(0.30, -0.30, 0.9))));
        const float3 c = float3(0.004, 0.006, 0.008) + p.shine * glint * float3(0.65, 0.95, 0.95) + 0.12 * waterColor(r) * pow(1.0 - saturate(dot(-d, n)), 2.0);
        return shown(through(c, at.position, p.eye, p.t));
    }
};
// Rope and steel of the barrier, with weed on it.
struct WetRope : ISurfaceMaterial {
    struct Params { float3 eye; float t; [Color] float3 colour; float weed; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.position, n = at.normal;
        const float grown = p.weed * smoothstep(0.45, 0.65, fbm3(q * 2.1));
        const float twist = 0.65 + 0.35 * sin((q.x + q.y + q.z) * 95.0);
        const float3 colour = lerp(p.colour * lerp(1.0, twist, p.weed), float3(0.10, 0.16, 0.05), grown);
        return shown(through(colour * (skyInWater(q, n) + sunInWater(q, n, p.t, 0.2)), q, p.eye, p.t));
    }
};
// The sign's face from a picture of distances (red: to the animals, green: to the ring and bar), so that its edges are clean at any size.
float3 signFace(MaterialPoint at, Tex2D face, Sampler smooth) {
    const float2 d = (at.sample(face, smooth).rg - 0.5) / 4.0;
    const float w = 2.0 * max(length(at.uvX), length(at.uvY));
    const float2 k = saturate(0.5 - d / max(w, 1e-4));
    return lerp(lerp(float3(0.80, 0.76, 0.66), float3(0.006, 0.008, 0.012), k.x), float3(0.56, 0.006, 0.004), k.y);
}
struct WetSign : ISurfaceMaterial {
    struct Params { float3 eye; float t; Tex2D face; Sampler smooth; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.position;
        const float dirt = smoothstep(0.42, 0.75, fbm3(q * 3.0));
        const float3 colour = signFace(at, p.face, p.smooth) * lerp(1.0, 0.45, dirt);
        // lit from the front too, by what the water sends back: it hangs with its face from the sun
        const float3 light = exp(min(q.z, 0.0) * SINK * 1.2) * (float3(0.30, 0.46, 0.44) + 0.30 * caustic(underSun(q) * 0.3, p.t));
        return shown(through(colour * light, q, p.eye, p.t));
    }
};
struct Bubble : ISurfaceMaterial {
    struct Params { float3 eye; float t; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal, d = normalize(at.position - p.eye);
        const float rim = pow(1.0 - saturate(dot(-d, n)), 1.5);
        const float3 left = exp(min(at.position.z, 0.0) * SINK);
        const float3 c = waterColor(reflect(d, n)) * 2.2 + left * (rim * float3(0.35, 0.62, 0.60) + smoothstep(0.86, 0.95, n.z) * float3(1.2, 1.4, 1.3));
        return shown(through(c, at.position, p.eye, p.t));
    }
};

// ------------------------------------------------------------------ the whale's skin: u from snout to tail, v round it
static const float2 EYE = float2(0.205, 1.60);
float round_(float2 uv) { return abs(uv.y * 6.28319 - 3.14159); }        // 0 on the back, pi under the belly
float lips(float s) { return 1.40 - 1.6 * s + 90.0 * s * s * s; }

// How far the skin stands out, in metres. `part`: 0 the body, 1 fins and flukes, 2 knobs.
float relief(float2 uv, float part, float3 q) {
    float h = 0.030 * noise3(q * 3.1) + 0.010 * noise3(q * 11.0) + 0.004 * noise3(q * 31.0);
    if (part > 0.5 && part < 1.5) h *= 0.35;
    if (part < 0.5) {
        const float a = round_(uv), s = uv.x, line = lips(s);
        const float throat = smoothstep(line + 0.14, line + 0.30, a) * smoothstep(0.58, 0.44, s) * smoothstep(0.012, 0.05, s);
        h += throat * 0.045 * abs(sin(a * 17.0 + 0.6 * sin(s * 9.0)));
        const float lip = (a - line) * lerp(0.5, 1.1, smoothstep(0.0, 0.2, s));
        h -= 0.022 * exp(-lip * lip / 0.0016) * smoothstep(0.235, 0.21, s);
        const float2 e = float2((s - EYE.x) * 14.0, (a - EYE.y) * 1.15);
        const float r = length(e * float2(0.8, 1.15));
        h += 0.028 * exp(-pow((r - 0.17) / 0.035, 2.0)) + 0.018 * exp(-pow((r - 0.27) / 0.04, 2.0)) - 0.03 * smoothstep(0.13, 0.08, r);
    }
    return h;
}
float3 hideColor(float2 uv, float part, float3 q) {
    const float mott = fbm3(q * 1.7), fine = noise3(q * 9.0), a = round_(uv);
    float3 skin = lerp(float3(0.022, 0.028, 0.036), float3(0.075, 0.088, 0.098), smoothstep(0.35, 0.72, mott));
    float pale = 0.0;
    if (part < 0.5 || part > 1.5) {
        const float from = lerp(2.02, 2.42, smoothstep(0.08, 0.42, uv.x));
        pale = smoothstep(from - 0.07, from + 0.13, a + 1.5 * (mott - 0.5) + 0.25 * (fine - 0.5)) * smoothstep(0.74, 0.58, uv.x + 0.2 * (mott - 0.5));
    }
    else if (part < 1.5) pale = smoothstep(0.44, 0.58, mott + 0.22 * step(0.5, uv.y));
    // old scratches, and the round marks barnacles leave
    const float scratch = abs(noise3(q * float3(0.55, 2.3, 9.0) + 1.3 * noise3(q * 0.5)) - 0.5);
    pale = max(pale, 0.22 * smoothstep(0.020, 0.0, scratch) * smoothstep(0.58, 0.74, noise3(q * float3(1.1, 0.9, 0.9) + 5.0)));
    const float3 cell = floor(q * 2.7), off = float3(rnd(int3(cell) + 11), rnd(int3(cell) + 23), rnd(int3(cell) + 37)) * 0.4 - 0.2;
    const float ring = abs(length(frac(q * 2.7) - 0.5 - off) - 0.10 - 0.10 * rnd(int3(cell) + 51));
    pale = max(pale, 0.5 * smoothstep(0.045, 0.01, ring) * step(0.87, rnd(int3(cell) + 77)));
    skin = lerp(skin, float3(0.50, 0.52, 0.49), pale);
    if (part < 0.5) {
        const float line = a - lips(uv.x);
        skin *= lerp(1.0, 0.25, exp(-line * line / 0.0012) * smoothstep(0.235, 0.21, uv.x));
        const float r = length(float2((uv.x - EYE.x) * 11.2, (a - EYE.y) * 1.32));
        skin = lerp(skin, float3(0.13, 0.15, 0.155), 0.6 * smoothstep(0.42, 0.20, r)) * lerp(0.30, 1.0, smoothstep(0.10, 0.19, r));
    }
    return skin * (part > 0.5 && part < 1.5 ? 0.92 + 0.16 * fine : 0.75 + 0.5 * fine);
}

// An eye: a brown ring about a dark middle, wet. `middle` is where the eyeball's centre lies, in her own measure.
struct WetEye : ISurfaceMaterial {
    struct Params { float3 eye; float t; float2 middle; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal, d = normalize(at.position - p.eye), r = reflect(d, n);
        const float x = length(at.own.xz - p.middle) / 0.10;
        const float3 iris = lerp(float3(0.16, 0.075, 0.025), float3(0.05, 0.025, 0.012), smoothstep(0.35, 0.62, x));
        float3 c = lerp(float3(0.002, 0.003, 0.004), iris, smoothstep(0.22, 0.30, x)) * 0.9;
        c += smoothstep(0.955, 0.985, dot(r, normalize(float3(0.55, -0.25, 0.80)))) * float3(0.85, 1.1, 1.1) + 0.10 * waterColor(r);
        return shown(through(c, at.position, p.eye, p.t));
    }
};
// The line of her mouth is a dark fold, whatever light falls on it.
float fold(float2 uv, float part) {
    const float line = round_(uv) - lips(uv.x);
    return part > 0.5 ? 1.0 : 1.0 - 0.72 * exp(-line * line / 0.0030) * smoothstep(0.24, 0.21, uv.x);
}
struct WetHide : ISurfaceMaterial {
    struct Params { float3 eye; float t; float part; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.own;
        const float3 n = bumped(at, relief(at.uv, p.part, q), relief(at.uv + at.uvX, p.part, q + at.ownX), relief(at.uv + at.uvY, p.part, q + at.ownY));
        const float3 d = normalize(at.position - p.eye);
        const float3 skin = hideColor(at.uv, p.part, q);
        float3 c = skin * (skyInWater(at.position, n) * 2.6 + sunInWater(at.position, n, p.t, 0.12) * 3.0 + float3(0.012, 0.075, 0.10) * (0.6 + 0.4 * n.x));
        const float rim = pow(1.0 - saturate(dot(-d, n)), 3.0);
        c += rim * waterColor(reflect(d, n)) * 0.8 * exp(min(at.position.z, 0.0) * SINK * 0.8);
        return shown(through(c * fold(at.uv, p.part), at.position, p.eye, p.t));
    }
};
// ================================================================== above the water, at the end of the day
// The sky in a direction: gold round the sun, rose, then the blue that night comes in; long clouds lit from below.
float3 skyClear(float3 d, float3 sun) {
    const float e = saturate(d.z), s = saturate(dot(d, sun));
    float3 c = lerp(float3(1.00, 0.30, 0.09), float3(0.50, 0.15, 0.17), smoothstep(0.01, 0.16, e));
    c = lerp(c, float3(0.13, 0.10, 0.25), smoothstep(0.10, 0.34, e));
    c = lerp(c, float3(0.045, 0.075, 0.18), smoothstep(0.30, 0.75, e));
    const float side = saturate(0.5 + 0.5 * dot(normalize(d.xy + 1e-5), normalize(sun.xy)));
    c *= lerp(0.30, 1.0, side * side);
    return c + float3(1.30, 0.58, 0.18) * pow(s, 60.0) * 0.9 + float3(0.9, 0.42, 0.14) * pow(s, 14.0) * 0.45;
}
float3 sky(float3 d, float3 sun, float t) {
    float3 c = skyClear(d, sun);
    const float2 q = float2(d.x / max(d.y, 0.05), d.z / max(d.y, 0.05));
    const float bank = fbm3(float3(q.x * 5.0 + 0.012 * t, q.y * 34.0, 1.7)), wisp = fbm3(float3(q.x * 11.0 + 0.02 * t, q.y * 62.0 + 3.0, 4.2));
    const float cloud = smoothstep(0.50, 0.72, bank * 0.72 + wisp * 0.34) * smoothstep(0.015, 0.06, d.z);
    const float near = pow(saturate(dot(d, sun)), 40.0);
    c = lerp(c, lerp(float3(0.42, 0.13, 0.15), float3(2.1, 0.95, 0.36), near) * (0.55 + 0.75 * wisp), cloud * 0.72);
    return c;
}
float3 sunDisc(float3 d, float3 sun, float wide) {
    const float a = acos(clamp(dot(d, sun), -1.0, 1.0));
    const float low = smoothstep(-wide, wide, d.z - sun.z);
    return lerp(float3(9.0, 3.4, 0.9), float3(16.0, 8.6, 2.9), low) * smoothstep(wide * 1.012, wide * 0.985, a);
}
float3 aired(float3 c, float3 p, float3 eye, float3 sun) {
    const float3 way = p - eye;
    const float far = length(way);
    const float3 d = way / max(far, 1e-4);
    return lerp(skyClear(normalize(float3(d.xy, max(d.z, 0.012))), sun), c, exp(-max(far - 30.0, 0.0) / 260.0));
}

struct Heaven : ISurfaceMaterial {
    struct Params { float3 eye; float t; float3 sun; float wide; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 d = normalize(at.position - p.eye);
        const float3 c = sky(d, p.sun, p.t);
        const float3 disc = sunDisc(d, p.sun, p.wide);
        const float veil = smoothstep(0.46, 0.70, fbm3(float3(d.x * 7.0 + 0.012 * p.t, d.z * 75.0, 9.0))) * smoothstep(p.sun.z + 0.4 * p.wide, p.sun.z - p.wide, d.z);
        return shown(max(c, disc * (1.0 - 0.62 * veil) + c * 0.35 * step(0.001, disc.x)));
    }
};

// How near a ray passes a bar from a to b.
float passes_by(float3 o, float3 d, float3 a, float3 b) {
    const float3 u = b - a, w = o - a;
    const float uu = dot(u, u), ud = dot(u, d), uw = dot(u, w), dw = dot(d, w);
    const float s = saturate((uw - ud * dw) / max(uu - ud * ud, 1e-3));
    const float3 at = a + s * u;
    const float k = max(dot(at - o, d), 0.0);
    return length(o + k * d - at);
}
struct Sea : ISurfaceMaterial {
    struct Params { float3 eye; float t; float3 sun; float wide; float2 broken; float foam; float3 chin, chest, waist, tail, rider; };
    static const uint reads = 0;
    static float2 slopes(float2 q, float t, float far) {
        float2 s = 0.0;
        float2 dir = float2(0.86, 0.51); float k = 1.5, amp = 0.085;
        for (int n = 0; n < 6; ++n) {
            const float2 along = dir * k;
            const float seen = saturate(1.4 - far * k * 0.0045);
            const float x = dot(q, along) + sqrt(4.5 * k) * t * 0.55 + 2.4 * noise2(q * k * 0.23, 40 + n);
            s += along * amp * cos(x) * seen;
            dir = float2(dir.x * 0.28 - dir.y * 0.96, dir.x * 0.96 + dir.y * 0.28); k *= 1.83; amp *= 0.50;
        }
        return s;
    }
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.position, way = q - p.eye;
        const float far = length(way);
        const float3 d = way / far;
        const float3 g = at.normal.z < 0.0 ? -at.normal : at.normal;
        const float2 s = slopes(q.xy, p.t, far) - g.xy / max(g.z, 0.2);
        float3 n = normalize(float3(-s, 1.0));
        n = normalize(n + d * min(dot(-d, n) - 0.6 * saturate(-d.z), 0.0));        // a slope that turns from us is seen as its crest
        float3 r = reflect(d, n); r.z = sqrt(r.z * r.z + 0.0009); r = normalize(r);
        const float c = saturate(dot(-d, n)), f = 0.03 + 0.97 * pow(1.0 - c, 5.0);
        const float3 low = normalize(float3(p.sun.xy, 0.075));      // its path on the water, drawn nearer than it would lie
        const float a = acos(clamp(dot(r, low), -1.0, 1.0));
        const float spread = 0.020 + 0.0009 * min(far, 90.0);
        const float glint = smoothstep(p.wide + spread, p.wide - spread, a);
        float3 seen = skyClear(r, p.sun) * 0.9 + float3(5.0, 2.3, 0.75) * glint;
        const float dark = max(smoothstep(1.7, 0.6, passes_by(q, r, p.chin, p.chest)), max(smoothstep(1.7, 0.6, passes_by(q, r, p.chest, p.waist)), smoothstep(0.80, 0.20, passes_by(q, r, p.waist, p.tail))));
        seen = lerp(seen, float3(0.035, 0.030, 0.050), 0.92 * dark);
        const float k = -q.x / (abs(r.x) < 1e-3 ? 1e-3 : r.x);
        const float3 hit = q + k * r;
        seen *= 1.0 - 0.55 * step(0.0, k) * smoothstep(2.8, 1.9, hit.z) * step(hit.y, 240.0);
        // light that comes through the thin tops of the waves toward us
        const float3 body = float3(0.006, 0.030, 0.040) + float3(0.03, 0.10, 0.075) * saturate(q.z * 1.6 + 0.15) * saturate(dot(d, p.sun));
        float3 col = lerp(body, seen, saturate(f * 1.05));
        const float2 b = q.xy - p.broken;
        const float ring = length(b * float2(0.62, 1.0));
        const float web = fbm3(float3(q.xy * 1.5, 0.35 * p.t)), lace = abs(noise3(float3(q.xy * 2.6, 0.5 * p.t)) - 0.5) * 2.0;
        const float white = saturate(p.foam * smoothstep(5.4, 0.8, ring) * 1.7 * smoothstep(0.36, 0.62, web + 0.2 * (1.0 - lace)));
        col = lerp(col, float3(0.62, 0.42, 0.36) * (0.45 + 0.9 * saturate(dot(n, normalize(p.sun + float3(0, 0, 0.8))))), white);
        return shown(aired(col, q, p.eye, p.sun));
    }
};

float3 dusk(float3 n, float3 sun) {                   // what the whole sky gives a thing that faces `n`
    const float up = 0.5 + 0.5 * n.z;
    return lerp(float3(0.20, 0.115, 0.095), float3(0.17, 0.19, 0.33), up) + float3(0.55, 0.25, 0.12) * pow(saturate(0.5 + 0.5 * dot(n, sun)), 3.0);
}
struct DryHide : ISurfaceMaterial {
    struct Params { float3 eye; float t; float3 sun; float part; float3 left, right; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.own;
        const float3 n = bumped(at, relief(at.uv, p.part, q), relief(at.uv + at.uvX, p.part, q + at.ownX), relief(at.uv + at.uvY, p.part, q + at.ownY));
        const float3 d = normalize(at.position - p.eye);
        const float3 skin = hideColor(at.uv, p.part, q) * 1.1;
        float3 c = skin * (dusk(n, p.sun) * 4.6 + float3(3.2, 1.5, 0.6) * saturate(dot(n, p.sun)));
        const float film = 0.6 + 0.4 * noise3(q * float3(1.5, 6.0, 6.0));          // water runs off her
        const float f = 0.035 + 0.60 * pow(1.0 - saturate(dot(-d, n)), 4.0);
        const float3 r = reflect(d, n);
        const float hot = pow(saturate(dot(r, p.sun)), 40.0);
        c += film * f * (skyClear(normalize(float3(r.xy, abs(r.z) + 0.02)), p.sun) * 1.3 + float3(9.0, 4.4, 1.6) * hot);
        return shown(aired(c * fold(at.uv, p.part) * (1.0 - 0.75 * exp(-dot(at.position - p.left, at.position - p.left) / 0.10)) * (1.0 - 0.75 * exp(-dot(at.position - p.right, at.position - p.right) / 0.10)), at.position, p.eye, p.sun));
    }
};
struct DryCoat : ISurfaceMaterial {
    struct Params { float3 eye; float t; float3 sun; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal, d = normalize(at.position - p.eye);
        const float open = at.uv.x, tip = at.uv.y;
        const float3 coat = lerp(float3(0.62, 0.54, 0.43), float3(0.88, 0.82, 0.70), tip) * lerp(0.4, 1.0, open);
        float3 c = coat * (dusk(n, p.sun) * 0.75 + float3(2.2, 1.1, 0.45) * saturate(dot(n, p.sun) + 0.12));
        c += pow(1.0 - saturate(abs(dot(d, n))), 2.2) * saturate(dot(d, p.sun)) * (0.25 + tip) * float3(1.9, 0.92, 0.36);
        return shown(aired(c, at.position, p.eye, p.sun));
    }
};
struct DryBead : ISurfaceMaterial {
    struct Params { float3 eye; float t; float3 sun; float shine; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal, d = normalize(at.position - p.eye), r = reflect(d, n);
        return shown(aired(float3(0.006, 0.005, 0.006) + 0.10 * skyClear(normalize(float3(r.xy, abs(r.z))), p.sun) + p.shine * smoothstep(0.93, 0.98, dot(r, normalize(float3(0.2, -0.6, 0.75)))) * 0.9, at.position, p.eye, p.sun));
    }
};
struct Steel : ISurfaceMaterial {
    struct Params { float3 eye; float t; float3 sun; [Color] float3 colour; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal, d = normalize(at.position - p.eye);
        const float rust = smoothstep(0.45, 0.7, fbm3(at.position * 2.3));
        const float3 colour = lerp(p.colour, float3(0.16, 0.06, 0.03), rust * 0.7);
        float3 c = colour * (dusk(n, p.sun) * 1.3 + float3(2.4, 1.2, 0.5) * saturate(dot(n, p.sun)));
        c += pow(1.0 - saturate(dot(-d, n)), 3.0) * 0.30 * float3(1.6, 0.8, 0.35);
        return shown(aired(c, at.position, p.eye, p.sun));
    }
};
struct DrySign : ISurfaceMaterial {
    struct Params { float3 eye; float t; float3 sun; Tex2D face; Sampler smooth; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float dirt = smoothstep(0.42, 0.75, fbm3(at.position * 3.0));
        return shown(signFace(at, p.face, p.smooth) * lerp(1.0, 0.6, dirt) * float3(0.46, 0.38, 0.42));
    }
};

// ------------------------------------------------------------------ the finish: glow, colour, grain
struct Glow : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 4.0)] float radius; float amount; float floor; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 9) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb *= smoothstep(p.floor, p.floor + 0.35, dot(c.rgb, float3(0.3, 0.59, 0.11)));
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(1.0 - (1.0 - own.rgb) * (1.0 - saturate(p.amount * mean.rgb)), own.a);
    }
};
struct Finish : IFrameEffect {
    struct Params { float3 lift, gain; float contrast, sat, vignette, grain, still, black, expose; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float3 c = encoded(colour.rgb * p.expose / (1.0 + colour.rgb * (p.expose - 1.0)));
        const float l = dot(c, float3(0.3, 0.59, 0.11));
        c = l + (c - l) * p.sat;
        c = c * p.gain + p.lift * (1.0 - c);
        const float3 x = saturate(c);
        c = lerp(x, x * x * (3.0 - 2.0 * x), p.contrast);
        const float r = length(at.position * float2(0.115, 0.17));
        c *= 1.0 - p.vignette * smoothstep(0.35, 1.25, r);
        const float g = random(seed, 0, int3(int2(floor(at.position / 0.0095)), int(p.still))) + random(seed, 1, int3(int2(floor(at.position / 0.0095)), int(p.still))) - 1.0;
        c += g * p.grain * (0.35 + 0.65 * (1.0 - abs(2.0 * l - 1.0)));
        return float4(linear(saturate(c)) * (1.0 - p.black), colour.a);
    }
};

struct Clay : ISurfaceMaterial {
    struct Params { float3 eye; [Color] float3 colour; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.normal;
        const float l = saturate(dot(n, normalize(float3(0.4, -0.5, 0.8))));
        const float ao = at.uv.x;
        return metalRough(float3(0.0), 0.0, 1.0).emitting(p.colour * (l + 0.15) * lerp(0.4, 1.0, ao) * (0.65 + 0.35 * at.uv.y));
    }
};
