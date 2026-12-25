import palladion.shader;

// What a port at sunrise is made of: painted steel boxes, machines, wet asphalt, water and the sky above them. All of
// them read one Air, so that whatever is far away goes over into the colour the sky has behind it.

static const float TURN = 6.2831853;

struct Air {
    float3 eye; float density;    // where it is seen from, and how much of a thing the air hides in one unit of way
    float3 zenith; float clouds;
    float3 horizon; float lamps;  // how far the lamps of the port are up: 1 in the dark, 0 by day
    float3 glow; float time;
    float3 sun; float disc;
};

Air airOf(float4 a[5]) {
    Air r;
    r.eye = a[0].xyz; r.density = a[0].w;
    r.zenith = a[1].xyz; r.clouds = a[1].w;
    r.horizon = a[2].xyz; r.lamps = a[2].w;
    r.glow = a[3].xyz; r.time = a[3].w;
    r.sun = a[4].xyz; r.disc = a[4].w;
    return r;
}

float grit(float2 p) {
    float3 q = frac(float3(p.x, p.y, p.x) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}

float bumps(float2 p) {
    const float2 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(grit(i), grit(i + float2(1, 0)), u.x), lerp(grit(i + float2(0, 1)), grit(i + 1.0), u.x), u.y);
}

float drift(float2 p) {
    float sum = 0.0, share = 0.5;
    for (int k = 0; k < 5; ++k) { sum += share * bumps(p); p = 2.03 * p + 17.3; share *= 0.5; }
    return sum / 0.97;
}

float3 skyOf(Air a, float3 d) {
    const float up = max(d.z, 0.0);
    const float along = 0.5 + 0.5 * dot(normalize(d.xy + 1e-5), normalize(a.sun.xy));
    const float close = max(dot(d, a.sun), 0.0);
    float3 c = lerp(a.horizon, a.zenith, 1.0 - exp(-4.2 * up));
    c += a.glow * (0.80 * exp(-13.0 * up) * pow(along, 9.0) + 0.38 * pow(close, 18.0) + 1.5 * pow(close, 160.0));
    return c;
}

// How much of a thing comes through the air before it, which is thick over the ground and thin above the cranes.
float throughAir(Air a, float3 at) {
    const float low = max(at.z, 0.0) / 22.0, high = max(a.eye.z, 0.0) / 22.0, rise = high - low;
    const float mean = abs(rise) < 0.01 ? exp(-low) : (exp(-low) - exp(-high)) / rise;
    return exp(-a.density * length(at - a.eye) * mean);
}

// A thing of its own colour and light, seen through the air before it.
Material seen(Air a, float3 at, float3 colour, float metal, float rough, float3 light) {
    const float3 way = at - a.eye;
    const float far = length(way);
    const float clear = throughAir(a, at);
    const float3 behind = skyOf(a, normalize(float3(way.xy / far, 0.03)));
    return metalRough(colour * clear, metal * clear, lerp(1.0, rough, clear)).emitting(light * clear + behind * (1.0 - clear));
}

// 1 inside, 0 outside: `d` is how far inside, `step` a pixel's width.
float cover(float d, float step) { return saturate(d / max(step, 1e-5) + 0.5); }
float stripe(float x, float half_width, float step) { return cover(half_width - abs(x), step) * saturate(2.0 * half_width / max(step, 1e-5)); }

// A container. uv.x is 8 * kind + the place along the face, uv.y 4 * face + the height on it, both in units.
// kind = colour + 12 * drawing + 48 * shade; the hero's kinds begin at 192.
struct Crate : ISurfaceMaterial {
    struct Params {
        float4 air[5];
        float4 paint[13];
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float LONG = 4.88, WIDE = 0.975, HIGH = 1.036;
        const Air air = airOf(p.air);
        const int kind = clamp(int(floor(at.uv.x / 8.0)), 0, 255), face = clamp(int(floor(at.uv.y / 4.0)), 0, 3);
        const float2 q = float2(at.uv.x - 8.0 * kind, at.uv.y - 4.0 * face);
        const bool hero = kind >= 192;
        const int hue = hero ? 12 : kind % 12, drawing = hero ? 4 : (kind / 12) % 4;
        const float shade = hero ? 1.0 : 0.80 + 0.13 * float(kind / 48);
        const float2 size = face == 0 ? float2(LONG, HIGH) : face == 3 ? float2(LONG, WIDE) : float2(WIDE, HIGH);
        const float step = max(length(at.uvX), length(at.uvY));

