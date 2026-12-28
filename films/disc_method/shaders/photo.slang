import palladion.shader;

// Things whose skin is a photograph, and the photographed room itself.

float3 look(Tex2D t, Sampler s, float2 uv, float2 dx, float2 dy) {     // v upwards
    return linear(nonuniform(t).SampleGrad(nonuniform(s), float2(uv.x, 1.0 - uv.y), float2(dx.x, -dx.y), float2(dy.x, -dy.y)).rgb);
}

float bright(float3 c) { return sqrt(dot(c, float3(0.3, 0.6, 0.1))); }

// The pot. Its skin is the unrolled photograph, whose light and dark are also its relief; a cut face is raw clay.
struct Skin : ISurfaceMaterial {
    struct Params {
        Tex2D picture;
        Sampler smooth;
        [Color] float3 cut, glaze;
        [Range(0, 1)] float wet;       // 1 on the wheel, 0 out of the kiln
        [Range(0, 1)] float glazed;    // how much of it wears the glaze, from the lip down
        [Range(0, 4)] float relief;
        [Range(0, 4)] float light;
        float turned;                  // how far the photograph has gone round, in turns: the pot turns by it
        float3 up;                     // which way its axis points in the scene
        [Range(0, 1)] float heat;      // 1 in the kiln, at its hottest
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 o = at.own;
        const float r = max(length(o.xy), 1e-3);
        const float2 out2 = o.xy / r;
        const float round0 = atan2(o.y, o.x) / 6.2831853 + p.turned, turn = round0 - floor(round0 + 0.5);
        const float3 own = normalize(cross(at.ownX, at.ownY));
        const float sideways = abs(dot(own, float3(-out2.y, out2.x, 0)));
        const float isCut = smoothstep(0.90, 0.97, sideways);
        const float2 uv = float2(turn - floor(turn), o.z / 13.6 + 0.06 + 0.1 * r / 6.0 * (abs(own.z) > 0.8 ? 1.0 : 0.0));
        const float2 dx = float2(dot(at.ownX.xy, float2(-out2.y, out2.x)) / (6.2831853 * r), at.ownX.z / 13.6);
        const float2 dy = float2(dot(at.ownY.xy, float2(-out2.y, out2.x)) / (6.2831853 * r), at.ownY.z / 13.6);
        // the photograph's two sides, which are at turn 0, don't meet: there another part of it takes over
        const float seam = 1.0 - smoothstep(0.02, 0.09, abs(turn));
        const float2 there = float2(turn + 0.37 - floor(turn + 0.37), uv.y);     // a picture is not repeated beyond its edges by itself
        const float3 c = lerp(look(p.picture, p.smooth, uv, dx, dy), look(p.picture, p.smooth, there, dx, dy), seam);
        const float e = max(0.0035, 1.0 * abs(dx.y) + abs(dy.y));
        const float up = lerp(bright(look(p.picture, p.smooth, uv + float2(0, e), dx, dy)), bright(look(p.picture, p.smooth, there + float2(0, e), dx, dy)), seam);
        const float down = lerp(bright(look(p.picture, p.smooth, uv - float2(0, e), dx, dy)), bright(look(p.picture, p.smooth, there - float2(0, e), dx, dy)), seam);
        const float slope = clamp((up - down) * 0.0035 / e * 7.0, -0.8, 0.8) * p.relief * (0.45 + 0.55 * p.wet);
        // finger rings, a little under a centimetre apart, that climb with the turn
        const float wave = 6.2831853 * (o.z / 0.47 + turn);
        const float seen = resolved(0.47, max(length(at.ownX), length(at.ownY)));
        const float lean = slope + 0.08 * cos(wave) * seen;
        const float3 bent = normalize(at.normal - p.up * lean * (1.0 - isCut) * (1.0 - 0.8 * p.glazed));
        const float3 deep = lerp(float3(dot(c, float3(0.3, 0.6, 0.1))), c, 0.80);
        const float3 skin = (0.35 + 0.65 * smoothstep(-0.8, 0.1, o.z)) * lerp(deep, lerp(deep, float3(0.235, 0.088, 0.044), 0.55) * 1.3, 1.0 - p.wet) * p.light;
        const float3 raw = p.cut * (0.9 + 0.35 * bright(c));
        const float3 glass = p.glaze * (0.75 + 1.1 * bright(c));
        const float3 colour = lerp(lerp(skin, glass, p.glazed), raw, isCut);
        const float shine = lerp(lerp(0.72, 0.24 + 0.5 * saturate(0.35 - bright(c) * 2.0), p.wet), 0.14, p.glazed);
        return metalRough(colour, 0.0, max(lerp(shine, 0.85, isCut), 0.8 * smoothstep(1.2, -0.4, o.z) * p.wet)).withNormal(bent)
            .emitting(float3(2.0, 0.42 * p.heat, 0.035 * p.heat * p.heat) * p.heat * p.heat * (0.45 + 0.8 * bright(c)) * (0.75 + 0.25 * at.normal.z) * (0.55 + 0.45 * saturate(dot(at.normal, at.toEye))));
    }
};

