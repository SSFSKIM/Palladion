// The surfaces of the diver and of the cacao pod. A mesh's (u, v) carries two numbers of its own, not a place on a picture.
import palladion.shader;

float lattice(float3 p, uint n) {
    const float3 i = floor(p), f = p - i, u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const int3 k = int3(i);
    float r = 0.0;
    for (int c = 0; c < 8; ++c) {
        const int3 o = int3(c & 1, c >> 1 & 1, c >> 2 & 1);
        const float3 w = select(o == 1, u, 1.0 - u);
        r += w.x * w.y * w.z * random(11u, n, k + o);
    }
    return r * 2.0 - 1.0;
}
// Clouds about 0; what is finer than a pixel is left out.
float cloud(float3 p, float cell, int octaves, float pixel, uint n) {
    float s = 0.0, a = 1.0, all = 0.0;
    for (int i = 0; i < 6 && i < octaves; ++i) {
        s += a * resolved(cell, pixel) * lattice(p / cell, n + uint(i));
        all += a; a *= 0.55; cell *= 0.5;
    }
    return 1.5 * s / all;
}
// Round spots, one to a cell at most, of many sizes.
float dots(float3 p, float cell, float pixel, uint n) {
    const float3 q = p / cell;
    const int3 k = int3(floor(q));
    float s = 0.0;
    for (int c = 0; c < 27; ++c) {
        const int3 o = k + int3(c % 3, (c / 3) % 3, c / 9) - 1;
        const float3 at = float3(o) + 0.2 + 0.6 * float3(random(12u, n, o), random(13u, n, o), random(14u, n, o));
        const float size = 0.10 + 0.26 * pow(random(15u, n, o), 2.5), soft = 0.06 + pixel / cell;
        s = max(s, (random(16u, n, o) < 0.6 ? 1.0 : 0.0) * (1.0 - smoothstep(size - soft, size + soft, length(q - at))));
    }
    return s * resolved(cell * 0.4, pixel);
}
// The normal of a surface that is `h` higher, hx and hy at the next pixels.
float3 raised(MaterialPoint at, float h, float hx, float hy) {
    const float3 r1 = cross(at.positionY, at.normal), r2 = cross(at.normal, at.positionX);
    const float det = dot(at.positionX, r1);
    const float3 g = (det < 0.0 ? -1.0 : 1.0) * ((hx - h) * r1 + (hy - h) * r2);
    const float3 n = abs(det) * at.normal - g;
    return dot(n, n) > 1e-24 ? normalize(n) : at.normal;
}
// What a dim room sends to a polished thing besides its lamps, which the engine draws: walls, a window's wide glow, a table of wood.
float3 room(float3 d, float rough) {
    const float soft = 0.10 + 0.5 * rough;
    const float up = smoothstep(-soft, soft, d.z);
    float3 c = lerp(float3(0.17, 0.095, 0.05), lerp(float3(0.115, 0.105, 0.095), float3(0.045, 0.05, 0.06), saturate(d.z * 1.3)), up);
    const float w = dot(d, normalize(float3(-0.93, -0.25, 0.25)));
    c += float3(0.85, 0.95, 1.1) * smoothstep(0.80 - soft, 0.97 + 0.3 * soft, w);
    const float s = dot(d, normalize(float3(0.75, -0.62, 0.22)));
    c += float3(0.42, 0.33, 0.24) * smoothstep(0.86 - soft, 0.98 + 0.3 * soft, s);
    const float b = dot(d, normalize(float3(0.2, 0.95, 0.15)));
    c += float3(0.30, 0.24, 0.17) * smoothstep(0.75 - soft, 1.0 + 0.3 * soft, b);
    return c;
}
float3 mirrored(float3 n, float3 e, float3 base, float metal, float rough) {
    const float c = saturate(dot(n, e));
    const float3 f0 = lerp(float3(0.04), base, metal);
    const float3 f = f0 + (max(float3(1.0 - rough), f0) - f0) * pow(1.0 - c, 5.0);
    return room(reflect(-e, n), rough) * f;
}

