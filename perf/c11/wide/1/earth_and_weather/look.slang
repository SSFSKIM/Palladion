import palladion.shader;

// Two black holes over a dark sea of space-time: every ray of the picture is bent by both of them, meets the discs and
// the sheet, and goes on, mirrored by it, to the stars.

static const float PI = 3.14159265;
static const float TC = 4.3;      // when they merge
static const float DEL = 0.20;    // the plunge begins this long before
static const float SEP0 = 8.4;    // how far apart they are at 0 s
static const float W0 = 2.7;      // and how fast they go round then
static const float SPEED = 7.7;  // of the waves over the sheet
static const float2 RS = float2(0.46, 0.38);
static const float LIFT = 2.3;    // of the holes over the sheet
static const float WRING = 8.7;
static const float2 HOME = float2(7.3, -22.4);  // of the Earth

float hash1(uint n) {
    n = n * 747796405u + 2891336453u;
    n = ((n >> ((n >> 28u) + 4u)) ^ n) * 277803737u;
    n = (n >> 22u) ^ n;
    return float(n) * 2.3283064e-10;
}
uint mix3(int3 c) { return uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u; }

float noise3(float3 x) {
    const float3 f0 = floor(x);
    const int3 i = int3(f0);
    float3 f = x - f0;
    f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float v[8];
    for (int k = 0; k < 8; ++k) v[k] = hash1(mix3(i + int3(k & 1, (k >> 1) & 1, k >> 2)));
    return lerp(lerp(lerp(v[0], v[1], f.x), lerp(v[2], v[3], f.x), f.y), lerp(lerp(v[4], v[5], f.x), lerp(v[6], v[7], f.x), f.y), f.z);
}
float fbm(float3 x, int octaves) {
    float a = 0.5, s = 0.0;
    for (int k = 0; k < 8 && k < octaves; ++k) { s += a * noise3(x); x = 2.03 * x.yzx + 17.3; a *= 0.5; }
    return s;
}

// ---- what happens when

struct Orbit { float phase; float omega; float sep; };
Orbit orbit(float t) {
    Orbit o;
    const float tau = TC - t;
    const float x = max(tau, DEL) / TC;
    o.phase = -1.6 * W0 * TC * pow(x, 0.625);
    o.omega = W0 * pow(x, -0.375);
    o.sep = SEP0 * pow(x, 0.25);
    if (tau < DEL) {
        const float s = DEL - tau;
        o.phase += WRING * s - (WRING - o.omega) * 0.1 * (1.0 - exp(-s / 0.1));
        o.sep *= exp(-s / (4.0 * DEL) - s * s / 0.05);
        o.omega = WRING;
    }
    return o;
}

// ---- the sheet

float swell(float2 p, float t, float r) {
    const float tr = t - r / SPEED;
    const float tau = TC - tr;
    const float x = max(tau, DEL) / TC;
    float phase = -1.6 * W0 * TC * pow(x, 0.625);
    float amp = 0.34 * pow(x, -0.25);
    if (tau < DEL) {
        const float s = DEL - tau;
        const float om = W0 * pow(x, -0.375);
        phase += WRING * s - (WRING - om) * 0.1 * (1.0 - exp(-s / 0.1));
        amp *= 0.70 * exp(-s * s / 1.5) + 0.30 * exp(-s / 1.7);
    }
    const float r2 = r * r + 1e-4;
    const float c = (p.x * p.x - p.y * p.y) / r2, q = 2.0 * p.x * p.y / r2;
    return amp * (c * cos(2.0 * phase) + q * sin(2.0 * phase)) * (r2 / (r2 + 12.0)) / pow(1.0 + r / 7.0, 0.30) * exp(-r * r / 6000.0);
}
struct World {
    float t;
    float3 at0, at1;   // the holes
    float sep, after;  // after: seconds since the merger, or less than 0
    float3 n0, n1;     // which way each disc faces
    float2 rout;       // how far each goes out
    float own;         // how much there still is of the two discs
    float flash;
    float3 earth;      // where the Earth floats
    float3 size;       // and how the wave has pulled it, across, towards the camera and up
};
World world(float t) {
    World w;
    const Orbit o = orbit(t);
    w.t = t;
    const float2 d = float2(cos(o.phase), sin(o.phase));
    const float m = RS.x + RS.y;
    w.at0 = float3(d * o.sep * RS.y / m, LIFT);
    w.at1 = float3(-d * o.sep * RS.x / m, LIFT);
    w.sep = o.sep;
    w.after = t - TC;
    w.n0 = normalize(float3(0.16, -0.10, 1.0));
    w.n1 = normalize(float3(-0.13, -0.2, 1.0));
    w.rout = clamp(float2(0.42, 0.37) * o.sep, float2(1.75, 1.5), float2(3.0, 2.5));
    w.own = smoothstep(0.3, 2.2, o.sep);
    const float s = w.after - 0.08;
    w.flash = s < 0.0 ? exp(-s * s / 0.010) : exp(-s / 0.20);
    const float strain = swell(HOME, t, length(HOME));
    w.earth = float3(HOME, 2.15 + 0.42 * strain);
    w.size = 1.15 * float3(1.0 + 0.24 * strain, 1.0, 1.0 - 0.24 * strain);
    return w;
}