        float3 colour = p.paint[hue].rgb * shade;
        // the frame, and the pressed steel inside it
        const float2 edge = min(q, size - q);
        const float inside = cover(min(edge.x - 0.085, edge.y - 0.075), step);
        const float period = face == 3 ? 0.21 : face == 1 ? 0.25 : 0.117;
        const float run = (face == 1 ? q.y : q.x) / period;
        const float held = resolved(period, 2.2 * step);       // its folds go over into their mean before they beat with the pixels
        const float sharp = held * inside;
        const float wave = 1.7 * sin(TURN * run), slope = abs(wave) < 1.0 ? cos(TURN * run) : 0.0;
        const float deep = saturate(0.5 - 0.5 * wave);
        float lean = -(face == 3 ? 0.30 : face == 1 ? 0.12 : 0.95) * slope * sharp;
        float dark = lerp(1.0, lerp(0.86, 1.0 - 0.34 * deep, held), inside * (face == 3 ? 0.45 : face == 1 ? 0.3 : 1.0));

        // what is painted on the long sides
        float white = 0.0;
        if (face == 0) {
            const float2 c = q - 0.5 * size;
            if (drawing == 1) white = cover(0.27 - abs(c.y), step) * (stripe(c.x + 0.5, 0.13, step) + stripe(c.x, 0.13, step) + stripe(c.x - 0.5, 0.13, step));
            if (drawing == 2) white = cover(0.29 - length(c + float2(1.3, 0.0)), step) - cover(0.16 - length(c + float2(1.3, 0.0)), step) + cover(0.075 - abs(c.y), step) * cover(0.85 - abs(c.x - 0.25), step);
            if (drawing == 3) white = stripe(c.y - 0.14, 0.055, step) + stripe(c.y + 0.03, 0.055, step);
            if (hero) {
                const float s = c.x - 0.62 * c.y;
                white = cover(0.52 - abs(s + 0.55), step) + stripe(s - 0.32, 0.12, step) + stripe(s - 0.78, 0.05, step);
            }
            // its number, as small print too far away to read
            const float2 n = (q - float2(LONG - 1.05, HIGH - 0.27)) / 0.055;
            if (all(n > 0.0) && n.x < 14.0 && n.y < 2.6) white = max(white, resolved(0.055, step) * (grit(floor(n * float2(1.0, 1.3)) + float(kind)) > 0.42 ? 0.9 : 0.0) * (frac(n.x) < 0.72 && frac(n.y * 1.3) < 0.74 ? 1.0 : 0.0));
        }
        colour = lerp(colour, hero ? float3(0.86, 0.84, 0.78) : float3(0.62, 0.61, 0.57), saturate(white) * (hero ? 0.96 : 0.85));

        // the doors: a gap, four rods and their handles
        float steel = 0.0;
        if (face == 1) {
            const float x = abs(q.x - 0.5 * WIDE);
            dark *= 1.0 - 0.75 * stripe(x, 0.009, step);
            steel = max(stripe(x - 0.10, 0.014, step), stripe(x - 0.32, 0.014, step)) * cover(edge.y - 0.05, step);
            steel = max(steel, stripe(q.y - 0.42, 0.013, step) * cover(0.115 - abs(x - 0.21), step));
        }
        colour = lerp(colour, hero ? float3(0.55, 0.52, 0.46) : colour * 0.45 + 0.17, steel);
        // the eight corners that every machine takes hold of
        const float corner = cover(0.115 - edge.x, step) * cover(0.082 - edge.y, step);
        const float hole = cover(0.032 - length((edge - float2(0.062, 0.041)) * float2(0.62, 1.0)), step);
        colour = lerp(colour, hero ? float3(0.10, 0.09, 0.08) : colour * 0.5 + 0.03, corner * 0.9);
        dark *= 1.0 - 0.85 * hole * corner;

