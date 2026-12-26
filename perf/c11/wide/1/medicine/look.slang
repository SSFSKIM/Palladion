import palladion.shader;

float sq(float x) { return x * x; }
float3 toward(float3 v) { return v / max(length(v), 1e-6); }

// ------------------------------------------------------------------------------------------------ noise
float hash1(float3 p) {
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}
float3 hash3(float3 p) {
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.xxy + p.yxx) * p.zyx);
}
float lump(float3 p) {
    const float3 i = floor(p), f = p - i;
    const float3 t = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    const float a = lerp(lerp(hash1(i), hash1(i + float3(1, 0, 0)), t.x), lerp(hash1(i + float3(0, 1, 0)), hash1(i + float3(1, 1, 0)), t.x), t.y);
    const float b = lerp(lerp(hash1(i + float3(0, 0, 1)), hash1(i + float3(1, 0, 1)), t.x), lerp(hash1(i + float3(0, 1, 1)), hash1(i + 1.0), t.x), t.y);
    return lerp(a, b, t.z);
}
float cloud(float3 p) { return 0.55 * lump(p) + 0.29 * lump(2.03 * p + 7.1) + 0.16 * lump(4.1 * p + 3.7); }

// How near the nearest of points thrown over space is, and the second nearest.
float2 beads(float3 p) {
    const float3 i = floor(p), f = p - i;
    float2 d = float2(9.0, 9.0);
    for (int k = 0; k < 27; ++k) {
        const float3 g = float3(float(k % 3), float((k / 3) % 3), float(k / 9)) - 1.0;
        const float3 r = g + 0.15 + 0.7 * hash3(i + g) - f;
        const float q = dot(r, r);
        if (q < d.x) d = float2(q, d.x);
        else if (q < d.y) d.y = q;
    }
    return sqrt(d);
}

// ------------------------------------------------------------------------------------------------ the air: light that hangs in it
// `ray` is where one looks. All that is far goes over into this colour.
float3 air(float3 ray, float3 sun, float3 dark, float3 mid, float3 light, float dawn) {
    const float c = saturate(0.5 + 0.5 * dot(ray, sun));
    const float wide = c * c * c * c, halo = pow(c, 11.0), near = pow(c, 55.0), core = pow(c, 420.0);
    return dark * (0.35 + 0.65 * saturate(0.6 + ray.z)) + dawn * (mid * (0.05 + 0.55 * wide + 0.35 * halo) + light * (0.07 * halo + 0.85 * near + 2.6 * core));
}

// How far calm has to go to a place: from the nearer of the antibody's hands, and further off over the cell.
float way(float3 x, float3 left, float3 right) {
    const float over = 10.0 * acos(clamp(x.z / max(length(x), 1e-6), -1.0, 1.0));
    return lerp(min(length(x - left), length(x - right)), over, smoothstep(0.5, 2.2, over));
}

// ------------------------------------------------------------------------------------------------ the cell's skin
struct Skin : ISurfaceMaterial {
    struct Params {
        float3 eye, sun;
        [Color] float3 flesh, fold, ember, calm, calmFold, dark, mid, gleam;
        float3 left, right;
        float dawn, thick, clock, wave, heat;
    };
    static const uint reads = kReadsUv;

    static float dome(float3 p) { return 1.0 - sq(min(beads(p * 74.0).x / 0.85, 1.0)); }
    static float bumps(float3 p, float fine) { return 0.0038 * fine * dome(p) + 0.012 * lump(p * 9.0) + 0.004 * lump(p * 23.0); }