float well(float2 p, float3 at, float rs) {
    const float2 d = p - at.xy;
    return -1.6 * (rs / 0.42) / (1.0 + dot(d, d) / 1.9);
}
float sheet(float2 p, World w) {
    const float r = length(p);
    if (r > 90.0) return 0.0;
    const float2 d = p - HOME;
    return swell(p, w.t, r) + well(p, w.at0, RS.x) + well(p, w.at1, RS.y) - 1.0 / (1.0 + dot(d, d) / 1.6);
}

// How much of a footprint `w` wide round `u` lies on lines a share `n` of a cell wide, one at every whole number.
float lines(float u, float n, float w) {
    w = max(w, 1e-4);
    const float a = u + 0.5 * (w + n), b = u - 0.5 * w + 0.5 * n;
    return saturate((floor(a) + min(frac(a) / n, 1.0) - floor(b) - min(frac(b) / n, 1.0)) * n / w);
}

// ---- the sky

float3 toSky(float2 uv) {
    const float a = (uv.x - 0.5) * 2.0 * PI, e = (uv.y - 0.5) * PI;
    return float3(cos(e) * cos(a), cos(e) * sin(a), sin(e));
}
float2 skyUv(float3 d) { return float2(atan2(d.y, d.x) / (2.0 * PI) + 0.5, asin(clamp(d.z, -1.0, 1.0)) / PI + 0.5); }

struct Galaxy : IDataTexel {
    struct Params { float unused; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float3 d = toSky((float2(xy) + 0.5) / float2(extent));
        const float3 pole = normalize(float3(-0.60, -0.20, 0.77));
        const float lat = dot(d, pole);
        const float3 warp = float3(fbm(d * 3.0, 6), fbm(d * 3.0 + 9.0, 6), fbm(d * 3.0 + 21.0, 6)) - 0.5;
        const float cloud = fbm(d * 5.0 + 2.0 * warp, 8);
        const float fine = fbm(d * 19.0 + 4.0 * warp, 7);
        const float core = exp(-dot(d - float3(-0.42, 0.84, 0.10), d - float3(-0.42, 0.84, 0.10)) / 0.30);
        const float wide = 0.13 + 0.10 * core, off = lat + 0.12 * warp.x;
        const float band = exp(-off * off / (wide * wide));
        const float lane = lat + 0.16 * warp.y + 0.03 * (fine - 0.5);
        const float dust = smoothstep(0.44, 0.60, fbm(d * 7.0 + 3.0 * warp + 40.0, 8) + 0.10 * core) * exp(-lane * lane / 0.0110);
        const float light = band * (0.18 + 2.6 * cloud * cloud * cloud + 1.1 * fine * fine * cloud) * (1.0 - 0.93 * dust) * (0.55 + 1.1 * core);
        const float glow = saturate(0.55 * core + 1.5 * band * cloud * cloud + 0.25 * (fine - 0.5));
        float3 tone = lerp(lerp(float3(0.24, 0.42, 1.0), float3(0.72, 0.62, 0.95), saturate(2.0 * glow)), float3(1.0, 0.80, 0.60), saturate(2.0 * glow - 0.75));
        tone = lerp(tone, float3(1.0, 0.42, 0.22), 0.55 * dust);
        const float3 rose = float3(0.9, 0.16, 0.26) * band * smoothstep(0.60, 0.80, fbm(d * 9.0 + 2.0 * warp + 60.0, 7));
        const float3 all = float3(0.0014, 0.0030, 0.0085) * (0.3 + 1.4 * cloud) + 0.16 * pow(light, 1.25) * tone + 0.035 * rose;
        const float grey = dot(all, float3(0.21, 0.72, 0.07));
        return float4(1.15 * max(lerp(float3(grey), all, 1.45), 0.0), light);
    }
};