        // weather: streaks that run down, dust at the foot
        const float own = float(kind) * 3.7;
        const float streak = face == 3 ? drift(q * float2(1.6, 2.6) + own) : drift(float2(q.x * 7.0 + own, q.y * 0.9));
        const float wear = hero ? 0.18 : 0.62;
        colour *= 1.0 - wear * 0.55 * smoothstep(0.45, 0.85, streak);
        colour = lerp(colour, float3(0.17, 0.12, 0.09), wear * 0.35 * (face == 3 ? smoothstep(0.55, 0.8, streak) : saturate(1.0 - q.y / 0.35) * streak));

        Material m = seen(air, at.position, colour * dark, 0.0, hero ? 0.34 : 0.46, hero ? 0.11 * colour * dark * (air.horizon + 0.2) : float3(0.0));
        return m.withNormal(at.tangentNormal(normalize(face == 1 ? float3(0.0, lean, 1.0) : float3(lean, 0.0, 1.0))));
    }
};

// Machines, ships and buildings. uv.x says which paint: its colour and roughness, and in `more` its metal, how strongly
// it shines, and by what rule: 1 by night, 2 always, 3 as lit windows, 4 as the spreader's signal, 5 blinking.
struct Kit : ISurfaceMaterial {
    struct Params {
        float4 air[5];
        float4 paint[25];
        float4 more[25];
        float3 signal;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const Air air = airOf(p.air);
        const int k = clamp(int(floor(at.uv.x)), 0, 24);
        const float4 more = p.more[k];
        const int rule = int(more.z + 0.5);
        float3 colour = p.paint[k].rgb, light = float3(0.0);
        const float step = max(length(at.positionX), length(at.positionY));
        if (rule == 0) {
            const float2 w = abs(at.normal.z) > 0.6 ? at.own.xy : float2(at.own.x + at.own.y, at.own.z * 0.35);
            colour *= 1.0 - (k == 0 ? 0.09 : 0.20) * smoothstep(0.42, 0.8, drift(w * 2.3 + 3.0 * float(k)));
        }
        if (rule == 1) light = colour * more.y * air.lamps;
        if (rule == 2) light = colour * more.y;
        if (rule == 3) {
            const float2 w = float2((at.own.x + at.own.y) / 0.62, at.own.z / 0.62);
            const float lit = grit(floor(w * float2(1.0, 0.7)) + float(k)) > 0.38 ? 1.0 : 0.12;
            const float pane = cover(0.36 - abs(frac(w.x) - 0.5), step / 0.62);
            light = colour * more.y * lit * pane * (0.15 + 0.85 * air.lamps);
            colour = float3(0.02, 0.03, 0.04);
        }
        if (rule == 4) light = p.signal * more.y;
        if (rule == 5) light = colour * more.y * smoothstep(0.6, 0.95, sin(TURN * (air.time / 1.6)));
        return seen(air, at.position, colour, more.x, p.paint[k].a, light);
    }
};

// The land: the quay's slabs, lanes with their marks, wheel tracks, rain that has not dried, ballast, grass.
struct Land : ISurfaceMaterial {
    struct Params {
        float4 air[5];
        float cross;    // where the lane from the quay to the yard lies
        float4 masts[8];
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const Air air = airOf(p.air);
        const float2 q = at.position.xy;
        const float stepx = max(abs(at.positionX.x), abs(at.positionY.x)), stepy = max(abs(at.positionX.y), abs(at.positionY.y)), step = max(stepx, stepy);
        const float rough = drift(q * 0.35), fine = lerp(0.5, bumps(q * 9.0), resolved(0.11, step));
        float3 colour = lerp(float3(0.050, 0.055, 0.066), float3(0.088, 0.092, 0.100), rough) * (0.86 + 0.28 * fine);
        float shine = 0.72;

