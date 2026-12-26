import palladion.shader;

// The cabin is drawn over a blue far brighter than any light in it (scene.py, KEY), so what lies outside the window
// can be told from it to a hundredth of a pixel, and be drawn here: the Moon, the Earth, and the lens's focus on each.
static const float kKey = 95.65;
static const float kReach = 1.5867;  // of the Moon's map: 2 sin(105 deg / 2)

float4 cabin(float4 c) {  // its light, and how much of the pixel it covers
    const float own = min(c.g * c.g / max(c.r, 1e-4), 1.3 * c.g), excess = c.b - own;
    if (excess < 0.25) return float4(c.r, c.g, min(c.b, 1.5 * own + 0.003), 1.0);  // a trace of the blue beyond is no light of the cabin
    return float4(c.r, c.g, own, 1.0 - saturate(excess / kKey));
}

// Puts the cabin out of focus, its edges too.
struct Soft : IFrameFilter {
    struct Params { [Range(0, 0.25)] float radius; };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float r = p.radius / at.step;
        if (r < 0.35) return cabin(frame.load(int2(0)));
        float4 sum = 0.0;
        const int n = 72;
        for (int k = 0; k < 72; ++k) {
            const float a = 2.39996323 * k, d = r * sqrt((k + 0.5) / n);
            sum += cabin(frame.load(int2(round(float2(cos(a), sin(a)) * d))));
        }
        return sum / n;
    }
};

struct Outside : IFrameEffect {
    struct Params {
        Tex2D moon;
        Tex2D relief;
        Tex2D earth;
        Sampler smooth;
        float2 moonAt;
        float moonSize;
        float2 turn;      // how far the ground has turned under us, about x and y
        float2 earthAt;
        float earthSize;
        [Range(0, 0.25)] float radius;
        float gain;
        float earthGain;
    };
    static float3 turned(float2 t, float3 v) {
        const float cx = cos(t.x), sx = sin(t.x), cy = cos(t.y), sy = sin(t.y);
        v = float3(v.x, cx * v.y - sx * v.z, sx * v.y + cx * v.z);
        return float3(cy * v.x + sy * v.z, v.y, -sy * v.x + cy * v.z);
    }
    static float2 map(float3 n) {
        const float2 q = n.xy * sqrt(2.0 / (1.0 + max(n.z, -0.9))) / kReach;
        return float2(0.5 + 0.5 * q.x, 0.5 - 0.5 * q.y);
    }
    static float3 light(Params p, float2 pos) {
        const float2 q = (pos - p.moonAt) / p.moonSize;
        const float r = length(q);
        float edge = 1.0;
        if (abs(r - 1.0) < 0.012) {  // mountains on the horizon
            edge = 0.0;
            for (int k = -6; k <= 6; ++k) {
                const float a = 0.013 * k;
                const float2 h = p.relief.SampleLevel(p.smooth, map(turned(p.turn, float3(q / r * cos(a), sin(a)))), 0.0).xy;
                edge = max(edge, (1.0 + 1.25 * (h.x * 20.0 - 10.0) / 1737.4) * cos(a));
            }
        }
        if (r < edge) {
            const float2 on = q * min(1.0, 0.9995 / max(r, 1e-4));
            return p.gain * linear(p.moon.SampleLevel(p.smooth, map(turned(p.turn, float3(on, sqrt(max(0.0, 1.0 - dot(on, on)))))), 0.0).rgb);
        }
        const float2 e = (pos - p.earthAt) / p.earthSize / 1.12;
        if (max(abs(e.x), abs(e.y)) < 0.995) return p.earthGain * linear(p.earth.SampleLevel(p.smooth, float2(0.5 + 0.5 * e.x, 0.5 - 0.5 * e.y), 0.0).rgb);
        return float3(0.0);
    }
    static float4 eval(Params p, FramePoint at, float4 near, uint seed) {
        if (near.a > 0.9995) return float4(near.rgb, 1.0);
        float3 sum = 0.0;
        float n = 16.0;
        if (p.radius < 0.3 * at.step) {
            for (int k = 0; k < 16; ++k) sum += light(p, at.position + at.step * (float2(k % 4, k / 4) - 1.5) / 4.0);
        } else {
            n = 96.0;
            for (int k = 0; k < 96; ++k) {
                const float a = 2.39996323 * k, d = sqrt((k + 0.5) / n) * (p.radius + 0.5 * at.step);
                sum += light(p, at.position + d * float2(cos(a), sin(a)));
            }
        }
        float3 far = sum / n;
        far = far / (1.0 + 0.18 * max(far.r, max(far.g, far.b)));
        return float4(near.rgb + (1.0 - near.a) * far, 1.0);
    }
};