float3 stars(float3 d, float cells, float share, float pix, float power) {
    // one star or none in each cell of a cube's faces
    const float3 a = abs(d);
    int face;
    float2 q;
    if (a.x > a.y && a.x > a.z) { face = d.x > 0.0 ? 0 : 1; q = d.yz / a.x; }
    else if (a.y > a.z) { face = d.y > 0.0 ? 2 : 3; q = d.xz / a.y; }
    else { face = d.z > 0.0 ? 4 : 5; q = d.xy / a.z; }
    const float2 g = (q * 0.5 + 0.5) * cells;
    const int2 c = int2(floor(g));
    const uint h = mix3(int3(c, face + int(cells) * 8));
    if (hash1(h) > share) return 0.0;
    const float2 off = frac(g) - (0.2 + 0.6 * float2(hash1(h + 1u), hash1(h + 2u)));
    const float pick = hash1(h + 3u), mag = pow(pick, 26.0);
    const float size = max(pix * 0.60, 0.0002) * (1.0 + 1.1 * mag);
    const float dist = length(off) / cells * 2.0;
    const float hue = hash1(h + 4u);
    const float3 tone = hue < 0.5 ? lerp(float3(0.62, 0.76, 1.0), 1.0, 2.0 * hue) : lerp(1.0, float3(1.0, 0.74, 0.5), 2.0 * hue - 1.0);
    return tone * (power * (0.02 + 0.14 * pick * pick * pick * pick + 5.0 * mag)) * exp(-dist * dist / (size * size));
}

// ---- the discs

float3 heat(float x) {
    const float3 a = float3(0.60, 0.050, 0.002), b = float3(1.0, 0.22, 0.020), c = float3(1.0, 0.50, 0.12), e = float3(1.0, 0.82, 0.58), f = float3(0.86, 0.93, 1.0);
    if (x < 0.25) return lerp(a, b, x * 4.0);
    if (x < 0.55) return lerp(b, c, (x - 0.25) / 0.3);
    if (x < 1.0) return lerp(c, e, (x - 0.55) / 0.45);
    return lerp(e, f, saturate(x - 1.0));
}

// Light and cover of the disc of the hole at `at` where the ray, going along `v`, passes its plane at `p`.
float4 disc(float3 p, float3 v, float3 at, float3 n, float rs, float rin, float rout, float gain, float t, float which, Tex2D grainy, Sampler tiled) {
    const float3 d = p - at;
    const float r = length(d);
    if (r < rin || r > rout) return 0.0;
    const float3 e1 = normalize(cross(n, float3(0.0, 1.0, 0.0))), e2 = cross(n, e1);
    const float ang = atan2(dot(d, e2), dot(d, e1));
    const float spin = 5.5 * pow(rin / r, 1.5);
    // The gas shears as it goes round: two ages of it, one fading in as the other gets too thin.
    float gas = 0.0;
    for (int k = 0; k < 2; ++k) {
        const float age = frac(t / 1.6 + 0.5 * float(k) + which * 0.37);
        const float turn = ang - spin * (age - 0.5) * 1.6 - 3.0 * t;
        const float2 uv = float2(turn / (2.0 * PI) * 2.0 + 0.31 * float(k) + which, 0.5 * r / rs * 0.22 + 0.5 * float(k));
        gas += (1.0 - abs(2.0 * age - 1.0)) * grainy.SampleLevel(tiled, uv, 0.0).x;
    }
    const float x = rin / r;
    const float edge = smoothstep(rin, rin * 1.22, r) * (1.0 - smoothstep(0.55 * rout, rout, r));
    const float3 way = normalize(cross(n, d));
    const float beta = 0.52 * sqrt(x);
    const float dop = sqrt(1.0 - beta * beta) / (1.0 + beta * dot(way, v));
    const float body = smoothstep(0.12, 0.85, gas);
    const float warm = 0.92 * pow(x, 0.8) * dop * (0.72 + 0.5 * body);
    const float power = gain * pow(x, 2.0) * dop * dop * dop * (0.10 + 1.6 * body * body);
    return float4(heat(warm) * power * edge, saturate(edge * (0.35 + 0.75 * body)));
}

// ---- the camera

struct Eye { float3 at; float3 ahead; float3 right; float3 up; float zoom; };
float ease(float x) { x = saturate(x); return x * x * x * (x * (x * 6.0 - 15.0) + 10.0); }
Eye eye(float t) {
    const float far = 13.4 + 1.25 * t + 10.6 * ease((t - 2.9) / 4.3);
    const float turn = -1.86 + 0.052 * t;
    const float high = 4.2 + 3.0 * ease((t + 0.6) / 4.4) - 3.4 * ease((t - 3.9) / 2.8);
    Eye e;
    e.at = float3(far * cos(turn), far * sin(turn), high);
    const float2 side = float2(-sin(turn), cos(turn));
    const float3 to = float3(side * 5.6 * ease((t - 4.6) / 2.8), lerp(1.75, 2.5, ease((t - 3.9) / 2.8)));
    e.ahead = normalize(to - e.at);
    e.right = normalize(cross(e.ahead, float3(0.0, 0.0, 1.0)));
    e.up = cross(e.right, e.ahead);
    e.zoom = tan(0.5 * 40.0 * PI / 180.0);
    return e;
}

