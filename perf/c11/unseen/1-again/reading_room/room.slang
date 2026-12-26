import palladion.shader;

// ------------------------------------------------------------------ noise
float hash1(float3 p) {
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}
float noise3(float3 x) {
    const float3 i = floor(x), f = frac(x);
    const float3 u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(lerp(hash1(i), hash1(i + float3(1, 0, 0)), u.x), lerp(hash1(i + float3(0, 1, 0)), hash1(i + float3(1, 1, 0)), u.x), u.y),
                lerp(lerp(hash1(i + float3(0, 0, 1)), hash1(i + float3(1, 0, 1)), u.x), lerp(hash1(i + float3(0, 1, 1)), hash1(i + float3(1, 1, 1)), u.x), u.y), u.z);
}
float fbm(float3 x) {
    float sum = 0.0, share = 0.5;
    for (int k = 0; k < 5; ++k) { sum += share * noise3(x); x = 2.03 * x + 17.1; share *= 0.5; }
    return sum;
}

// ------------------------------------------------------------------ wood: long grain along `along`, polished
struct Wood : ISurfaceMaterial {
    struct Params {
        [Color] float3 dark, light;
        float3 along;
        [Range(0.05, 1)] float gloss;
        float fine;
        float board;     // how wide the boards are, across x; 0 for one piece
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float wide = max(p.board, 0.01);
        const float which = p.board > 0.0 ? floor(at.position.x / wide + 0.5) : 0.0;
        const float inside = p.board > 0.0 ? abs(at.position.x - which * wide) / wide : 0.0;
        const float3 q = (at.position + float3(0.0, 5.3 * which, 3.1 * which)) * (1.0 - 0.93 * p.along) * p.fine;
        const float px = max(length(at.positionX), length(at.positionY)) * p.fine;
        const float broad = fbm(q * 5.0);
        const float ring = 0.5 + 0.5 * sin(26.0 * broad + 9.0 * q.x + 7.0 * q.z);
        const float pore = lerp(0.5, noise3(q * float3(150, 150, 150)), resolved(0.012, px));
        const float fibre = lerp(0.35, smoothstep(0.30, 0.85, noise3(at.position * (1.0 - 0.975 * p.along) * 620.0 + 40.0 * which)), resolved(0.0035, px));
        float tone = saturate(0.13 + 0.55 * broad + 0.24 * ring * resolved(0.05, px) + 0.20 * (pore - 0.5) + 0.14 * (fibre - 0.35) + 0.14 * (hash1(float3(which, 7.0, 1.0)) - 0.5) * (p.board > 0.0 ? 1.0 : 0.0));
        const float seam = p.board > 0.0 ? smoothstep(0.5 - 0.0009 / wide - px / wide, 0.5, inside) * resolved(0.02, px) : 0.0;
        const float3 colour = lerp(p.dark, p.light, tone) * (1.0 - 0.55 * seam);
        return metalRough(colour, 0.0, saturate(p.gloss + 0.12 * (broad - 0.5) + 0.12 * (fibre - 0.35)));
    }
};

// ------------------------------------------------------------------ the floor: chevron parquet
struct Parquet : ISurfaceMaterial {
    struct Params {
        [Color] float3 dark, light;
        float column, plank;
        [Range(0.05, 1)] float gloss;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 xy = at.position.xy;
        const float px = max(length(at.positionX.xy), length(at.positionY.xy));
        const float col = floor(xy.x / p.column);
        const float inside = xy.x - col * p.column;
        const float way = (int(col) & 1) != 0 ? 1.0 : -1.0;
        const float run = xy.y + way * inside;
        const float row = floor(run / p.plank);
        const float own = hash1(float3(col + 40.0, row + 90.0, 3.0));
        const float2 dir = normalize(float2(1.0, -way));
        const float2 across = float2(-dir.y, dir.x);
        const float grain = fbm(float3(dot(xy, dir) * 2.0, dot(xy, across) * 34.0, own * 40.0));
        const float tone = saturate(0.55 * own + 0.5 * lerp(0.48, grain, resolved(0.06, px)));
        const float e1 = min(inside, p.column - inside), e2 = min(run - row * p.plank, (row + 1.0) * p.plank - run) * 0.707;
        const float seam = 1.0 - smoothstep(0.0012, 0.0012 + 0.003 + px, min(e1, e2));
        const float3 wood = lerp(p.dark, p.light, tone) * (1.0 - 0.75 * seam * resolved(0.05, px));
        return metalRough(wood, 0.0, saturate(p.gloss + 0.14 * (own - 0.5) + 0.35 * seam * resolved(0.05, px)));
    }
};

// ------------------------------------------------------------------ green cased glass, lit from inside
struct Shade : ISurfaceMaterial {
    struct Params {
        [Color] float3 glass, glowing;
        float glow;
        float rim, height;
        float middle;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float up = saturate((at.position.z - p.rim) / p.height);
        const float near = exp(-at.position.x * at.position.x / 0.0075);
        const float lip = 1.0 - smoothstep(0.0, 0.07, up);
        const float3 hue = lerp(p.glowing, p.glowing + float3(0.42, 0.40, 0.10), 0.55 * near * (1.0 - up));
        const float3 light = hue * p.glow * ((0.22 + 0.95 * near) * lerp(1.35, 0.16, pow(up, 0.8)) + 0.9 * lip);
        return metalRough(p.glass, 0.0, 0.12).emitting(light);
    }
};