// Light that spills from what is bright, in the lens and in the film.
struct Glow : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 4.0)] float radius; float amount; [Color] float3 tint; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) mean += 0.25 * before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * p.tint * mean.rgb, own.a);
    }
};

struct Finish : IFrameEffect {
    struct Params { float shut; float dark; float grain; float frame; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float3 c = colour.rgb * (1.0 - p.dark * smoothstep(4.0, 9.0, length(at.position * float2(1.0, 1.15))));
        c = max(encoded(c * p.shut), 0.0);
        c = lerp(c, c * c * (3.0 - 2.0 * c), 0.22);
        const float lum = dot(c, float3(0.3, 0.59, 0.11));
        const int2 cell = int2(floor(at.position / 0.0074));
        const float g = random(seed, 0, int3(cell, int(p.frame))) + random(seed, 1, int3(cell, int(p.frame))) - 1.0;
        c += p.grain * g * (0.35 + 0.65 * (1.0 - lum));
        return float4(linear(saturate(c + 0.006)), 1.0);
    }
};

// Her hair: what light each place of a strand sends was worked out with the strands (make/hair.py) and lies in u and v.
struct Hair : ISurfaceMaterial {
    struct Params { [Color] float3 shine; [Color] float3 lamp; [Color] float3 root; float bright; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float2 u = max(at.uv, 0.0);
        return metalRough(p.root, 0.0, 0.7).emitting(p.bright * (u.x * 2.0 * p.shine + u.y * 0.26 * p.lamp));
    }
};

// Painted metal that hands have been on for a while: a little cloudy, a little duller here and there, worn at its edges.
float hash(int3 c) {
    uint h = uint(c.x) * 0x8da6b343u ^ uint(c.y) * 0xd8163841u ^ uint(c.z) * 0xcb1ab31fu;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return float(h & 0xffffffu) / 16777216.0;
}
float field(float3 p) {
    const int3 c = int3(floor(p));
    const float3 t = smoothstep(0.0, 1.0, p - floor(p));
    float v = 0.0;
    for (int k = 0; k < 8; ++k) {
        const int3 d = int3(k & 1, (k >> 1) & 1, k >> 2);
        v += hash(c + d) * (d.x != 0 ? t.x : 1.0 - t.x) * (d.y != 0 ? t.y : 1.0 - t.y) * (d.z != 0 ? t.z : 1.0 - t.z);
    }
    return v;
}

// The suit: a coarse weave that has been washed often, its light catching on small creases.
struct Cloth : ISurfaceMaterial {
    struct Params { [Color] float3 dye; float rough; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 o = at.own;
        const float worn = field(o * 38.0) * 0.6 + field(o * 95.0) * 0.4;
        const float seen = resolved(0.0016, max(length(at.ownX), length(at.ownY)));
        const float thread = lerp(0.5, field(o * float3(900.0, 900.0, 520.0)), seen);
        const float e = 0.0018;
        const float3 slope = float3(field((o + float3(e, 0, 0)) * 190.0) - field((o - float3(e, 0, 0)) * 190.0),
                                    field((o + float3(0, e, 0)) * 190.0) - field((o - float3(0, e, 0)) * 190.0),
                                    field((o + float3(0, 0, e)) * 190.0) - field((o - float3(0, 0, e)) * 190.0));
        const float3 n = normalize(at.normal - 0.16 * slope);
        return metalRough(p.dye * (0.72 + 0.40 * worn) * (0.70 + 0.60 * thread), 0.0, p.rough).withNormal(n);
    }
};

struct Painted : ISurfaceMaterial {
    struct Params { [Color] float3 paint; float rough; float wear; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 o = at.own;
        const float wide = field(o * 23.0) * 0.6 + field(o * 61.0) * 0.4, fine = field(o * float3(900.0, 300.0, 260.0));
        const float streak = pow(field(o * float3(140.0, 60.0, 900.0) + 7.0) * field(o * 45.0 + 3.0), 3.0);
        const float3 c = p.paint * (0.89 + 0.18 * wide + 0.06 * (fine - 0.5)) * (1.0 - p.wear * streak);
        return metalRough(c, 0.0, saturate(p.rough + 0.28 * (wide - 0.5)));
    }
};