float3 squeeze(float3 c) { return c / (1.0 + max(c.x, max(c.y, c.z))); }
float3 unsqueeze(float3 c) { return c / max(1.0 - max(c.x, max(c.y, c.z)), 0.002); }

// ---- the Earth

struct Ground : IDataTexel {
    struct Params { Tex2D land; Sampler around; };
    typealias Texel = float4;  // its colour, and the clouds
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 uv = (float2(xy) + 0.5) / float2(extent);
        const float lat = (0.5 - uv.y) * PI, lon = (uv.x - 0.5) * 2.0 * PI;
        const float3 d = float3(cos(lat) * cos(lon), cos(lat) * sin(lon), sin(lat));
        const float rough = fbm(d * 14.0, 6) - 0.5;
        const float3 map = encoded(p.land.SampleLevel(p.around, uv + 0.006 * float2(rough, fbm(d * 14.0 + 30.0, 6) - 0.5), 0.0).rgb);
        const float shore = smoothstep(0.42, 0.58, map.x + (0.22 + 0.5 * smoothstep(0.9, 1.15, abs(lat))) * rough);
        const float hills = fbm(d * 22.0 + 5.0, 6);
        const float cold = smoothstep(0.98, 1.22, abs(lat) + 0.35 * (hills - 0.5));
        const float dry = saturate(map.z + 0.5 * (hills - 0.5) * map.z);
        const float3 green = lerp(float3(0.016, 0.040, 0.012), float3(0.082, 0.088, 0.036), saturate(1.7 * hills - 0.3 + 0.5 * smoothstep(0.2, 0.9, abs(lat))));
        const float3 sand = lerp(float3(0.27, 0.165, 0.085), float3(0.46, 0.325, 0.195), smoothstep(0.25, 0.75, hills));
        float3 soil = lerp(green, sand, smoothstep(0.12, 0.62, dry));
        soil = lerp(soil, float3(0.40, 0.45, 0.52) * (0.8 + 0.4 * hills), cold);
        const float3 sea = lerp(float3(0.003, 0.016, 0.060), float3(0.010, 0.070, 0.130), smoothstep(0.04, 0.40, map.y + map.x) * 0.8);
        // The weather: bands of cloud, wound up by storms on either side of the equator.
        float3 q = d;
        for (int k = 0; k < 9; ++k) {
            const float a = float(k) * 0.72 - 1.1 + 0.4 * hash1(uint(k) + 3u), b = (k & 1) != 0 ? 0.80 + 0.2 * hash1(uint(k)) : -0.72 - 0.25 * hash1(uint(k) + 9u);
            const float3 c = float3(cos(b) * cos(a), cos(b) * sin(a), sin(b));
            const float wind = (b > 0.0 ? 2.2 : -2.2) * exp(-dot(d - c, d - c) / 0.03);
            q = q * cos(wind) + cross(c, q) * sin(wind) + c * dot(c, q) * (1.0 - cos(wind));
        }
        const float3 warp = float3(fbm(q * 3.0, 5), fbm(q * 3.0 + 8.0, 5), fbm(q * 3.0 + 19.0, 5)) - 0.5;
        const float mass = 0.80 * fbm(q * float3(4.0, 4.0, 6.5) + 2.2 * warp, 8) + 0.20 * fbm(q * 17.0 + 3.0 * warp, 6);
        const float belt = 0.16 * exp(-(lat - 0.07) * (lat - 0.07) / 0.012) + 0.17 * smoothstep(0.55, 0.85, abs(lat)) - 0.17 * exp(-(abs(lat) - 0.42) * (abs(lat) - 0.42) / 0.02);
        const float cloud = smoothstep(0.55, 0.86, mass + belt + 0.10 * (fbm(q * 26.0 + 3.0 * warp, 5) - 0.5));
        return float4(lerp(sea, soil, shore), cloud);
    }
};