// Beaten copper: u is how near a joint lies, where it goes green; v how dark it has become there.
struct Copper : ISurfaceMaterial {
    struct Params { [Range(0, 3)] float room; [Color] float3 bright, brown, green; };
    static const uint reads = kReadsUv;
    static float height(float3 p, float px) {
        return 0.00050 * cloud(p, 0.026, 2, px, 3u) + 0.00006 * cloud(p, 0.004, 3, px, 9u);
    }
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float big = cloud(at.own, 0.16, 5, px, 20u), mid = cloud(at.own, 0.035, 5, px, 40u), fine = cloud(at.own, 0.007, 4, px, 60u);
        const float old = smoothstep(-0.55, 0.65, 0.75 * big + 0.55 * mid + 0.25 * fine + 0.9 * at.uv.y);
        float3 c = lerp(p.bright, p.brown, 0.22 + 0.62 * old);
        c *= 1.0 + 0.16 * cloud(at.own * float3(1, 1, 0.25), 0.010, 3, px, 80u);
        const float spots = 0.7 * smoothstep(0.55, 1.0, cloud(at.own, 0.012, 4, px, 100u) + 0.35 * mid);
        c = lerp(c, p.brown * 0.30, 0.75 * spots);
        const float g = saturate(1.15 * at.uv.x + 0.40 * at.uv.x * (mid + fine) - 0.10 + 0.55 * smoothstep(0.55, 1.1, big + 0.7 * mid + 0.4 * fine));
        const float green = smoothstep(0.25, 1.0, g) * (0.72 + 0.28 * fine);
        c = lerp(c, p.brown * 0.45, smoothstep(0.0, 0.5, g) * 0.75);
        c = lerp(c, p.green * (0.75 + 0.45 * fine + 0.25 * mid), green);
        const float metal = 1.0 - green, rough = lerp(lerp(0.27, 0.46, old) + 0.08 * fine + 0.2 * spots, 0.92, green);
        const float h = height(at.own, px) + 0.0004 * green, hx = height(at.own + at.ownX, px) + 0.0004 * green, hy = height(at.own + at.ownY, px) + 0.0004 * green;
        const float3 n = raised(at, h, hx, hy);
        return metalRough(c, metal, rough).withNormal(n, 0.0).emitting(p.room * metal * mirrored(n, at.toEye, c, 1.0, rough));
    }
};

// Brass: u is how deep it lies (dirt and green), v how much of an edge it is (rubbed bright).
struct Brass : ISurfaceMaterial {
    struct Params { [Range(0, 3)] float room; [Color] float3 bright, brown, green; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float big = cloud(at.own, 0.07, 4, px, 21u), mid = cloud(at.own, 0.014, 4, px, 41u), fine = cloud(at.own, 0.0035, 3, px, 61u);
        const float rub = smoothstep(0.10, 0.5, at.uv.y + 0.25 * mid);
        const float old = smoothstep(-0.7, 0.8, 0.7 * big + 0.7 * mid + 0.3 * fine);
        float3 c = lerp(p.bright, p.brown, saturate(0.18 + 0.72 * old - 0.5 * rub));
        c = lerp(c, p.brown * 0.35, 0.7 * smoothstep(0.55, 0.8, mid + 0.4 * fine));
        const float deep = smoothstep(0.18, 0.75, at.uv.x + 0.22 * mid);
        c = lerp(c, p.brown * 0.22, 0.85 * deep);
        const float green = at.uv.x > 1.1 ? 0.0 : 0.8 * smoothstep(0.50, 0.95, at.uv.x + 0.42 * big + 0.35 * fine);     // above 1: the dark of a barrel
        c = lerp(c, p.green * (0.7 + 0.4 * fine), green);
        const float metal = 1.0 - green, rough = lerp(lerp(0.24, 0.44, old) - 0.05 * rub + 0.25 * deep, 0.9, green);
        const float a = 0.000045;
        const float h = a * cloud(at.own, 0.0030, 3, px, 81u), hx = a * cloud(at.own + at.ownX, 0.0030, 3, px, 81u), hy = a * cloud(at.own + at.ownY, 0.0030, 3, px, 81u);
        const float3 n = raised(at, h, hx, hy);
        return metalRough(c, metal, rough).withNormal(n, 0.0).emitting(p.room * metal * (1.0 - 0.75 * deep) * mirrored(n, at.toEye, c, 1.0, rough)).occluded(1.0 - 0.6 * at.uv.x);
    }
};

