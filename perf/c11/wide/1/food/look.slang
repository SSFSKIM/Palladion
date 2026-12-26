// What the fruit, the wood and the tiles are made of.
import palladion.shader;

static uint mixed(uint3 v) {
    uint h = v.x * 0x9E3779B1u ^ v.y * 0x85EBCA77u ^ v.z * 0xC2B2AE3Du;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}
static float hash1(int3 c) { return float(mixed(uint3(c)) & 0xFFFFFFu) / 16777216.0; }
static float3 hash3(int3 c) {
    const uint h = mixed(uint3(c));
    return float3(float(h & 0x3FFu), float((h >> 10) & 0x3FFu), float((h >> 20) & 0x3FFu)) / 1024.0;
}
static float noise(float3 p) {  // -1 to 1
    const float3 f = floor(p), w = p - f, s = w * w * (3.0 - 2.0 * w);
    const int3 c = int3(f);
    float v[8];
    for (int k = 0; k < 8; ++k) v[k] = hash1(c + int3(k & 1, (k >> 1) & 1, (k >> 2) & 1));
    const float a = lerp(lerp(v[0], v[1], s.x), lerp(v[2], v[3], s.x), s.y);
    const float b = lerp(lerp(v[4], v[5], s.x), lerp(v[6], v[7], s.x), s.y);
    return 2.0 * lerp(a, b, s.z) - 1.0;
}
static float fbm(float3 p) { return 0.53 * noise(p) + 0.27 * noise(p * 2.03 + 7.1) + 0.13 * noise(p * 4.11 + 3.7) + 0.07 * noise(p * 8.3 + 1.9); }
static float3 slope(float3 p, float e) {  // the way fbm rises
    const float o = noise(p);
    return float3(noise(p + float3(e, 0, 0)) - o, noise(p + float3(0, e, 0)) - o, noise(p + float3(0, 0, e)) - o) / e;
}
// Freckles: how near the nearest of the points strewn one a cell, those of less than `share` alone.
static float specks(float3 p, float share, float size) {
    const int3 c = int3(floor(p));
    float got = 0.0;
    for (int k = 0; k < 27; ++k) {
        const int3 d = c + int3(k % 3, (k / 3) % 3, k / 9) - 1;
        const float3 r = hash3(d);
        if (hash1(d + 91) > share) continue;
        const float reach = size * (0.45 + 0.75 * hash1(d + 17));
        got = max(got, 1.0 - smoothstep(0.55 * reach, reach, length(p - float3(d) - r)));
    }
    return got;
}

struct Tomato : ISurfaceMaterial {
    struct Params { float ripe; float3 middle; float3x3 turn; float size; float own; float3 eye; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = mul(p.turn, at.own - p.middle) / p.size;
        const float around = atan2(q.y, q.x), out_ = length(q.xy);
        const float rays = noise(float3(cos(around) * 5.0, sin(around) * 5.0, p.own + 0.6 * q.z)) * smoothstep(0.1, 0.5, out_);
        const float blotch = fbm(q * 1.7 + p.own);
        // The blossom end, below, turns first.
        const float r = p.ripe * 1.5 - 0.25 * (q.z + 1.0) + 0.16 * blotch + 0.05 * rays;
        float3 c = float3(0.165, 0.300, 0.050);
        c = lerp(c, float3(0.400, 0.440, 0.120), smoothstep(0.02, 0.30, r));
        c = lerp(c, float3(0.660, 0.225, 0.040), smoothstep(0.26, 0.52, r));
        c = lerp(c, float3(0.600, 0.070, 0.014), smoothstep(0.44, 0.74, r));
        c = lerp(c, float3(0.420, 0.012, 0.006), smoothstep(0.74, 1.02, r));
        const float shoulder = smoothstep(0.25, 0.75, q.z) * (1.0 - smoothstep(0.35, 0.8, r));
        c *= lerp(1.0, 0.62, shoulder);
        c *= 1.0 + 0.10 * rays;
        const float dots = specks(q * 22.0, 0.55, 0.32);
        c = lerp(c, c * 1.35 + 0.02, 0.45 * dots * resolved(0.05, max(length(at.ownX), length(at.ownY)) / p.size));
        const float3 bump = mul(transpose(p.turn), slope(q * 3.0, 0.05));
        const float3 n = normalize(at.normal - 0.010 * (bump - at.normal * dot(bump, at.normal)));
        const float rim = 1.0 - saturate(dot(at.normal, normalize(p.eye - at.position)));
        return metalRough(c, 0.0, 0.20 + 0.05 * blotch).withNormal(n).occluded(1.0 - 0.85 * rim * rim * rim);
    }
};