// Light from the Earth where a ray along `v` meets it: `n` on the ball as it would be unpulled.
float3 ground(float3 n, float3 out, float3 v, World w, Tex2D face, Sampler around) {
    const float3 front = normalize(float3(HOME, 0.0)), side = float3(-front.y, front.x, 0.0);
    const float3 pole = normalize(float3(0.0, 0.0, 1.0) + 0.10 * front - 0.36 * side);
    const float3 mid = normalize(front - pole * dot(front, pole)), east = cross(pole, mid);
    const float lon = atan2(dot(n, east), dot(n, mid)) + 0.36 + 0.05 * w.t, lat = asin(clamp(dot(n, pole), -1.0, 1.0));
    const float4 it = face.SampleLevel(around, float2(lon / (2.0 * PI) + 0.5, 0.5 - lat / PI), 0.0);
    const float3 sun = normalize(-0.86 * side + 0.02 * front + float3(0.0, 0.0, 0.46));
    const float up = dot(out, sun);
    const float day = smoothstep(-0.10, 0.22, up) * (0.12 + 0.88 * saturate(up));
    const float rim = pow(1.0 - saturate(-dot(out, v)), 3.0);
    const float glint = it.a > 0.5 || it.r > 0.02 ? 0.0 : pow(saturate(dot(out, normalize(sun - v))), 28.0) * 0.07;
    const float3 body = float3(0.010, 0.024, 0.052) + lerp(it.rgb, float3(0.60, 0.64, 0.70), 0.90 * it.a) * 1.55 + glint;
    const float3 hole = normalize(float3(0.0, 0.0, LIFT) - w.earth);
    return day * (body * float3(1.0, 0.96, 0.90) + rim * float3(0.25, 0.60, 1.40)) + body * float3(0.0015, 0.004, 0.010)
         + saturate(dot(out, hole) + 0.1) * (body * 0.25 + 1.6 * rim) * float3(1.0, 0.45, 0.14);
}

struct Trace : IFramePasses {
    struct Params {
        float t;
        [Range(1, 16)] int samples;
        float shutter;
        Tex2D galaxy;
        Tex2D grainy;
        Tex2D face;
        Sampler around;
        Sampler tiled;
    };
    static int passes(Params p, int2 extent, float step) { return clamp(p.samples, 1, 16); }

    // A star right behind a hole is drawn out into a whole ring, for the few frames it lies there: it would flash. How much
    // of it to show, by the way it lies as seen from the eye.
    static float beside(float3 d, float3 eye, World w) {
        return smoothstep(0.012, 0.055, min(length(d - normalize(w.at0 - eye)), length(d - normalize(w.at1 - eye))));
    }

    static float3 sky(Params p, float3 d, float pix, bool mirrored, float turned, float shown) {
        float3 c = p.galaxy.SampleLevel(p.around, skyUv(d), 0.0).rgb;
        if (mirrored) return 0.4 * c;
        if (turned > 2.6) return c;
        c += shown * (1.0 - smoothstep(1.4, 2.6, turned)) * (stars(d, 60.0, 0.32, pix, 1.0) + stars(d, 170.0, 0.5, pix, 0.42) + stars(d, 380.0, 0.6, pix, 0.8 * (0.10 + 4.0 * dot(c, 1.0))));
        return c;
    }

    // How the holes bend what goes along `v`.
    static float3 pull(float3 at, float3 v, World w) {
        const float3 a = at - w.at0, b = at - w.at1, ca = cross(a, v), cb = cross(b, v);
        const float aa = dot(a, a), bb = dot(b, b);
        return -1.5 * (RS.x * dot(ca, ca) * a / (aa * aa * sqrt(aa)) + RS.y * dot(cb, cb) * b / (bb * bb * sqrt(bb)));
    }