// Canvas in plain weave. u: 1 where the cloth faces sideways, v: how worn and dirty it is.
struct Canvas : ISurfaceMaterial {
    struct Params { [Color] float3 cloth, dirt, thread; [Range(0.001, 0.02)] float weave; };
    static const uint reads = kReadsUv;
    static float woven(float a, float b) {   // threads over and under
        const float s = sin(3.14159 * a), t = sin(3.14159 * b);
        const int k = int(floor(a)) + int(floor(b));
        return (k & 1) != 0 ? abs(s) * (0.65 + 0.35 * abs(t)) : abs(t) * (0.65 + 0.35 * abs(s));
    }
    static float height(Params p, float3 o, float side, float seen) {
        const float a = lerp(o.x, o.y, side > 0.5 ? 1.0 : 0.0) / p.weave;
        return seen * 0.00030 * woven(a, o.z / p.weave);
    }
    // Stitches along the armhole (a row each side of the seam) and down the front.
    static float stitch(float3 o, float across, float along, float px) {
        const float d = abs(frac(along / 0.0075) - 0.5) * 0.0075;
        return (1.0 - smoothstep(0.0006, 0.0006 + 0.5 * px + 0.0004, abs(across))) * (1.0 - smoothstep(0.0022, 0.0030, d));
    }
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY)), seen = resolved(p.weave, px * 0.8);
        const float3 o = at.own;
        const float big = cloud(o, 0.20, 5, px, 22u), mid = cloud(o, 0.05, 5, px, 42u), fine = cloud(o, 0.012, 4, px, 62u);
        float3 c = lerp(p.cloth, p.dirt, saturate(0.24 + 0.22 * big + 0.13 * mid + 0.16 * fine + 0.95 * at.uv.y));
        c *= 1.0 + 0.10 * cloud(float3(o.x, o.y, o.z * 0.05), 0.0035, 2, px, 90u) + 0.10 * cloud(float3(o.x * 0.05, o.y * 0.05, o.z), 0.0035, 2, px, 95u);
        const float h = height(p, o, at.uv.x, seen), hx = height(p, o + at.ownX, at.uv.x, seen), hy = height(p, o + at.ownY, at.uv.x, seen);
        c *= lerp(1.0, 0.72 + 0.42 * h / 0.0003, seen);
        const float hole = abs(o.x) - (0.405 + 0.10 * (o.z - 0.2)), turn = o.z < 0.10 ? o.z : 0.10 + 0.105 * atan2(o.z - 0.12, abs(o.y) + 0.02);
        const float s = max(stitch(o, hole + 0.0045, turn, px), max(stitch(o, hole + 0.0115, turn, px), o.y < 0.0 && o.z < 0.08 ? max(stitch(o, o.x - 0.004, o.z, px), stitch(o, o.x + 0.024, o.z, px)) : 0.0));
        c = lerp(c, p.thread, 0.75 * s);
        return metalRough(c, 0.0, 0.92).withNormal(raised(at, h, hx, hy), 0.0).occluded(1.0 - 0.4 * at.uv.y);
    }
};