        const float quay = cover(16.2 - q.y, stepy);
        colour = lerp(colour, float3(0.150, 0.150, 0.150) * (0.72 + 0.5 * rough) * (0.93 + 0.14 * fine), quay);
        const float2 slab = abs(frac(q / float2(5.7, 2.7)) - 0.5) * float2(5.7, 2.7);
        const float joint = max(cover(slab.x - 2.83, stepx) * saturate(0.04 / max(stepx, 1e-4)), cover(slab.y - 1.33, stepy) * saturate(0.04 / max(stepy, 1e-4)));
        colour *= 1.0 - 0.45 * joint * quay;

        // the dark tracks of wheels along the lanes, and the lanes' marks
        const float lane = (q.y - 4.6) / 1.7, in_lane = abs(frac(lane) - 0.5) * 1.7;
        const float lanes = cover(q.y - 3.75, stepy) * cover(12.25 - q.y, stepy);
        const float path = abs(q.x - p.cross);
        const float2 dash = float2(frac(q.x / 2.4), frac(q.y / 2.4));
        colour *= 1.0 - 0.30 * lanes * smoothstep(0.35, 0.0, abs(in_lane - 0.42)) * (0.6 + 0.7 * drift(q * float2(0.12, 1.7)));
        const float crossing = cover(q.y - 12.4, stepy) * cover(60.0 - q.y, stepy);
        colour *= 1.0 - 0.28 * crossing * smoothstep(0.45, 0.0, abs(path - 0.45)) * (0.6 + 0.7 * drift(q * float2(1.7, 0.12)));
        colour *= 1.0 - 0.28 * smoothstep(0.45, 0.0, abs(abs(q.y - 31.0) - 0.45)) * (0.6 + 0.7 * drift(q * float2(0.12, 1.7)));
        float mark = 0.0;
        mark = max(mark, lanes * stripe((frac(lane) - 0.5) * 1.7 + (frac(lane) < 0.5 ? 0.85 : -0.85), 0.045, stepy) * (dash.x < 0.55 ? 1.0 : 0.0));
        mark = max(mark, max(stripe(q.y - 3.1, 0.06, stepy), stripe(q.y - 12.75, 0.06, stepy) * cover(path - 2.6, stepx)));
        mark = max(mark, crossing * max(stripe(path - 2.6, 0.06, stepx), stripe(path, 0.045, stepx) * (dash.y < 0.5 ? 1.0 : 0.0)) * cover(41.0 - q.y, stepy) * (abs(q.y - 31.0) < 1.8 ? 0.0 : 1.0));
        mark = max(mark, max(stripe(q.y - 32.4, 0.05, stepy), stripe(q.y - 28.0, 0.05, stepy)) * cover(path - 2.6, stepx));
        // hatching along the edge of the quay, where nobody stands
        const float edge = cover(1.05 - q.y, stepy) * cover(q.y - 0.42, stepy);
        const float hatch = lerp(0.5, cover(0.25 - abs(frac((q.x + q.y) / 0.9) - 0.5), stepx / 0.9), resolved(0.9, step));
        colour = lerp(colour, lerp(colour, float3(0.62, 0.60, 0.55), hatch), edge * 0.8);
        colour = lerp(colour, float3(0.58, 0.58, 0.55), mark * (0.55 + 0.4 * rough));