// The wheel head from straight above. The metal and the slip on it mirror the pot, which is worked out here: the ray that
// leaves the wheel is followed until it meets the pot's wall, whose radius at each height the film knows.
struct Wheel : ISurfaceMaterial {
    struct Params {
        Tex2D picture;
        Sampler smooth;
        [Range(1, 100)] float radius;
        [Color] float3 pot;
        [Range(0, 1)] float stands;     // whether the pot stands there
        [Range(0, 4)] float light;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.own.xy / p.radius;        // -1 to 1 over the wheel
        const float2 uv = 0.5 + q * 0.482, dx = at.ownX.xy * 0.482 / p.radius, dy = at.ownY.xy * 0.482 / p.radius;
        const float isTop = smoothstep(0.7, 0.95, at.normal.z);
        const float worn = smoothstep(0.972, 0.984, length(q)) * smoothstep(0.12, 0.45, at.normal.z);
        const float3 c = lerp(float3(0.17, 0.165, 0.16), look(p.picture, p.smooth, uv, dx, dy) * float3(0.93, 1.0, 1.07), isTop) + 0.42 * worn;
        const float slip = smoothstep(0.03, 0.12, c.r - c.b);
        const float2 way = q / max(length(q), 1e-4);
        const float e = 0.0022;
        const float slope = clamp((bright(look(p.picture, p.smooth, uv + way * e, dx, dy)) - bright(look(p.picture, p.smooth, uv - way * e, dx, dy))) * 3.0, -0.5, 0.5);
        const float2 out2 = at.position.xy / max(length(at.position.xy), 1e-4);
        const float3 bent = normalize(at.normal - float3(out2, 0) * slope * 0.6 * isTop);
        const float3 ray = reflect(-at.toEye, normalize(lerp(at.normal, bent, 0.35)));
        float hit = 0.0, high = 0.0;
        for (int i = 1; i <= 40; ++i) {
            const float3 x = at.position + ray * (0.45 * float(i));
            const float z = clamp(x.z, 0.0, 12.0);
            const float wall = sqrt(max((z * (z * (z - 22.0) + 120.0) + 144.0) / 9.0, 0.0)) + 0.55;
            const float inside = saturate((wall - length(x.xy)) * 1.4) * step(x.z, 12.1) * step(-0.9, x.z);
            if (inside > hit) { hit = inside; high = x.z; }
        }
        const float mirror = (0.32 + 0.5 * pow(1.0 - saturate(dot(at.normal, at.toEye)), 3.0)) * isTop;
        const float3 seen = p.pot * (0.35 + 0.3 * saturate(-ray.x)) * exp(-0.12 * max(high, 0.0));
        const float covered = hit * p.stands;
        const float3 colour = c * p.light * (1.0 - 0.55 * covered) * (1.0 + 0.3 * (1.0 - slip) * isTop);
        return metalRough(colour * (0.62 + 0.38 * smoothstep(6.0, 11.0, length(at.position.xy))), lerp(0.55, 0.0, slip) * (1.0 - 0.5 * covered), lerp(0.34, 0.26, slip) + 0.25 * covered - 0.06 * worn).withNormal(bent)
            .emitting(seen * mirror * covered);
    }
};

// A photograph shown as it is, `light` of it. The room fills the picture of the film's first camera.
struct Room : IPaintedSurface {
    struct Params { Tex2D picture; Sampler smooth; [Range(0, 2)] float light; [Range(0, 1)] float ceiling; [Color] float3 dark; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        // the surface is twice as wide and high as the photograph, which is mirrored beyond its edges
        const float2 far = at.uv * 2.0 - 0.5, uv = 1.0 - abs(1.0 - abs(far));
        const float above = 1.0 - 0.97 * smoothstep(0.86, 1.03, far.y) * p.ceiling;     // dark under the ceiling, which nobody photographed
        return shown(lerp(p.dark, linear(nonuniform(p.picture).SampleLevel(nonuniform(p.smooth), float2(uv.x, 1.0 - uv.y), 0).rgb), p.light * above));
    }
};