    // `v1` and `v2` are the ways of the pixels beside it and above it: what they meet says how much of the sheet a pixel sees.
    static float3 ray(Params p, float3 at, float3 v, float3 v1, float3 v2, float pix, World w, float2 haze) {
        const float3 eye0 = at;
        float3 at1 = at, at2 = at;
        float3 got = 0.0, through = 1.0;
        float gone = 0.0;
        float turned = 0.0;    // how far round the holes have bent it: what comes from twice round is too fine to draw
        bool mirrored = false;
        float since = -1.0;  // where it was mirrored: it does not meet the sheet again at once
        float gap = max(at.z - 1.0, 0.1);
        const float rsAll = RS.x + RS.y;
        for (int i = 0; i < 420; ++i) {
            const float3 a = at - w.at0, b = at - w.at1;
            const float da = length(a), db = length(b);
            const float near = min(da, db);
            if (RS.x / da + RS.y / db > 1.0) return got;
            const float mid = length(at);
            if (gone > 170.0 || (mid > 50.0 && (v.z > 0.0 || mirrored || mid > 95.0) && dot(at, v) > 0.0)) break;
            float ds = max(0.070 * (near - 0.5 * RS.y), 0.012);
            const float drop = gap / max(0.75 - v.z, 0.12);
            ds = min(ds, max(0.72 * drop, 0.012 + 0.0014 * gone));
            const float3 half = at + 0.5 * ds * v;  // half a step, the turn, the other half
            const float3 bent = pull(half, v, w) * ds;
            v = normalize(v + bent);
            turned += length(bent);
            if (!mirrored) {
                at1 += 0.5 * ds * v1;
                at2 += 0.5 * ds * v2;
                v1 = normalize(v1 + pull(at1, v1, w) * ds);
                v2 = normalize(v2 + pull(at2, v2, w) * ds);
                at1 += 0.5 * ds * v1;
                at2 += 0.5 * ds * v2;
            }
            const float3 to = half + 0.5 * ds * v;
            // the Earth
            {
                const float3 front = normalize(float3(HOME, 0.0)), side = float3(-front.y, front.x, 0.0);
                const float3 o = at - w.earth;
                const float3 a1 = float3(dot(o, side), dot(o, front), o.z) / w.size, v1 = float3(dot(v, side), dot(v, front), v.z) / w.size;
                const float vv = dot(v1, v1), av = dot(a1, v1), aa = dot(a1, a1);
                const float root = av * av - vv * (aa - 1.0);
                const float at0 = (-av - sqrt(max(root, 0.0))) / vv;
                if (root > 0.0 && at0 > 0.0 && at0 < ds) {
                    const float3 n = a1 + v1 * at0, m = normalize(n / w.size);
                    const float3 toward = normalize(n.x * side + n.y * front + float3(0.0, 0.0, n.z));
                    return got + through * ground(toward, m.x * side + m.y * front + float3(0.0, 0.0, m.z), v, w, p.face, p.around);
                }
                const float s1 = -av / vv;
                if (s1 > 0.0 && s1 <= ds) {  // the air round it
                    const float3 n = a1 + v1 * s1;
                    const float high = length(n) - 1.0;
                    const float day = smoothstep(-0.25, 0.6, dot(n, normalize(float3(-0.86, 0.02, 0.46))));
                    got += through * exp(-max(high, 0.0) / 0.022) * float3(0.16, 0.42, 1.0) * 1.1 * day;
                }
            }
            // the discs
            if (w.own > 0.0) {
                const float ha = dot(a, w.n0), hb = dot(to - w.at0, w.n0);
                if (ha * hb < 0.0) {
                    const float4 g = disc(lerp(at, to, ha / (ha - hb)), v, w.at0, w.n0, RS.x, 2.15 * RS.x, w.rout.x, (2.2 + 1.6 * w.flash) * w.own, w.t, 0.0, p.grainy, p.tiled);
                    got += through * g.rgb;
                    through *= 1.0 - g.a * w.own;
                }
                const float hc = dot(b, w.n1), hd = dot(to - w.at1, w.n1);
                if (hc * hd < 0.0) {
                    const float4 g = disc(lerp(at, to, hc / (hc - hd)), v, w.at1, w.n1, RS.y, 2.15 * RS.y, w.rout.y, (2.2 + 1.6 * w.flash) * w.own, w.t, 1.0, p.grainy, p.tiled);
                    got += through * g.rgb;
                    through *= 1.0 - g.a * w.own;
                }
            }
            if (w.own < 1.0) {
                const float3 n = normalize(float3(0.05, -0.12, 1.0)), mid0 = float3(0.0, 0.0, LIFT);
                const float he = dot(at - mid0, n), hf = dot(to - mid0, n);
                if (he * hf < 0.0) {
                    const float wide = lerp(2.6, 5.2, saturate(w.after / 1.2));
                    const float4 g = disc(lerp(at, to, he / (he - hf)), v, mid0, n, rsAll, 2.0 * rsAll, wide, (1.0 - w.own) * (2.3 + 16.0 * w.flash), w.t, 2.0, p.grainy, p.tiled);
                    got += through * g.rgb;
                    through *= 1.0 - g.a * (1.0 - w.own);
                    if (w.after > 0.0 && w.after < 1.1) {  // a ring of gas driven off
                        const float3 o = lerp(at, to, he / (he - hf)) - mid0;
                        const float reach = 1.6 + 13.0 * w.after - 3.5 * w.after * w.after, thick = 0.14 + 1.5 * w.after;
                        const float x = (length(o) - reach) / thick;
                        const float streak = p.grainy.SampleLevel(p.tiled, float2(atan2(o.y, o.x) / PI, 0.05 * length(o) - 0.35 * w.after), 0.0).x;
                        const float mist = exp(x > 0.0 ? -4.0 * x * x : -0.5 * x * x) * exp(-w.after / 0.12) * smoothstep(0.0, 0.05, w.after);
                        got += through * mist * (0.05 + 3.2 * streak * streak * streak * streak) * 13.0 * lerp(float3(1.0, 0.28, 0.06), float3(1.0, 0.66, 0.36), exp(-w.after / 0.2));
                    }
                }
            }
            // the sheet
            const float under = to.z > 1.7 ? to.z - 1.0 : to.z - sheet(to.xy, w);
            if (under < 0.0 && dot(to.xy, to.xy) < 7200.0 && gone - since > 0.35) {
                float lo = 0.0, hi = 1.0, gl = gap, gh = under;
                float3 hit = to;
                for (int k = 0; k < 4; ++k) {
                    const float m = clamp(lo + (hi - lo) * gl / (gl - gh), lo + 0.05 * (hi - lo), hi - 0.05 * (hi - lo));
                    hit = lerp(at, to, m);
                    const float g = hit.z - sheet(hit.xy, w);
                    if (g > 0.0) { lo = m; gl = g; } else { hi = m; gh = g; }
                }
                const float run = gone + ds;
                const float z = sheet(hit.xy, w);
                const float e = 0.02 + 0.0008 * run;
                const float2 slope = float2(sheet(hit.xy + float2(e, 0.0), w) - z, sheet(hit.xy + float2(0.0, e), w) - z) / e;
                float3 n = normalize(float3(-slope, 1.0));
                const float facing = max(-dot(v, n), 0.03);
                const float r = length(hit.xy);
                // the lines
                float2 foot;
                if (mirrored) {
                    const float2 along = normalize(v.xy + 1e-5) * run * pix / facing;
                    foot = 4.0 * (abs(along) + run * pix);
                } else {
                    const float3 d1 = at1 + v1 * dot(hit - at1, n) / min(dot(v1, n), -0.03) - hit;
                    const float3 d2 = at2 + v2 * dot(hit - at2, n) / min(dot(v2, n), -0.03) - hit;
                    foot = 0.5 * (abs(d1.xy) + abs(d2.xy));
                }
                foot = clamp(1.5 * foot, 1e-4, 60.0);
                const float2 thick = clamp(3.7 * foot, 0.013, 0.030);  // where the holes enlarge the sheet its lines stay lines
                const float fine = max(lines(hit.x, thick.x, max(foot.x, 0.002)), lines(hit.y, thick.y, max(foot.y, 0.002)));
                const float wave = swell(hit.xy, w.t, r) * pow(1.0 + r / 7.0, 0.30);
                const float crest = smoothstep(0.0, 0.75, wave), hollow = smoothstep(0.0, 0.75, -wave);
                const float cover = 1.0 - smoothstep(22.0, 66.0, r);
                const float3 tint = lerp(lerp(float3(0.10, 0.26, 0.46), float3(0.30, 0.95, 1.10), crest), float3(0.20, 0.13, 0.62), hollow);
                const float near1 = exp(-run * run / 1500.0);
                float3 own = tint * fine * (0.55 + 5.5 * crest * crest * near1 + 0.5 * hollow) * (mirrored ? 0.6 : 1.0);
                own += float3(0.010, 0.050, 0.075) * crest * crest * near1 + float3(0.001, 0.0025, 0.006);
                // what the discs throw on it
                const float3 la = w.at0 - hit, lb = w.at1 - hit;
                const float3 lamp = float3(1.0, 0.52, 0.20) * w.own + float3(1.0, 0.80, 0.62) * (1.0 - w.own) * (1.0 + 7.0 * w.flash);
                const float lit = max(dot(n, la), 0.0) / pow(dot(la, la) + 0.5, 1.5) + max(dot(n, lb), 0.0) / pow(dot(lb, lb) + 0.5, 1.5);
                own += lamp * lit * (0.10 + 0.9 * fine);
                got += through * own * cover;
                if (cover < 1.0) got += through * (1.0 - cover) * sky(p, v, pix, mirrored, turned, beside(v, eye0, w));
                if (mirrored) return got;
                n = normalize(n + 0.012 * float3(haze, 0.0));
                // Seen head on, the last waves would show the hole as a smudge: only what glances off them stays.
                const float shine = lerp(0.035, 0.003, smoothstep(0.5, 1.7, w.after)) + 0.90 * pow(1.0 - saturate(-dot(v, n)), 5.0);
                through *= shine * cover;
                if (max(through.x, max(through.y, through.z)) < 0.002) return got;
                v = reflect(v, n);
                v.z = max(v.z, 0.01);
                v = normalize(v);
                at = hit + 0.05 * n;
                gone = run;
                gap = 0.05;
                mirrored = true;
                since = run;
                continue;
            }
            at = to;
            gone += ds;
            gap = abs(under);
            if (max(through.x, max(through.y, through.z)) < 0.002) return got;
        }
        return got + through * sky(p, v, pix, mirrored, turned, beside(v, eye0, w));
    }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        // The mean so far, and how far a ray fell from it: where three agree there is nothing to smooth.
        float4 was = 0.0;
        if (!pass.first) was = before.load(at.pixel);
        if (pass.index >= 9 && was.a < 0.006 + 0.03 * max(was.x, max(was.y, was.z))) return was;
        const float k = float(pass.index);
        const float2 off = pass.count == 1 ? 0.0 : frac(float2(0.5, 0.5) + k * float2(0.7548777, 0.5698403)) - 0.5;
        const float t = p.t + (frac(k * 0.6180340 + 0.5) - 0.5) * p.shutter;  // any first few of them spread over all of it
        const Eye e = eye(t);
        const float2 q = (at.position + 1.3 * off * at.step) / 4.0 * e.zoom;
        const float3 v = normalize(e.ahead + q.x * e.right + q.y * e.up);
        const float pix = at.step / 4.0 * e.zoom;
        const float3 c = squeeze(min(ray(p, e.at, v, normalize(v + 2.0 * pix * e.right), normalize(v + 2.0 * pix * e.up), pix, world(t), 2.0 * frac(0.25 + k * float2(0.5698403, 0.7548777)) - 1.0), 60.0));
        if (pass.first) return float4(c, 0.0);
        const float off0 = max(abs(c.x - was.x), max(abs(c.y - was.y), abs(c.z - was.z)));
        return float4(lerp(was.rgb, c, 1.0 / (k + 1.0)), max(was.a, off0));
    }
};