        // the rails lie in ballast, on sleepers
        const float track = min(abs(q.y - 42.6), min(abs(q.y - 46.0), abs(q.y - 49.4)));
        const float ballast = cover(1.35 - track + 0.25 * (rough - 0.5), stepy);
        const float sleeper = cover(0.075 - abs(frac(q.x / 0.32) - 0.5) * 0.32, stepx) * cover(0.62 - track, stepy);
        const float3 stones = float3(0.135, 0.118, 0.105) * (0.55 + 0.9 * lerp(0.5, bumps(q * 14.0), resolved(0.07, step)));
        colour = lerp(colour, lerp(stones, float3(0.21, 0.20, 0.19), lerp(0.4 * cover(0.62 - track, stepy), sleeper, resolved(0.32, step))), ballast);
        const float green = cover(q.y - 60.0 - 1.5 * (rough - 0.5), stepy);
        colour = lerp(colour, lerp(float3(0.045, 0.075, 0.030), float3(0.11, 0.13, 0.05), rough) * (0.7 + 0.6 * fine), green);

        // puddles, where the ground lies a little lower
        const float wet = smoothstep(0.585, 0.64, drift(q * float2(0.13, 0.21) + 5.0)) * (1.0 - ballast) * (1.0 - green) * cover(40.8 - q.y, stepy);
        colour *= 1.0 - 0.5 * wet;
        shine = lerp(shine, 0.16, wet);
        float3 light = float3(0.0);
        // the pools of the masts' lamps
        for (int k = 0; k < 8; ++k) {
            const float2 r = (q - p.masts[k].xy) / 9.0;
            light += colour * p.masts[k].w * float3(1.0, 0.72, 0.42) * air.lamps / pow(1.0 + dot(r, r), 2.0);
        }
        return seen(air, at.position, colour, 0.0, shine, light);
    }
};

struct Water : ISurfaceMaterial {
    struct Params {
        float4 air[5];
        [Color] float3 deep;
        float4 hull;   // the ship's side, seen again in the water: from x to x, from y to y
    };
    static const uint reads = 0;
    // The slope of the ripples a pixel can hold, and in z how much the finer ones scatter.
    static float3 swell(float2 q, float t, float step) {
        float3 slope = float3(0.0, 0.0, 0.0004);
        float length = 5.2, steep = 0.050 * (0.45 + 1.1 * drift(q * 0.021 + 0.01 * t));
        float2 way = float2(0.86, 0.5);
        for (int k = 0; k < 10; ++k) {
            const float turn = dot(q, way) / length + t * 0.36 / sqrt(length) + 1.7 * float(k) + 1.5 * bumps(q / (1.9 * length) + 3.1 * float(k));
            const float held = resolved(length, step);
            slope += float3(way * cos(TURN * turn) * steep * held, 0.5 * steep * steep * (1.0 - held * held));
            way = float2(way.x * -0.37 - way.y * 0.93, way.x * 0.93 + way.y * -0.37);
            length *= 0.68; steep *= 0.93;
        }
        return slope;
    }
    static Material eval(Params p, MaterialPoint at) {
        const Air air = airOf(p.air);
        const float2 q = at.position.xy;
        const float step = max(length(at.positionX), length(at.positionY));
        const float3 s = swell(q, air.time, step);
        const float3 n = normalize(float3(-s.xy, 1.0));
        const float3 way = normalize(at.position - air.eye);
        float3 back = reflect(way, n);
        back.z = abs(back.z) + 0.01 + 0.5 * sqrt(s.z);
        back = normalize(back);
        const float facing = saturate(-dot(way, n));
        const float share = 0.02 + 0.98 * pow(1.0 - facing, 5.0) / (1.0 + 12.0 * sqrt(s.z));
        float3 sky = skyOf(air, back);
        // the sun's path: how much of the water leans just so that it throws the sun at the lens
        const float3 half = normalize(air.sun - way);
        const float2 need = -half.xy / max(half.z, 0.05) - s.xy;
        const float scatter = s.z + 0.0012;
        const float3 glitter = air.disc * float3(1.0, 0.62, 0.30) * exp(-dot(need, need) / (2.0 * scatter)) * 0.0030 / scatter;
        // the ship's side stands on its own reflection
        const float3 inv = 1.0 / select(abs(back) > 1e-4, back, float3(1e-4));
        const float3 a = (float3(p.hull.x, p.hull.z, -2.0) - at.position) * inv, b = (float3(p.hull.y, p.hull.w, 10.0) - at.position) * inv;
        const float3 lo = min(a, b), hi = max(a, b);
        const float enter = max(lo.x, max(lo.y, lo.z)), leave = min(hi.x, min(hi.y, hi.z));
        if (leave > max(enter, 0.0)) {
            const float z = at.position.z + back.z * enter;
            sky = lerp(sky, z < 5.0 ? float3(0.02, 0.035, 0.06) + 0.16 * air.horizon : 0.30 * air.horizon + float3(0.05, 0.02, 0.01), 0.9);
        }
        const float3 body = p.deep * (0.35 * air.horizon + 0.5 * air.zenith + 0.05 * air.disc);
        const float clear = throughAir(air, at.position);
        const float3 behind = skyOf(air, normalize(float3(way.xy, 0.03)));
        return metalRough(p.deep * 0.10 * clear, 0.0, 1.0).emitting(lerp(behind, lerp(body, sky, share) + glitter, clear));
    }
};

