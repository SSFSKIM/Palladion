// What the little theatre is made of, and the lens it is seen through. scene.py gives every value.
import palladion.shader;

static const float PI = 3.14159265;

float chance(float2 p) { return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453); }

float cloud(float2 p) {
    const float2 cell = floor(p), t = smoothstep(0.0, 1.0, frac(p));
    return lerp(lerp(chance(cell), chance(cell + float2(1, 0)), t.x), lerp(chance(cell + float2(0, 1)), chance(cell + float2(1, 1)), t.x), t.y);
}

float clouds(float2 p) { return 0.55 * cloud(p) + 0.3 * cloud(2.1 * p + 17.0) + 0.15 * cloud(4.3 * p + 31.0); }

// The lamps along the galleries: one every `pitch` metres of a horseshoe `whole` metres long. `came` metres from the stage they are
// lit, and `gone` metres from the back they are out again. The same sum is in scene.py, for the globes.
struct Lamps {
    float pitch, whole, came, gone;
    float lit(float number) {
        const float s = clamp(number * pitch, 0.0, whole);
        const float far = min(s, whole - s);
        return smoothstep(0.0, 1.0, (came - far) / 1.6) * (1.0 - smoothstep(0.0, 1.0, (gone - (0.5 * whole - far)) / 3.0));
    }
    // Light on a place `s` along and `rise` above the lamps' line, `away` in front of the surface.
    float on(float s, float rise, float away) {
        const float first = floor(s / pitch);
        float sum = 0.0;
        for (int k = -1; k < 3; ++k) {
            const float d = s - (first + float(k)) * pitch;
            const float r2 = d * d + rise * rise + away * away;
            sum += lit(first + float(k)) * away / (r2 * sqrt(r2));
        }
        return sum;
    }
};

// Cloth with a pile: brighter where it turns away from the eye. Below `hem` it is a gold fringe.
struct Velvet : ISurfaceMaterial {
    struct Params {
        [Color] float3 cloth, sheen, gold;
        float3 eye;
        float hem;
        float2 folds;      // y of the front of its folds and of their depth, where little light comes
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 view = normalize(p.eye - at.position);
        const float graze = 1.0 - saturate(abs(dot(at.normal, view)));
        const float sunk = smoothstep(p.folds.x, p.folds.y, at.position.y);
        const float nap = (0.86 + 0.28 * clouds(at.position.xz * float2(5.0, 1.3) + at.position.y)) * lerp(1.0, 0.22, sunk);
        const float3 pile = (p.cloth * (0.8 + 0.2 * graze) + p.sheen * pow(graze, 2.5)) * nap;
        if (at.position.z > p.hem) return metalRough(pile, 0.0, 0.85);
        const float under = p.hem - at.position.z;
        const float braid = under < 0.05 ? 0.8 + 0.2 * sin(under * 250.0) : 0.62 + 0.38 * sin(at.position.x * 210.0 + 60.0 * at.position.y);
        return metalRough(p.gold * braid * lerp(1.0, 0.35, sunk), 0.45, 0.42);
    }
};

// Boards along y, each of its own colour, with joints between them.
struct Boards : ISurfaceMaterial {
    struct Params {
        [Color] float3 pale, deep;
        float board, shine;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.position.xy;
        const float plank = floor(q.x / p.board);
        const float across = frac(q.x / p.board) - 0.5;
        const float end = frac((q.y + 3.7 * chance(float2(plank, 3.0))) / 3.1);
        const float piece = plank + 57.0 * floor((q.y + 3.7 * chance(float2(plank, 3.0))) / 3.1);
        const float tone = chance(float2(piece, 1.0));
        const float grain = clouds(float2(q.x * 55.0 + 9.0 * tone, q.y * 2.6 + 40.0 * tone));
        const float worn = clouds(q * 1.7);
        const float step = max(length(at.positionX), length(at.positionY));
        const float seen = resolved(0.16 * p.board, step);
        const float joint = lerp(0.25, 1.0, resolved(0.5 * p.board, step)) * max(smoothstep(0.455, 0.49, abs(across)), smoothstep(0.004, 0.001, min(end, 1.0 - end)));
        const float3 wood = lerp(p.deep, p.pale, saturate(0.12 + 0.42 * tone + 0.5 * (grain - 0.25))) * (1.0 - 0.8 * joint);
        const float lean = seen * 0.25 * sign(across) * smoothstep(0.40, 0.49, abs(across));
        return metalRough(wood, 0.0, clamp(p.shine + 0.28 * (worn - 0.4) + 0.2 * (grain - 0.5), 0.12, 0.9))
            .withNormal(normalize(at.normal + float3(lean + 0.03 * (grain - 0.5), 0.0, 0.0)));
    }
};