struct Streaks : IDataTexel {
    struct Params { float unused; };
    typealias Texel = float4;
    static float tiled(float2 u, float2 cells, uint salt) {
        const float2 g = u * cells;
        const int2 i = int2(floor(g)), n = int2(cells);
        const float2 f = smoothstep(0.0, 1.0, frac(g));
        float v[4];
        for (int k = 0; k < 4; ++k) v[k] = hash1(mix3(int3((i + int2(k & 1, k >> 1)) % n, int(salt))));
        return lerp(lerp(v[0], v[1], f.x), lerp(v[2], v[3], f.x), f.y);
    }
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 u = (float2(xy) + 0.5) / float2(extent);
        const float s = 0.34 * tiled(u, float2(3.0, 9.0), 1u) + 0.26 * tiled(u, float2(6.0, 25.0), 2u) + 0.20 * tiled(u, float2(11.0, 60.0), 3u)
                      + 0.12 * tiled(u, float2(19.0, 131.0), 4u) + 0.08 * tiled(u, float2(40.0, 256.0), 5u);
        return float4(saturate((s - 0.5) * 1.9 + 0.5), 0.0, 0.0, 1.0);
    }
};

// Light that spills from what is bright: the picture goes down to a small one by halves and up again.
struct Glow : IFramePasses, IPassSize {
    struct Params { Sampler smooth; [Range(1, 8)] int levels; float amount; [Color] float3 tint; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(p.levels, 1, 8) + 1; }
    static int level(Pass pass) { return min(pass.index + 1, pass.count - 1 - pass.index); }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> level(pass), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 1.0 / float2(before.extent);
        float3 mean = 0.0;
        if (2 * pass.index + 1 < pass.count) {
            for (int k = 0; k < 4; ++k) {
                float3 c = before.sample(p.smooth, at.uv + 0.75 * h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0)).rgb;
                if (pass.first) c = min(unsqueeze(c), 30.0);
                mean += 0.25 * c;
            }
            return float4(mean, 1.0);
        }
        for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i)
            mean += before.sample(p.smooth, at.uv + h * float2(i, j)).rgb * (i == 0 ? 0.5 : 0.25) * (j == 0 ? 0.5 : 0.25);
        if (!pass.last) return float4(mean, 1.0);
        return float4(squeeze(unsqueeze(frame.load(at.pixel).rgb) + p.amount * p.tint * mean), 1.0);
    }
};

struct Finish : IFrameFilter {
    struct Params { float t; };
    static float3 film(float3 c) {
        // Narkowicz's fit of the ACES curve
        return saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
    }
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float3 c = unsqueeze(frame.load(int2(0)).rgb);
        const float2 q = at.position / float2(7.1, 4.0);
        const float shade = 1.0 - 0.30 * smoothstep(0.5, 1.9, dot(q, q));
        const float grain = random(seed, 0, int3(at.pixel, int(p.t * 60.0 + 0.5))) + random(seed, 1, int3(at.pixel, int(p.t * 60.0 + 0.5))) - 1.0;
        const float3 out = encoded(film(c * 0.8 * shade));
        return float4(linear(saturate(out + 0.011 * grain)), 1.0);
    }
};