    static Material eval(Params p, MaterialPoint at) {
        const float3 x = at.position, away = p.eye - x;
        const float far = length(away);
        const float3 v = away / max(far, 1e-6);
        const float r = max(length(x), 1e-6);
        const float3 up = x / r;
        const float foot = max(length(at.ownX), length(at.ownY));
        const float fine = 1.0 - smoothstep(0.004, 0.012, foot), soft = 1.0 - smoothstep(0.02, 0.09, foot);

        float3 n = at.normal;
        if (soft > 0.001) {  // the heads of the fat molecules it is made of, as beads
            const float e = 0.0020;
            const float h0 = bumps(x, fine);
            const float3 slope = float3(bumps(x + float3(e, 0, 0), fine), bumps(x + float3(0, e, 0), fine), bumps(x + float3(0, 0, e), fine)) - h0;
            const float3 g = slope / e;
            n = toward(n - soft * 0.5 * (g - n * dot(g, n)));
        }

        // how the wave of calm has gone over it
        const float arc = way(x, p.left, p.right);
        const float ragged = (cloud(x * (0.42 + 1.5 / (0.6 + max(p.wave, 0.0)))) - 0.5) * (0.10 + 0.13 * p.wave);
        const float past = p.wave - arc + ragged;
        const float width = 0.10 + 0.16 * max(p.wave, 0.0);
        const float still = smoothstep(0.0, width, past);
        const float front = exp(-sq(past / (0.012 + 0.012 * max(p.wave, 0.0)))) * step(0.02, p.wave);

        const float high = smoothstep(-0.35, 0.75, r - 10.0);                    // folds lie deep, blebs high
        const float grain = cloud(x * 2.3);
        float3 body = lerp(p.fold, p.flesh, saturate(0.25 + 0.9 * high + 0.5 * (grain - 0.5)));
        const float3 quiet = lerp(p.calmFold, p.calm, saturate(0.2 + 0.9 * high + 0.4 * (grain - 0.5)));
        body = lerp(body, quiet, still);

        // growth signals: heat round each receptor's foot, sent out in rings, and embers that drift below the skin
        const float d = at.uv.x, beat = frac(p.clock * 0.6 + at.uv.y);
        const float ring = exp(-sq((d - 0.03 - 0.36 * beat) / (0.012 + 0.03 * max(beat, 0.0)))) * sq(1.0 - beat);
        const float halo = exp(-d * d / 0.0048) * (0.55 + 0.6 * exp(-6.0 * beat));
        const float drift = pow(saturate(cloud(x * 1.25 + float3(0.0, 0.10 * p.clock, 0.23 * p.clock)) * 1.6 - 0.36), 2.4);
        float glow = 1.3 * halo + 1.3 * ring * resolved(0.05, foot) + 1.1 * drift * (0.30 + 0.70 * high);
        const float rim = pow(1.0 - saturate(dot(n, v)), 2.6);
        float3 out = p.ember * p.heat * glow * (1.0 - still) * (0.55 + 0.45 * saturate(dot(n, v)));
        out += p.ember * p.heat * 0.5 * rim * (1.0 - still) * (0.4 + high);
        // light from behind that comes through its thin parts
        const float through = pow(saturate(dot(-v, p.sun)), 2.0) * rim * (0.3 + 0.7 * high);
        out += p.dawn * through * lerp(p.ember * 1.2, p.gleam * 0.7, still);
        out += front * lerp(p.gleam, p.calm, 0.35) * (0.55 + 0.5 * high) * (0.25 + 0.75 * smoothstep(0.35, 0.65, cloud(x * 3.0)));
        out += still * p.calm * 0.05 * halo;

        const float clear = exp(-far * p.thick);
        const float seam = lerp(1.0, 0.45 + 0.55 * smoothstep(0.1, 0.8, dome(x)), fine);
        const float open = seam * saturate(0.35 + 0.65 * high + 0.3 * smoothstep(0.02, 0.10, d));
        const float3 hung = air(-v, p.sun, p.dark, p.mid, p.gleam, p.dawn);
        return metalRough(body * clear * open, 0.5 * clear, lerp(1.0, lerp(0.60, 0.74, grain), clear)).withNormal(n).emitting(out * clear + hung * (1.0 - clear)).occluded(open);
    }
};

// ------------------------------------------------------------------------------------------------ proteins
struct Protein : ISurfaceMaterial {
    struct Params {
        float3 eye, sun;
        [Color] float3 stem, head, deep, ember, calmStem, calmHead, dark, mid, gleam;
        float3 left, right;               // where the first antibody's hands meet the receptors, and the spark there
        float dawn, thick, clock, wave, heat, inner, spark;
    };
    static const uint reads = kReadsUv;