struct Banana : ISurfaceMaterial {
    struct Params { float ripe; float own; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float a = at.uv.x * 6.2831853, s = at.uv.y;
        const float blotch = fbm(at.own * 0.9 + p.own), fine = fbm(at.own * float3(5.0) + p.own);
        const float ends = max(1.0 - smoothstep(0.08, 0.34, s), smoothstep(0.80, 0.97, s));
        const float r = p.ripe * 1.25 - 0.28 * ends + 0.10 * blotch;
        float3 c = float3(0.115, 0.270, 0.030);
        c = lerp(c, float3(0.360, 0.470, 0.055), smoothstep(0.10, 0.42, r));
        c = lerp(c, float3(0.780, 0.560, 0.052), smoothstep(0.36, 0.68, r));
        c = lerp(c, float3(0.760, 0.440, 0.036), smoothstep(0.85, 1.15, r));
        c *= 1.0 + 0.10 * blotch + 0.06 * fine;
        // Long fine streaks, and the five ridges.
        const float streak = noise(float3(a * 14.0, s * 5.0, p.own));
        c *= 1.0 + 0.05 * streak;
        const float ridge = pow(saturate(0.5 + 0.5 * cos(5.0 * a)) + 1e-4, 14.0);
        const float old = smoothstep(0.80, 1.12, r + 0.05);
        const float3 brown = float3(0.115, 0.046, 0.014);
        c = lerp(c, brown, ridge * (0.10 + 0.28 * old) * (0.6 + 0.4 * fine));
        const float where_ = saturate(0.55 + 1.3 * fbm(at.own * 0.55 + 3.0 * p.own));
        const float freckles = max(specks(at.own * 4.2 + p.own, 0.75 * where_ * old, 0.40), specks(at.own * 9.0 + p.own, 0.6 * where_ * old, 0.36));
        c = lerp(c, brown, 0.86 * freckles * old);
        // The tip and the neck are dry.
        const float tip = smoothstep(0.955, 0.985, s + 0.008 * fine);
        c = lerp(c, float3(0.030, 0.018, 0.012), tip);
        c = lerp(c, lerp(float3(0.16, 0.20, 0.04), float3(0.20, 0.11, 0.035), old), (1.0 - smoothstep(0.015, 0.09, s)) * 0.8);
        return metalRough(c, 0.0, 0.42 + 0.10 * fine + 0.25 * tip);
    }
};

struct Avocado : ISurfaceMaterial {
    struct Params { float ripe; float3 middle; float3x3 turn; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = mul(p.turn, at.own - p.middle);
        const float blotch = fbm(q * 1.1 + 4.0);
        const float r = saturate(p.ripe * 1.4 - 0.2 + 0.35 * blotch);
        float3 c = lerp(float3(0.060, 0.120, 0.018), float3(0.062, 0.040, 0.018), smoothstep(0.1, 0.55, r));
        c = lerp(c, float3(0.024, 0.012, 0.016), smoothstep(0.45, 0.95, r));
        const float pale = specks(q * 7.0, 0.7, 0.30);
        c = lerp(c, lerp(float3(0.22, 0.30, 0.06), float3(0.075, 0.040, 0.030), r), 0.55 * pale);
        const float3 s = slope(q * 6.5, 0.08) + 0.7 * slope(q * 13.0 + 5.0, 0.08);
        const float3 bump = mul(transpose(p.turn), s);
        const float3 n = normalize(at.normal - 0.16 * (bump - at.normal * dot(bump, at.normal)));
        return metalRough(c * (1.0 + 0.2 * noise(q * 6.5)), 0.0, 0.36).withNormal(n);
    }
};

struct Strawberry : ISurfaceMaterial {
    struct Params { float age; float3 sun; float3 middle; float3x3 turn; float size; float3 toward; };
    static const uint reads = kReadsUv;  // u: how deep in a seed's pit
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = mul(p.turn, at.own - p.middle) / p.size;
        const float blotch = fbm(q * 1.9 + 11.0), fine = fbm(q * 9.0), pit = saturate(at.uv.x);
        const float green = smoothstep(0.15, 0.95, q.z + 0.35 * blotch);
        float3 c = lerp(float3(0.600, 0.560, 0.300), float3(0.340, 0.470, 0.110), 0.9 * green);
        const float blush = smoothstep(0.10, 1.2, 0.35 * q.x - 0.65 * q.z + 0.8 * blotch);
        c = lerp(c, float3(0.700, 0.240, 0.150), 0.55 * blush);
        c = lerp(c, c * float3(0.62, 0.66, 0.42), 0.75 * pit * pit);
        c *= 1.0 + 0.12 * fine;
        const float3 bump = mul(transpose(p.turn), slope(q * 5.0, 0.05) + 0.6 * slope(q * 14.0, 0.05));
        const float3 n = normalize(at.normal - (0.020 + 0.05 * p.age) * (bump - at.normal * dot(bump, at.normal)));
        // Light goes some way under the skin, so that it is lit a little past where the sun ends, and warmer there.
        const float facing = dot(at.normal, p.toward);
        const float under = saturate((facing + 0.55) / 1.55) - saturate(facing);
        return metalRough(c, 0.0, 0.27 + 0.08 * p.age + 0.06 * fine).withNormal(n).emitting(p.sun * c * float3(1.0, 0.80, 0.55) * under);
    }
};