// Skin: u how red, v how dark (hollows, stubble).
struct Skin : ISurfaceMaterial {
    struct Params { [Color] float3 skin, red, shade; [Range(0, 1)] float through; [Range(0, 1)] float wet; };
    static const uint reads = kReadsUv;
    static float height(float3 o, float px) { return 0.00030 * cloud(o, 0.0045, 3, px, 5u) + 0.00016 * cloud(o, 0.0016, 2, px, 15u); }
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float mid = cloud(at.own, 0.030, 4, px, 43u), fine = cloud(at.own, 0.005, 3, px, 63u);
        float3 c = lerp(p.skin, p.red, saturate(at.uv.x + 0.22 * mid + 0.14 * fine));
        c = lerp(c, p.shade, saturate(at.uv.y + 0.10 * mid + 0.10 * fine * at.uv.y));
        const float h = height(at.own, px), hx = height(at.own + at.ownX, px), hy = height(at.own + at.ownY, px);
        const float3 n = raised(at, h, hx, hy);
        const float rim = pow(1.0 - saturate(dot(n, at.toEye)), 3.0);
        return metalRough(c, 0.0, saturate(0.55 - 0.3 * p.wet + 0.10 * fine)).withNormal(n, 0.0).emitting(c * float3(1.0, 0.45, 0.3) * p.through * (0.6 + rim));
    }
};

// Hair: u its shade, v from root to end.
struct Hair : ISurfaceMaterial {
    struct Params { [Color] float3 dark, light; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(lerp(p.dark, p.light, at.uv.x) * lerp(0.55, 1.1, at.uv.y), 0.0, 0.48);
    }
};

// An eye that looks along `gaze` from `middle`, in the mesh's own space.
struct Eye : ISurfaceMaterial {
    struct Params { float3 middle, gaze; [Range(0.001, 1)] float radius; [Color] float3 white, iris; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 d = normalize(at.own - p.middle);
        const float px = max(length(at.ownX), length(at.ownY));
        const float r = acos(clamp(dot(d, normalize(p.gaze)), -1.0, 1.0));
        const float e = 1.2 * px / p.radius;
        const float3 q = d - normalize(p.gaze) * dot(d, normalize(p.gaze));
        const float ray = 0.5 + 0.5 * sin(26.0 * atan2(q.z, q.x) + 5.0 * cloud(d, 0.2, 2, 0.0, 3u));
        float3 c = lerp(p.white, float3(0.42, 0.14, 0.10), 0.35 * smoothstep(0.6, 1.3, r));
        const float3 iris = lerp(p.iris * 0.55, p.iris * 1.5, ray * 0.6 + 0.4 * smoothstep(0.45, 0.2, r));
        c = lerp(iris, c, smoothstep(0.50 - e, 0.56 + e, r));
        c *= lerp(0.30, 1.0, smoothstep(0.03, 0.10, abs(r - 0.51)));
        c = lerp(float3(0.004), c, smoothstep(0.19 - e, 0.215 + e, r));
        const float glint = 1.0 - smoothstep(0.07, 0.10, length(d - normalize(normalize(p.gaze) + float3(-0.22, 0.0, 0.24))));
        return metalRough(c, 0.0, 0.12).emitting(float3(0.55, 0.6, 0.7) * glint);
    }
};

// Old glass: seen through square on, a mirror along its edge, dust and drops on it. u: 1 in the corner where dirt gathers.
struct Glass : ISurfaceMaterial {
    struct Params { [Range(0, 3)] float room; [Range(0, 1)] float dirt; [Range(0, 1)] float body; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float c = saturate(dot(at.normal, at.toEye)), f = 0.05 + 0.95 * pow(1.0 - c, 5.0);
        const float dust = p.dirt * saturate(0.35 * smoothstep(0.0, 1.0, 0.5 + cloud(at.own, 0.06, 5, px, 24u)) + 0.8 * at.uv.x * at.uv.x + 0.5 * smoothstep(0.80, 0.95, cloud(at.own, 0.0022, 2, px, 34u)));
        const float3 sent = p.room * 1.4 * f * room(reflect(-at.toEye, at.normal), 0.05);
        const float share = saturate(p.body + f + 0.5 * dust);
        return metalRough(lerp(float3(0.02, 0.028, 0.026), float3(0.25, 0.25, 0.23), saturate(dust * 1.6)), 0.0, 0.06 + 0.5 * dust).emitting(sent).withOpacity(share);
    }
};