    static Material eval(Params p, MaterialPoint at) {
        const float3 x = at.position, away = p.eye - x;
        const float far = length(away);
        const float3 v = away / max(far, 1e-6), n = at.normal;
        const float open = saturate(at.uv.x), tag = floor(at.uv.y), kind = saturate((at.uv.y - tag) / 0.98);

        const float arc = way(x, p.left, p.right);
        const float ragged = (cloud(x * (0.42 + 1.5 / (0.6 + max(p.wave, 0.0)))) - 0.5) * (0.10 + 0.13 * p.wave);
        const float past = p.wave - arc + ragged;
        const float width = 0.10 + 0.16 * max(p.wave, 0.0);
        const float still = smoothstep(0.0, width, past);
        const float front = exp(-sq(past / (0.012 + 0.012 * max(p.wave, 0.0)))) * step(0.02, p.wave);

        const float own = frac(tag * 0.618034), beat = frac(p.clock * 0.6 + own);
        const float high = smoothstep(0.25, 0.75, kind);
        float3 body = lerp(lerp(p.stem, p.head, high), lerp(p.calmStem, p.calmHead, high), still);
        body *= 0.82 + 0.36 * own;
        body = lerp(p.deep * body, body, smoothstep(0.05, 0.85, open));

        const float facing = saturate(dot(n, v)), rim = pow(1.0 - facing, 3.0);
        const float behind = pow(saturate(dot(-v, p.sun)), 1.5);
        const float wrap = saturate(0.5 + 0.5 * dot(n, p.sun));
        float3 out = p.dawn * body * p.gleam * (0.55 * rim * behind + 0.22 * wrap * wrap) * (0.35 + 0.65 * open);
        const float sent = exp(-sq((kind - 2.2 * (1.0 - beat)) / 0.17)) * (0.30 + 0.55 * facing + 0.5 * (1.0 - open));                 // a signal runs down it, and out into the skin
        out += p.ember * p.heat * (1.0 - still) * (0.55 * sq(1.0 - kind) + 1.25 * sent + 0.30 * (1.0 - open));
        out += p.inner * lerp(p.gleam, body, 0.45) * (0.26 + 1.9 * rim + 0.55 * wrap * wrap * wrap) * (0.15 + 0.85 * open * open);
        const float held = exp(-dot(x - p.left, x - p.left) / 0.0016) + exp(-dot(x - p.right, x - p.right) / 0.0016);
        out += p.spark * held * p.gleam;
        out += front * lerp(p.gleam, p.calmHead, 0.35) * 0.7;

        const float clear = exp(-far * p.thick);
        const float3 hung = air(-v, p.sun, p.dark, p.mid, p.gleam, p.dawn);
        return metalRough(body * clear, 0.0, lerp(1.0, 0.40, clear)).emitting(out * clear + hung * (1.0 - clear)).occluded(0.25 + 0.75 * open);
    }
};

// ------------------------------------------------------------------------------------------------ what lies behind everything
struct Beyond : ISurfaceMaterial {
    struct Params {
        float3 eye, sun;
        [Color] float3 dark, mid, gleam;
        float dawn, clock;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 ray = toward(at.position - p.eye);
        const float3 q = ray * 2.2;
        const float veil = cloud(q + 0.6 * cloud(q * 1.7 + 0.03 * p.clock));
        return metalRough(float3(0.0), 0.0, 1.0).emitting(air(ray, p.sun, p.dark, p.mid, p.gleam, p.dawn) * (0.72 + 0.56 * veil));
    }
};

// ------------------------------------------------------------------------------------------------ the other cells, further off
struct Other : ISurfaceMaterial {
    struct Params {
        float3 eye, sun;
        [Color] float3 flesh, fold, ember, dark, mid, gleam;
        float dawn, thick, clock, heat;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 x = at.position, away = p.eye - x, o = at.own * 10.0;
        const float far = length(away);
        const float3 v = away / max(far, 1e-6), n = at.normal;
        const float high = smoothstep(-0.4, 0.9, length(o) - 10.0);
        const float grain = cloud(o * 2.3);
        const float drift = pow(saturate(cloud(o * 1.1 + float3(0.0, 0.10 * p.clock, 0.23 * p.clock)) * 1.5 - 0.25), 2.6);
        const float rim = pow(1.0 - saturate(dot(n, v)), 2.6);
        const float3 body = lerp(p.fold, p.flesh, saturate(0.2 + 0.9 * high + 0.5 * (grain - 0.5)));
        float3 out = p.ember * p.heat * (2.4 * drift * (0.35 + 0.65 * high) + 0.35 * rim);
        out += p.dawn * sq(saturate(dot(-v, p.sun))) * rim * (0.3 + 0.7 * high) * (p.ember + 0.5 * p.gleam);
        const float clear = exp(-far * p.thick);
        const float3 hung = air(-v, p.sun, p.dark, p.mid, p.gleam, p.dawn);
        return metalRough(body * clear * (0.35 + 0.65 * high), 0.0, lerp(1.0, 0.45, clear)).emitting(out * clear + hung * (1.0 - clear));
    }
};