// ------------------------------------------------------------------ what shines by itself: a bulb, the opal inside of a shade
struct Glowing : ISurfaceMaterial {
    struct Params { [Color] float3 body, light; float glow; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.body, 0.0, 0.5).emitting(p.light * p.glow); }
};

// ------------------------------------------------------------------ the edges of pages
struct Leaves : ISurfaceMaterial {
    struct Params { [Color] float3 paper, gap; float sheet; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.positionX), length(at.positionY));
        const float z = at.position.z / p.sheet + 0.9 * noise3(at.position * 60.0);
        const float line = lerp(0.35, noise3(float3(z, 1.5, 2.5)) * 0.9, resolved(p.sheet * 2.0, px));
        return metalRough(lerp(p.paper, p.gap, line), 0.0, 0.85);
    }
};

// ------------------------------------------------------------------ painted plaster
struct Plaster : ISurfaceMaterial {
    struct Params { [Color] float3 paint, worn; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float a = fbm(at.position * 0.7), b = fbm(at.position * 3.1);
        return metalRough(lerp(p.paint, p.worn, saturate(1.6 * a * b)), 0.0, 0.7);
    }
};

// ------------------------------------------------------------------ the moon's face, in its own square from -1 to 1
float mare(float2 p, float2 c, float2 r, float wobble) {
    const float2 d = (p - c) / r;
    return 1.0 - smoothstep(0.55, 1.15, length(d) + 0.45 * (fbm(float3(p * 5.0, wobble)) - 0.5));
}
float moonFace(float2 p) {
    float dark = 0.0;
    dark = max(dark, mare(p, float2(-0.30, 0.45), float2(0.34, 0.27), 1.0));
    dark = max(dark, mare(p, float2(0.22, 0.40), float2(0.21, 0.18), 2.0));
    dark = max(dark, mare(p, float2(0.38, 0.13), float2(0.25, 0.19), 3.0));
    dark = max(dark, mare(p, float2(0.68, 0.24), float2(0.11, 0.14), 4.0));
    dark = max(dark, mare(p, float2(-0.55, 0.05), float2(0.30, 0.42), 5.0));
    dark = max(dark, mare(p, float2(-0.28, -0.32), float2(0.22, 0.17), 6.0));
    dark = max(dark, mare(p, float2(0.55, -0.10), float2(0.14, 0.18), 7.0));
    float v = lerp(1.0, 0.52, dark) * (0.86 + 0.28 * fbm(float3(p * 7.0, 9.0)));
    const float2 t = p - float2(-0.10, -0.68);   // the bright crater in the south, and its rays
    const float a = atan2(t.y, t.x), r = length(t);
    v += 0.30 * exp(-r * 2.2) * pow(noise3(float3(a * 5.0, 3.0, 0.5)), 3.0) + 0.35 * exp(-r * r * 500.0);
    return v;
}

struct Sky : ISurfaceMaterial {
    struct Params {
        [Color] float3 zenith, horizon, moonlight;
        float3 moon;       // the way to it
        float size;        // its radius, as a share of the distance
        float bright;
        float drift;
        float2 gone;       // how far the stars have turned
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 way = normalize(at.position - float3(0.0, 0.0, 1.5));
        const float high = saturate(way.z * 2.4);
        float3 light = lerp(p.horizon, p.zenith, pow(high, 0.6));
        const float3 m = normalize(p.moon);
        const float3 side = normalize(cross(m, float3(0, 0, 1))), top = cross(side, m);
        const float2 d = float2(dot(way, side), dot(way, top)) / p.size;
        const float r = length(d);
        const float px = max(max(length(at.positionX), length(at.positionY)) / max(length(at.position), 1.0) / p.size, 1e-4);
        // stars
        const float2 cell = (float2(atan2(way.x, way.y), way.z) - p.gone) * 95.0;
        const float2 c = floor(cell);
        const float2 spot = frac(cell) - 0.2 - 0.6 * float2(hash1(float3(c, 1.0)), hash1(float3(c, 2.0)));
        const float mag = pow(hash1(float3(c, 5.0)), 7.0);
        const float star = mag * exp(-dot(spot, spot) * 260.0) * smoothstep(1.2, 3.5, r) * smoothstep(0.02, 0.14, way.z);
        // thin cloud, brighter round the moon
        const float2 q = float2(way.x / (way.z + 0.22), 1.0 / (way.z + 0.22)) * 1.5;
        const float cloud = smoothstep(0.42, 0.78, fbm(float3(q.x * 0.9 + p.drift, q.y * 1.7, 0.6 * p.drift)));
        const float halo = 0.55 * exp(-max(r - 1.0, 0.0) * 1.1) + 0.30 * exp(-max(r - 1.0, 0.0) * 0.28);
        light += star * float3(0.8, 0.9, 1.0) * 1.6 * (1.0 - cloud);
        light += p.moonlight * p.bright * halo * (0.10 + 0.55 * cloud);
        const float disc = 1.0 - smoothstep(1.0 - px, 1.0 + px, r);
        light = lerp(light, p.moonlight * p.bright * 2.6 * moonFace(d) * lerp(1.0, 0.55, cloud), disc);
        return metalRough(float3(0.0), 0.0, 1.0).emitting(light);
    }
};