// Sepals, stalks: green, drier at their ends as they age.
struct Leaf : ISurfaceMaterial {
    struct Params { float dry; [Color] float3 green; [Color] float3 pale; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float n = fbm(at.own * 7.0);
        const float off = (at.uv.x - 0.5) * 14.0, vein = exp(-off * off);
        float3 c = lerp(p.green, p.pale, saturate(0.35 * vein + 0.25 + 0.5 * n));
        const float d = smoothstep(0.35, 1.0, at.uv.y + 0.25 * n + p.dry - 0.55) * smoothstep(0.0, 0.3, p.dry);
        c = lerp(c, float3(0.20, 0.115, 0.045), d);
        return metalRough(c, 0.0, 0.55);
    }
};

struct Wood : ISurfaceMaterial {
    struct Params { float plank; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 q = at.position;
        const float row = floor(q.y / p.plank + 0.37), across = frac(q.y / p.plank + 0.37);
        const float3 r = hash3(int3(int(row), 5, 9));
        const float3 g = float3(q.x * 0.10 + 17.0 * r.x, q.y * 0.9 + 9.0 * r.y, 4.0 * r.z);
        const float warp = fbm(g * float3(1.0, 0.8, 1.0));
        const float rings = 0.5 + 0.5 * sin(6.2831853 * (g.y * 1.5 + 2.2 * warp));
        const float fibre = fbm(float3(q.x * 0.9, q.y * 26.0, r.x * 31.0));
        const float pores = smoothstep(0.30, 0.62, noise(float3(q.x * 1.7, q.y * 48.0, r.y * 13.0)));
        const float detail = resolved(0.05, max(length(at.ownX), length(at.ownY)));
        float3 c = lerp(float3(0.150, 0.075, 0.034), float3(0.300, 0.165, 0.080), rings * 0.65 + 0.35 * r.z);
        c *= 1.0 + 0.30 * fibre;
        c *= 1.0 - 0.34 * pores * detail;
        const float edge = min(across, 1.0 - across) * p.plank;
        const float joint = 1.0 - smoothstep(0.012, 0.035, edge);
        c *= 1.0 - 0.80 * joint;
        const float worn = fbm(q * 0.45);
        return metalRough(c, 0.0, 0.40 + 0.10 * fibre + 0.10 * worn + 0.3 * joint);
    }
};

struct Tiles : ISurfaceMaterial {
    struct Params { float side; [Color] float3 glaze; [Color] float3 deep; [Color] float3 grout; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 u = float2(at.position.x + 0.7, at.position.z + 0.02) / p.side;
        const float2 cell = floor(u), w = frac(u) - 0.5;
        const float3 r = hash3(int3(int(cell.x), int(cell.y), 3)), r2 = hash3(int3(int(cell.x), int(cell.y), 8));
        const float cloudy = fbm(float3(u * 1.6 + 9.0 * r.xy, r.z * 5.0));
        float3 c = lerp(p.deep, p.glaze, saturate(0.5 + 0.9 * (r.z - 0.5) + 0.7 * cloudy));
        const float2 a = abs(w);
        const float edge = (0.5 - max(a.x, a.y)) * p.side + 0.012 * noise(float3(u * 9.0, 1.0));
        const float joint = 1.0 - smoothstep(0.030, 0.050, edge);
        const float lip = (1.0 - smoothstep(0.05, 0.16, edge)) * (1.0 - joint);
        const float2 way = a.x > a.y ? float2(sign(w.x), 0.0) : float2(0.0, sign(w.y));
        const float3 wave = slope(float3(u * 1.3 + 5.0 * r.xy, r2.x * 9.0), 0.05);
        const float2 lean = 0.055 * (r2.xy - 0.5) + 0.030 * wave.xy + 0.35 * lip * way;
        const float3 n = normalize(float3(lean.x, -1.0, lean.y));
        c = lerp(c, p.grout, joint);
        return metalRough(c, 0.0, lerp(0.16 + 0.06 * cloudy, 0.9, joint)).withNormal(joint > 0.5 ? float3(0.0, -1.0, 0.0) : n);
    }
};

struct Seed : ISurfaceMaterial {
    struct Params { [Color] float3 green; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.green * (1.0 + 0.3 * noise(at.own * 9.0)), 0.0, 0.38); }
};