// ------------------------------------------------------------------------------------------------ the lens: what is not in focus is soft
// How far a thing is, is worked out from what stands there: the cell as a ball, a receptor and the antibody as a few balls each.
struct Lens : IFramePasses {
    struct Params {
        float3 eye, ahead, aside, above;  // where the camera is and how it looks
        float wide;                       // the tangent of half its angle
        float focus, open;                // how far away is sharp, and how large a far point gets, in the frame's units
        float4 feet[60], sides[60], ups[60];   // receptors: where each stands and its size, which way its open side looks, and up
        float4 knots[7];                  // a receptor's balls, in its own space
        float4 buds[24];
        float4 lobes[14];                 // the antibody's, where they are now
        Sampler smooth;
    };
    static const float kMost = 0.26;

    struct Seen { float hit, near, gap; };
    static void ball(inout Seen s, float3 o, float3 r, float3 c, float size) {
        const float3 to = c - o;
        const float along = dot(to, r);
        const float miss = sqrt(max(dot(to, to) - along * along, 0.0)) - size;
        if (along < 0.05) return;
        if (miss < 0.0) s.hit = min(s.hit, along - 0.5 * size);
        else if (miss < s.gap) { s.gap = miss; s.near = along; }
    }
    static float size(Params p, float z) { return clamp(p.open * (1.0 - p.focus / max(z, 0.05)), -kMost, kMost); }

    // Below 0: nearer than what is sharp, above 0: further; as large as a point there gets.
    static float soft(Params p, float2 position) {
        const float k = p.wide / 4.0;
        const float3 r = toward(p.ahead + p.aside * (position.x * k) + p.above * (position.y * k));
        const float lean = dot(r, p.ahead);
        const float b = dot(p.eye, r), c = dot(p.eye, p.eye), off = sqrt(max(c - b * b, 0.0));
        float t = 1e5;                                            // the ball, or how near its edge the ray goes by
        if (b < 0.0) {
            if (off < 10.05) t = -b - sqrt(max(sq(10.05) - off * off, 0.0));
            else {                                              // over the horizon: what is there lies further and further off
                const float s = saturate((off - 10.05) / clamp(sqrt(c) - 10.05, 0.05, 2.5));
                t = -b + 3.0 * smoothstep(0.0, 0.2, s) + 1000.0 * smoothstep(0.1, 0.7, s);
            }
        }
        Seen s; s.hit = 1e5; s.near = 1e5; s.gap = 1.0;
        if (p.open > 0.03) {
            for (int i = 0; i < 60; ++i) {
                const float3 foot = p.feet[i].xyz, up = p.ups[i].xyz, side = p.sides[i].xyz;
                const float tall = p.feet[i].w;
                const float3 to = foot + 0.17 * up - p.eye;
                if (dot(to, to) - sq(dot(to, r)) > 0.075) continue;
                for (int j = 0; j < 7; ++j) ball(s, p.eye, r, foot + tall * (side * p.knots[j].x + up * p.knots[j].z), tall * p.knots[j].w);
            }
            for (int i = 0; i < 24; ++i) ball(s, p.eye, r, p.buds[i].xyz, p.buds[i].w);
        }
        for (int i = 0; i < 14; ++i) ball(s, p.eye, r, p.lobes[i].xyz, p.lobes[i].w);
        const float behind = size(p, t * lean);
        if (s.hit < t) return size(p, s.hit * lean);
        return s.near < t ? lerp(size(p, s.near * lean), behind, smoothstep(0.001, 0.010, s.gap)) : behind;
    }