// ------------------------------------------------------------------ the air of the room: moonbeams through the great window, and a glow about each lamp
struct Air : IFrameEffect {
    struct Params {
        float3 eye, right, up, ahead;
        float open;                       // the tangent of half the angle of view
        float3 moon;
        [Color] float3 moonlight, lamplight;
        float beams, halos;
        float3 first, second;             // how bright each lamp is
        float start, step, level;         // where the lamps stand
        float wall, wide, sill, spring;   // the window
        float drift;
    };
    static float bar(float x, float at, float half_width, float soft) { return smoothstep(half_width - soft, half_width + soft, abs(x - at)); }
    static float window(Params p, float2 q, float soft) {
        const float body = smoothstep(-soft, soft, p.wide - abs(q.x)) * smoothstep(-soft, soft, q.y - p.sill);
        const float2 c = float2(q.x, q.y - p.spring);
        const float arch = c.y > 0.0 ? smoothstep(-soft, soft, p.wide - length(c)) : body;
        const float bars = lerp(0.40, 1.0, bar(abs(q.x), p.wide / 3.0, 0.20, 0.08 + 1.5 * soft));
        return arch * bars;
    }
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 s = at.position / 4.0 * p.open;
        const float3 way = normalize(p.ahead + s.x * p.right + s.y * p.up);
        // where the ray leaves the room
        float far = 60.0;
        if (way.y > 1e-4) far = min(far, (p.wall - p.eye.y) / way.y);
        if (abs(way.x) > 1e-4) far = min(far, ((way.x > 0.0 ? 4.6 : -4.6) - p.eye.x) / way.x);
        if (way.z < -1e-4) {
            const float table = (0.76 - p.eye.z) / way.z;
            const float3 hit = p.eye + way * table;
            if (table > 0.0 && abs(hit.x) < 0.85 && hit.y > 0.0 && hit.y < 14.6) far = min(far, table);
            far = min(far, -p.eye.z / way.z);
        }
        far = max(far, 0.0);
        // light of the moon, step by step
        const int count = 44;
        const float jitter = random(seed, 0, int3(at.pixel, 0));
        const float pace = far / float(count);
        const float toward = dot(way, normalize(p.moon));
        const float phase = 0.35 + 1.1 * pow(saturate(0.5 + 0.5 * toward), 6.0);
        float beam = 0.0;
        for (int i = 0; i < count; ++i) {
            const float3 q = p.eye + way * ((float(i) + jitter) * pace);
            const float go = (p.wall - q.y) / max(p.moon.y, 0.05);
            const float3 w = q + p.moon * go;
            const float smoke = 0.72 + 0.56 * sin(1.3 * q.x + 0.9 * q.z + p.drift) * sin(0.8 * q.y - 1.1 * q.z + 0.6 * p.drift);
            beam += window(p, w.xz, 0.02 + 0.007 * go) * smoke;
        }
        float3 light = p.moonlight * (p.beams * phase * beam * pace);
        // light of each lamp, in closed form along the ray
        const float on[6] = { p.first.x, p.first.y, p.first.z, p.second.x, p.second.y, p.second.z };
        float glow = 0.0;
        for (int k = 0; k < 6; ++k) {
            const float3 lamp = float3(0.0, p.start + p.step * float(k), p.level);
            const float near = dot(lamp - p.eye, way);
            const float3 off = lamp - p.eye - way * near;
            const float h = max(length(off), 0.10);
            const float below = smoothstep(-0.10, 0.28, off.z + 0.05);   // the shade keeps the light down
            glow += on[k] * (atan((far - near) / h) + atan(near / h)) / h * lerp(0.35, 1.0, below);
        }
        light += p.lamplight * (p.halos * glow);
        return float4(colour.rgb + light, colour.a);
    }
};

// ------------------------------------------------------------------ light that spills in the lens, and the print's own tone
struct Spill : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 4.0)] float radius; float amount; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) mean += 0.25 * before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb * (1.0 - 0.5 * p.amount) + p.amount * mean.rgb, own.a);
    }
};
struct Print : IFrameEffect {
    struct Params { float edge, grain, moment, show; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 q = at.position / float2(7.11, 4.0);
        float3 c = encoded(colour.rgb);
        c *= 1.0 - p.edge * smoothstep(0.35, 1.5, dot(q, q));
        const float n = random(seed, 0, int3(int2(floor(at.position / 0.0075)), int(p.moment))) - 0.5;
        c += p.grain * n * (0.35 + 0.65 * sqrt(saturate(dot(c, float3(0.33)))));
        return float4(linear(saturate(c)) * p.show, colour.a);
    }
};