// Rubber, leather, paint, the lining: one colour, a little uneven.
struct Plain : ISurfaceMaterial {
    struct Params { [Color] float3 color, dust; [Range(0, 1)] float rough; [Range(0, 1)] float metal; [Range(0, 3)] float room; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float mid = cloud(at.own, 0.03, 5, px, 25u), fine = cloud(at.own, 0.004, 3, px, 35u);
        const float3 c = lerp(p.color, p.dust, saturate(0.12 + 0.25 * mid + 0.15 * fine));
        const float a = 0.00012;
        const float3 n = raised(at, a * fine, a * cloud(at.own + at.ownX, 0.004, 3, px, 35u), a * cloud(at.own + at.ownY, 0.004, 3, px, 35u));
        const float rough = saturate(p.rough + 0.12 * mid);
        return metalRough(c, p.metal, rough).withNormal(n, 0.0).emitting(p.room * mirrored(n, at.toEye, c, p.metal, rough));
    }
};

// The pod's skin. u: how red it has turned, v: how scabbed and dark; both a little uneven here.
struct Pod : ISurfaceMaterial {
    struct Params { [Color] float3 yellow, orange, red, scab; [Range(0, 3)] float room; };
    static const uint reads = kReadsUv;
    static float height(float3 o, float px) { return 0.00045 * cloud(o, 0.012, 3, px, 6u) + 0.00022 * cloud(o, 0.0030, 3, px, 16u); }
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float mid = cloud(at.own, 0.030, 5, px, 44u), fine = cloud(at.own, 0.0055, 4, px, 64u);
        const float red = saturate(at.uv.x + 0.17 * mid + 0.13 * fine);
        float3 c = lerp(p.yellow, p.orange, smoothstep(0.08, 0.42, red));
        c = lerp(c, p.red, smoothstep(0.42, 0.72, red));
        c = lerp(c, p.red * float3(0.42, 0.30, 0.45), smoothstep(0.78, 1.05, red));
        c *= 1.0 + 0.13 * fine;
        const float speck = 0.55 * dots(at.own, 0.0105, px, 74u) + 0.30 * smoothstep(0.35, 1.0, cloud(at.own, 0.0030, 3, px, 78u));
        const float dark = smoothstep(0.22, 0.62, at.uv.y + 0.20 * fine * at.uv.y + 0.12 * mid * at.uv.y);
        c = lerp(c, p.red * 0.35, speck * (1.0 - dark));
        c = lerp(c, p.scab * (1.0 + 0.6 * fine + 0.7 * cloud(at.own, 0.0022, 3, px, 88u) + 0.5 * mid), dark * (0.90 + 0.10 * fine));
        const float h = height(at.own, px) * (1.0 + 1.4 * dark), hx = height(at.own + at.ownX, px) * (1.0 + 1.4 * dark), hy = height(at.own + at.ownY, px) * (1.0 + 1.4 * dark);
        const float3 n = raised(at, h, hx, hy);
        const float rough = lerp(0.47 + 0.10 * mid + 0.08 * fine, 0.88, dark);
        return metalRough(c, 0.0, rough).withNormal(n, 0.0).emitting(p.room * mirrored(n, at.toEye, c, 0.0, rough));
    }
};