    static float2 spiral(int i, int n, float turn) {
        const float a = 2.399963 * float(i) + turn;
        return sqrt((float(i) + 0.5) / float(n)) * float2(cos(a), sin(a));
    }

    static int passes(Params p, int2 extent, float step) { return 3; }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        if (pass.first) return float4(frame.load(at.pixel).rgb, soft(p, at.position));
        const float2 unit = float2(1.0, -1.0) / (at.step * float2(before.extent));
        const float4 here = before.load(at.pixel);
        const float own = here.a, most = min(kMost, 1.2 * p.open + 0.02);
        float spread = 0.0;                                       // how far something nearer reaches over this place
        for (int i = 0; i < 28; ++i) {
            const float2 o = most * spiral(i, 28, 0.7);
            const float c = -before.sample(p.smooth, at.uv + o * unit).a;
            if (c > length(o) * 0.95) spread = max(spread, c);
        }
        const float whole = max(abs(own), spread), radius = pass.last ? 0.24 * whole : whole;
        if (radius < 0.6 * at.step) return float4(here.rgb, pass.last ? frame.load(at.pixel).a : own);
        const int count = pass.last ? 16 : 48;
        float3 nearby = 0.0, behind = here.rgb * 0.05;
        float n = 0.0, m = 0.05, hits = 0.0;
        for (int i = 0; i < count; ++i) {
            const float2 o = radius * spiral(i, count, 0.0);
            const float d = length(o);
            const float4 s = before.sample(p.smooth, at.uv + o * unit);
            const float bright = 1.0 + 4.0 * sq(max(s.r, max(s.g, s.b)));   // lights open into discs
            if (s.a < -0.004 && s.a < own - 0.02) {
                const float reach = smoothstep(d * 0.8, d * 1.05 + 1e-5, -s.a + 0.5 * at.step);
                nearby += s.rgb * bright * reach;
                n += bright * reach;
                hits += reach;
            } else {
                const float reach = own < 0.0 ? 1.0 : smoothstep(d * 0.7, d * 1.05 + 1e-5, min(abs(s.a), own) + 0.5 * at.step);
                behind += s.rgb * bright * reach;
                m += bright * reach;
            }
        }
        behind /= m;
        const float cover = saturate(1.35 * hits / float(count));
        return float4(hits > 0.0 ? lerp(behind, nearby / max(n, 1e-5), cover) : behind, pass.last ? frame.load(at.pixel).a : own);
    }
};

// Light that spills from what is bright (as `Glow` of examples/growth, from the bright parts alone).
struct Spill : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;
        float amount, from;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            const float4 s = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            const float top = max(s.r, max(s.g, s.b));
            mean += 0.25 * (pass.first ? float4(s.rgb * smoothstep(p.from, 1.0, top), 1.0) : s);
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(1.0 - (1.0 - saturate(own.rgb)) * (1.0 - saturate(p.amount * mean.rgb)), own.a);
    }
};

// The print: darker corners, cool shadows, warm lights, and the grain of film.
struct Finish : IFrameEffect {
    struct Params {
        [Color] float3 shadow, sheen;
        float corners, grain, moment, dim;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float3 c = encoded(saturate(colour.rgb));
        const float luma = dot(c, float3(0.3, 0.59, 0.11));
        c = lerp(c, c * c * (3.0 - 2.0 * c), 0.75);
        c = saturate(lerp(dot(c, float3(0.3, 0.59, 0.11)), c, 1.14));
        c += (encoded(p.shadow) - 0.5) * 0.10 * (1.0 - smoothstep(0.0, 0.5, luma)) + (encoded(p.sheen) - 0.5) * 0.06 * smoothstep(0.5, 1.0, luma);
        c *= 1.0 - p.corners * smoothstep(3.2, 9.4, length(at.position * float2(0.92, 1.25)));
        const float2 cell = floor(at.position / 0.0105);
        const float speck = hash1(float3(cell, p.moment)) + hash1(float3(cell + 31.0, p.moment + 5.0)) - 1.0;
        c += p.grain * speck * (0.35 + 0.65 * (1.0 - luma)) * resolved(0.0105, at.step);
        return float4(linear(saturate(c)) * p.dim, colour.a);
    }
};