// The gallery fronts: cream plaster with gilded relief, a medallion between every two lamps and garlands to them. uv is in metres.
struct Gallery : ISurfaceMaterial {
    struct Params {
        [Color] float3 plaster, gold, lamp;
        float pitch, whole, came, gone, power;
    };
    static const uint reads = kReadsUv;

    static float ridge(float d, float w) { return 1.0 - smoothstep(0.0, w, abs(d)); }
    static float relief(float2 q) {  // q from the medallion's middle
        const float2 e = q / float2(0.27, 0.185);
        float h = ridge((length(e) - 1.0) * 0.2, 0.030);
        const float r = length(q), a = atan2(q.y, q.x);
        h = max(h, 0.9 * smoothstep(0.018, -0.02, r - 0.125 * (0.62 + 0.38 * cos(8.0 * a))));
        h = max(h, smoothstep(0.045, 0.02, r));
        const float t = (abs(q.x) - 0.36) / 0.50;
        if (t > 0.0 && t < 1.0) {
            const float bow = 4.0 * t * (1.0 - t);
            const float d = q.y - (0.13 - 0.23 * bow);
            const float w = 0.022 + 0.045 * bow;
            h = max(h, (1.0 - smoothstep(0.0, w, abs(d))) * (0.72 + 0.28 * sin(t * 62.0 + 26.0 * d)));
        }
        for (int k = 0; k < 2; ++k) {
            const float2 b = float2(abs(q.x) - (k == 0 ? 0.36 : 0.86), q.y - 0.13);
            h = max(h, smoothstep(0.05, 0.015, length(b)));
            h = max(h, (b.y < 0.0 ? 1.0 : 0.0) * ridge(b.x, 0.026) * smoothstep(-0.30, -0.24, b.y));
        }
        return h;
    }
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = float2((frac(at.uv.x / p.pitch) - 0.5) * p.pitch, at.uv.y - 0.33);
        const float e = 0.006;
        const float h = relief(q);
        const float2 slope = float2(relief(q + float2(e, 0)) - h, relief(q + float2(0, e)) - h) * 0.02 / e;
        const float gilt = lerp(0.22, smoothstep(0.10, 0.30, h), resolved(0.09, sqrt(length(at.positionX) * length(at.positionY))));
        const float3 colour = lerp(p.plaster * (0.94 + 0.1 * clouds(at.uv * 6.0)), p.gold, gilt);
        const Lamps lamps = { p.pitch, p.whole, p.came, p.gone };
        const float light = lamps.on(at.uv.x, at.uv.y - 0.50, 0.24) * (1.0 + 1.6 * slope.y);
        return metalRough(colour, 0.55 * gilt, lerp(0.6, 0.34, gilt)).withNormal(at.tangentNormal(normalize(float3(-slope, 1.0))))
            .emitting(colour * p.lamp * (p.power * max(light, 0.0)));
    }
};

// Everything gilded that a lamp stands before, without relief of its own.
struct Gilt : ISurfaceMaterial {
    struct Params {
        [Color] float3 gold, lamp;
        float pitch, whole, came, gone, power, line, rough;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const Lamps lamps = { p.pitch, p.whole, p.came, p.gone };
        const float light = lamps.on(at.uv.x, at.uv.y - p.line, 0.24);
        return metalRough(p.gold, 0.6, p.rough).emitting(p.gold * p.lamp * (p.power * light));
    }
};