// What the knife laid open. u: from the skin (0) to the hollow (1), v: how brown it has gone.
struct Flesh : ISurfaceMaterial {
    struct Params { [Color] float3 skin, rind, cream, inner, brown; [Range(0, 1)] float through; [Range(0, 3)] float room; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float mid = cloud(at.own, 0.022, 4, px, 45u), fine = cloud(at.own * float3(0.35, 1, 1), 0.0045, 4, px, 65u);
        const float u = at.uv.x + 0.035 * mid + 0.020 * fine;
        float3 c = lerp(p.skin, p.rind, smoothstep(0.015, 0.05, u));
        c = lerp(c, p.cream, smoothstep(0.07, 0.24, u));
        c = lerp(c, p.inner, smoothstep(0.62, 1.0, u));
        c *= 1.0 + 0.05 * fine + 0.05 * mid;
        const float line = exp(-(u - 0.60) * (u - 0.60) / 0.000484);      // the harder layer in the wall
        c = lerp(c, p.inner * 0.86, 0.5 * line);
        c = lerp(c, p.brown, saturate(at.uv.y + 0.5 * at.uv.y * (mid + fine) + 0.35 * smoothstep(0.55, 1.1, cloud(at.own, 0.007, 4, px, 85u))) * 0.75);
        const float a = 0.00028;
        const float3 n = raised(at, a * fine, a * cloud((at.own + at.ownX) * float3(0.35, 1, 1), 0.0045, 4, px, 65u), a * cloud((at.own + at.ownY) * float3(0.35, 1, 1), 0.0045, 4, px, 65u));
        return metalRough(c, 0.0, 0.42).withNormal(n, 0.0).emitting(c * float3(1.0, 0.86, 0.6) * p.through + p.room * mirrored(n, at.toEye, c, 0.0, 0.35));
    }
};

// Wet white pulp that light goes into. u: how deep between the seeds, v: how thin it lies over a seed.
struct Pulp : ISurfaceMaterial {
    struct Params { [Color] float3 white, deep, seed; [Range(0, 1)] float through; [Range(0, 3)] float room; };
    static const uint reads = kReadsUv;
    static float height(float3 o, float px) { return 0.00035 * cloud(o, 0.018, 2, px, 7u) + 0.00004 * cloud(o, 0.003, 2, px, 17u); }
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float mid = cloud(at.own, 0.020, 4, px, 46u), fine = cloud(at.own, 0.005, 3, px, 66u);
        float3 c = lerp(p.white, p.deep, smoothstep(0.10, 0.95, at.uv.x + 0.12 * mid));
        c = lerp(c, p.seed, saturate(at.uv.y * (0.8 + 0.5 * mid + 0.3 * fine)));
        c *= 1.0 + 0.03 * fine;
        const float h = height(at.own, px), hx = height(at.own + at.ownX, px), hy = height(at.own + at.ownY, px);
        const float3 n = raised(at, h, hx, hy);
        const float rim = pow(1.0 - saturate(dot(n, at.toEye)), 2.0);
        const float rough = saturate(0.17 + 0.05 * mid);
        return metalRough(c, 0.0, rough).withNormal(n, 0.0).emitting(c * float3(1.0, 0.92, 0.80) * p.through * (0.55 + 0.7 * rim) * (1.0 - 0.6 * at.uv.x) + p.room * mirrored(n, at.toEye, c, 0.0, rough));
    }
};

// Dry wood of the stem: v how deep a crack is.
struct Bark : ISurfaceMaterial {
    struct Params { [Color] float3 light, dark; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float px = max(length(at.ownX), length(at.ownY));
        const float fine = cloud(at.own * float3(0.25, 1, 1), 0.004, 4, px, 67u), mid = cloud(at.own, 0.02, 3, px, 47u);
        const float a = 0.0006;
        const float3 n = raised(at, a * fine, a * cloud((at.own + at.ownX) * float3(0.25, 1, 1), 0.004, 4, px, 67u), a * cloud((at.own + at.ownY) * float3(0.25, 1, 1), 0.004, 4, px, 67u));
        return metalRough(lerp(p.light, p.dark, saturate(0.4 + 0.45 * fine + 0.3 * mid + 0.6 * at.uv.x)), 0.0, 0.85).withNormal(n, 0.0);
    }
};