// The table is taken from the same photograph, by where the film's first camera sees each of its places.
struct Table : IPaintedSurface {
    struct Params {
        Tex2D picture; Sampler smooth; [Range(0, 2)] float light; [Color] float3 dark;
        float3 eye, look; [Range(0.01, 3)] float half;       // the tangent of half its angle
    };
    static const uint reads = 0;
    static const uint lamps = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float3 ahead = normalize(p.look - p.eye), right = normalize(cross(ahead, float3(0, 0, 1))), up = cross(right, ahead);
        const float3 d = at.position - p.eye;
        const float deep = max(dot(d, ahead), 1e-3);
        float2 uv = 0.5 + 0.5 * float2(dot(d, right) / (deep * p.half * 16.0 / 9.0), dot(d, up) / (deep * p.half));
        uv = float2(1.0 - abs(1.0 - fmod(abs(uv.x), 2.0)), clamp(abs(uv.y), 0.002, 0.285));
        const float3 c = linear(nonuniform(p.picture).SampleLevel(nonuniform(p.smooth), float2(uv.x, 1.0 - uv.y), 0).rgb);
        return shown(lerp(p.dark, c, p.light));
    }
};

// A bench of old planks, seen where a lamp's light falls on it; away from there it goes into the dark.
struct Bench : ISurfaceMaterial {
    struct Params {
        Tex2D picture;
        Sampler smooth;
        [Range(1, 1000)] float wide;       // what the photograph measures, in cm
        [Range(0, 4)] float light;
        float3 origin;                     // where the bench stands
        float3 middle;                     // of the light, on it
        [Range(1, 1000)] float reach;
        [Color] float3 dark;
    };
    static const uint reads = 0;
    static float2 back(float2 uv) { return 1.0 - abs(1.0 - 2.0 * abs(0.5 * uv - floor(0.5 * uv + 0.5))); }   // mirrored beyond its edges
    static Material eval(Params p, MaterialPoint at) {
        const float3 o = at.position - p.origin;
        const float front = smoothstep(0.6, 0.8, abs(at.normal.y));
        const float2 uv = front > 0.5 ? float2(o.x, o.z * 1.5 + 9.0) / p.wide : (o.xy + float2(11.0, 7.0)) / p.wide;
        const float2 dx = (front > 0.5 ? at.positionX.xz : at.positionX.xy) / p.wide, dy = (front > 0.5 ? at.positionY.xz : at.positionY.xy) / p.wide;
        const float3 c = look(p.picture, p.smooth, back(uv), dx, dy);
        const float e = max(0.0012, 0.5 * (length(dx) + length(dy)));
        const float b = bright(c);
        const float2 slope = clamp(float2(bright(look(p.picture, p.smooth, back(uv + float2(e, 0)), dx, dy)) - b, bright(look(p.picture, p.smooth, back(uv + float2(0, e)), dx, dy)) - b) * 0.0012 / e * 5.0, -0.35, 0.35);
        const float3 bent = normalize(at.normal - (front > 0.5 ? 0.2 * float3(slope.x, 0, slope.y) : float3(slope, 0)));
        const float near = exp(-dot((at.position - p.middle) * float3(1.0, 1.25, 0.5), (at.position - p.middle) * float3(1.0, 1.25, 0.5)) / (p.reach * p.reach));
        return metalRough(lerp(p.dark * 0.6, c * p.light * (front > 0.5 ? 0.55 : 1.0), 0.06 + 0.94 * near), 0.0, clamp(0.62 - 0.5 * (b - 0.45), 0.4, 0.8)).withNormal(bent);
    }
};

// Polished steel. The engine mirrors no things, so what it mirrors is taken from the photographed room: the window on one side, the shelves on the other.
struct Steel : ISurfaceMaterial {
    struct Params { Tex2D picture; Sampler smooth; [Color] float3 tint; [Range(0, 8)] float light; [Range(0, 8)] float blur; float3 lamp; [Color] float3 under; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 ray = reflect(-at.toEye, at.normal);
        const float2 uv = float2(0.5 + 0.36 * ray.x, 0.52 - 0.46 * ray.z);
        const float3 far = linear(nonuniform(p.picture).SampleLevel(nonuniform(p.smooth), clamp(uv, 0.01, 0.99), p.blur).rgb);
        const float below = smoothstep(0.05, -0.35, ray.z);                        // the bench, or the water, under it
        const float window = smoothstep(0.80, 0.97, dot(ray, normalize(p.lamp)));
        const float3 seen = lerp(far * 2.2 + 0.05 + 0.12 * saturate(ray.z), p.under * 0.9, below) + float3(1.0, 0.86, 0.66) * window * 1.6;
        return metalRough(p.tint * 0.35, 1.0, 0.3).emitting(seen * p.tint * p.light);
    }
};