// Silk on the walls, woven in two tones; each gallery's lamps lie on it softly.
struct Silk : ISurfaceMaterial {
    struct Params {
        [Color] float3 ground, figure, lamp;
        float pitch, whole, came, gone, power;
        float3 lines;  // the heights of the lamps
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.uv / float2(0.62, 0.86);
        const float ogee = abs(frac(q.x + 0.18 * sin(2.0 * PI * q.y) + 0.5) - 0.5) * abs(frac(q.x - 0.18 * sin(2.0 * PI * q.y)) - 0.5);
        const float2 c = float2(frac(q.x) - 0.5, frac(q.y) - 0.5);
        const float bloom = smoothstep(0.02, -0.02, length(c) - 0.2 * (0.7 + 0.3 * cos(6.0 * atan2(c.y, c.x))));
        const float woven = max(smoothstep(0.012, 0.004, ogee), bloom);
        const float3 silk = lerp(p.ground, p.figure, lerp(0.35, woven, resolved(0.12, sqrt(length(at.positionX) * length(at.positionY)))));
        const Lamps lamps = { p.pitch, p.whole, p.came, p.gone };
        float light = 0.0;
        for (int k = 0; k < 3; ++k) light += lamps.on(at.uv.x, at.uv.y - p.lines[k], 1.25);
        return metalRough(silk, 0.0, lerp(0.75, 0.45, woven)).emitting(silk * p.lamp * (p.power * light));
    }
};

// The same silk on the wall about the stage, told by its place.
struct Damask : ISurfaceMaterial {
    struct Params { [Color] float3 ground, figure; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.position.xz / float2(0.62, 0.86);
        const float ogee = abs(frac(q.x + 0.18 * sin(2.0 * PI * q.y) + 0.5) - 0.5) * abs(frac(q.x - 0.18 * sin(2.0 * PI * q.y)) - 0.5);
        const float2 c = float2(frac(q.x) - 0.5, frac(q.y) - 0.5);
        const float bloom = smoothstep(0.02, -0.02, length(c) - 0.2 * (0.7 + 0.3 * cos(6.0 * atan2(c.y, c.x))));
        const float woven = max(smoothstep(0.012, 0.004, ogee), bloom);
        return metalRough(lerp(p.ground, p.figure, lerp(0.35, woven, resolved(0.12, sqrt(length(at.positionX) * length(at.positionY))))), 0.0, lerp(0.8, 0.62, woven));
    }
};

// The ceiling: plaster round a shallow dome of night blue, with gilt ribs and small stars.
struct Heaven : ISurfaceMaterial {
    struct Params {
        [Color] float3 plaster, night, gold;
        float2 middle;
        float radius, glow;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.position.xy - p.middle;
        const float r = length(q) / p.radius, a = atan2(q.y, q.x) / (2.0 * PI) * 16.0;
        if (r > 1.0) {
            const float ring = 1.0 - smoothstep(0.010, 0.022, abs(r - 1.16)) + 1.0 - smoothstep(0.004, 0.012, abs(r - 1.24));
            return metalRough(lerp(p.plaster, p.gold, saturate(ring)), 0.4 * saturate(ring), 0.6);
        }
        const float rib = 1.0 - smoothstep(0.045, 0.075, abs(frac(a) - 0.5) * r + 0.02);
        const float hoop = 1.0 - smoothstep(0.012, 0.020, abs(frac(r * 3.0 + 0.5) - 0.5) / 3.0);
        const float2 cell = float2(floor(a * 2.0), floor(r * 9.0));
        const float2 c = float2((frac(a * 2.0) - 0.5) * r * PI / 16.0, (frac(r * 9.0) - 0.5) / 9.0) * p.radius;
        const float w = atan2(c.y, c.x);
        const float star = smoothstep(0.012, -0.012, length(c) - 0.075 * (0.62 + 0.38 * cos(5.0 * w)));
        const float gilt = saturate(max(max(rib, hoop), star));
        const float3 colour = lerp(p.night * (1.1 - 0.5 * r), p.gold, gilt);
        return metalRough(colour, 0.35 * gilt, lerp(0.8, 0.4, gilt)).emitting(colour * p.glow);
    }
};

// Scenery: paint on board, one colour at its foot and one at its top, with the brush left in it.
struct Painted : ISurfaceMaterial {
    struct Params {
        [Color] float3 low, high;
        float2 between;
        float2 stroke;
        float own, sawn;   // light of its own, and how pale the sawn edge is
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.position.xz;
        const float brush = clouds(q * p.stroke) - 0.5;
        const float up = saturate((q.y - p.between.x) / (p.between.y - p.between.x) + 0.35 * brush);
        const float3 colour = lerp(p.low, p.high, up) * (1.0 + 0.5 * brush) * (abs(at.normal.y) > 0.5 ? 1.0 : p.sawn);
        return metalRough(colour, 0.0, 0.85).emitting(colour * p.own);
    }
};