struct Sky : ISurfaceMaterial {
    struct Params { float4 air[5]; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const Air air = airOf(p.air);
        const float3 d = normalize(at.position - air.eye);
        float3 c = skyOf(air, d);
        const float close = dot(d, air.sun);
        // long thin clouds, lit from below while the sun is low
        const float2 q = d.xy / (max(d.z, 0.0) + 0.10);
        const float2 along = float2(0.94 * q.x - 0.34 * q.y, 0.34 * q.x + 0.94 * q.y);
        const float thick = drift(along * float2(0.55, 1.9) + float2(0.012 * air.time, 0.0));
        const float cloud = smoothstep(0.47, 0.78, thick) * smoothstep(0.015, 0.12, d.z) * air.clouds;
        const float lit = 0.35 + 0.65 * pow(0.5 + 0.5 * close, 3.0);
        c = lerp(c, air.horizon * 0.55 + air.glow * 0.42 * lit, 0.72 * cloud);
        // the sun itself
        const float off = acos(clamp(close, -1.0, 1.0));
        c += air.disc * float3(1.0, 0.80, 0.52) * (4.0 * smoothstep(0.021, 0.018, off) + 0.10 * exp(-off * 20.0)) * (1.0 - 0.35 * cloud);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(c);
    }
};

// The way the box has come: a thread of light, brighter where it was drawn last.
struct Thread : ISurfaceMaterial {
    struct Params {
        [Color] float3 colour;
        float strength;
        float head;     // how far it is drawn, 0 to 1
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float way = at.uv.x * p.head;
        const float bead = 0.8 * smoothstep(p.head - 0.05, p.head, way) * (p.head < 0.999 ? 1.0 : 0.0);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(p.colour * p.strength * (1.0 + 2.2 * bead));
    }
};

// Light spills a little from what is brightest, as in a lens.
struct Bloom : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;
        float amount;
        float over;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 9) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb = max(c.rgb - p.over, 0.0) / (1.0 - p.over);
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb * (1.0 - 0.6 * own.rgb), own.a);
    }
};

struct Grade : IFrameEffect {
    struct Params {
        float corners;  // how much darker they are
        float bite;
        float dye;
        float shut;     // black over the picture, at its first and last moments
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float corner = smoothstep(4.0, 9.5, length(at.position * float2(0.86, 1.1)));
        float3 c = encoded(saturate(colour.rgb));
        c = lerp(c, c * c * (3.0 - 2.0 * c), p.bite);                          // deeper shade, clearer light
        const float grey = dot(c, float3(0.30, 0.59, 0.11));
        c = max(lerp(float3(grey), c, p.dye), 0.0);
        c *= lerp(float3(0.955, 0.99, 1.06), float3(1.035, 1.0, 0.95), smoothstep(0.15, 0.75, grey));   // the shade cooler than the light
        c = linear(saturate(c)) * (1.0 - p.corners * corner);
        return float4(c * (1.0 - p.shut), colour.a);
    }
};