// The cloth at the back of the stage: a night painted in washes, lit from below and above by its own lamps.
struct Backcloth : ISurfaceMaterial {
    struct Params {
        [Color] float3 low, middle, high;
        float bright;
        float3 moon;    // where it hangs, and how much of its light lies on the cloth
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.position.xz;
        const float wash = clouds(q * float2(0.7, 1.6)) - 0.5;
        const float up = saturate(q.y / 6.0 + 0.22 * wash);
        float3 colour = up < 0.4 ? lerp(p.low, p.middle, smoothstep(0.0, 0.4, up)) : lerp(p.middle, p.high, smoothstep(0.4, 1.0, up));
        const float near = length(q - p.moon.xy);
        colour += float3(0.62, 0.66, 0.55) * p.moon.z * (0.34 * exp(-1.1 * near) + 0.10 * exp(-0.35 * near));
        colour *= 1.0 + 0.35 * wash;
        return metalRough(0.6 * colour, 0.0, 0.95).emitting(colour * p.bright);
    }
};

// The moon of painted tin, a lamp behind it.
struct Moon : ISurfaceMaterial {
    struct Params {
        [Color] float3 pale, sea;
        float3 middle;
        float radius, bright;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = (at.position.xz - p.middle.xz) / p.radius;
        const float seas = smoothstep(0.42, 0.68, clouds(q * 1.9 + 5.3));
        const float craters = smoothstep(0.62, 0.70, clouds(q * 5.5 + 2.0));
        const float limb = 1.0 - 0.28 * pow(saturate(length(q)), 3.0);
        const float3 colour = lerp(p.pale, p.sea, saturate(0.55 * seas + 0.22 * craters)) * limb;
        return metalRough(0.7 * colour, 0.0, 0.8).emitting(colour * p.bright);
    }
};

// The aisle: a carpet with a border on boards.
struct Aisle : ISurfaceMaterial {
    struct Params {
        [Color] float3 pile, border, pale, deep;
        float half;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 q = at.position.xy;
        const float x = abs(q.x);
        if (x < p.half) {
            const float band = smoothstep(0.012, 0.006, abs(p.half - 0.09 - x)) + smoothstep(0.010, 0.005, abs(p.half - 0.14 - x));
            const float2 c = float2(frac(q.x / 0.24) - 0.5, frac(q.y / 0.24) - 0.5);
            const float figure = smoothstep(0.05, 0.0, abs(c.x) + abs(c.y) - 0.16) * (x < p.half - 0.2 ? 1.0 : 0.0);
            return metalRough(lerp(p.pile, p.border, saturate(band + 0.45 * figure)) * (0.9 + 0.2 * clouds(q * 30.0)), 0.0, 0.95);
        }
        const float board = floor(q.x / 0.12);
        const float tone = chance(float2(board, floor(q.y / 1.9 + chance(float2(board, 2.0)))));
        const float seen = resolved(0.12, max(length(at.positionX), length(at.positionY)));
        const float joint = seen * smoothstep(0.45, 0.49, abs(frac(q.x / 0.12) - 0.5));
        return metalRough(lerp(p.deep, p.pale, tone) * (1.0 - 0.7 * joint), 0.0, 0.45);
    }
};

// ---------------------------------------------------------------- the lens

// Light that spills from what is bright, wide and soft: down to a small picture by halves, and up again.
struct Glow : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;
        float amount;
        float over;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            const float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            const float bright = max(c.r, max(c.g, c.b));
            mean += 0.25 * (pass.first ? float4(c.rgb * smoothstep(p.over, 1.0, bright), c.a) : c);
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb * (1.0 - 0.6 * saturate(own.rgb)), own.a);
    }
};

// The corners fall off a little, and there is a trace of grain.
struct Lens : IFrameEffect {
    struct Params { float corners, grain, moment; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float fall = 1.0 - p.corners * smoothstep(3.6, 9.2, length(at.position * float2(0.92, 1.25)));
        const float speck = random(seed, 0, int3(int2(floor(at.position / 0.0075)), int(p.moment))) - 0.5;
        const float3 e = encoded(colour.rgb * fall);
        return float4(linear(saturate(e + p.grain * speck)), colour.a);
    }
};
