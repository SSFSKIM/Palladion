import palladion.shader;

float hash1(int2 c) { return random(7u, 3, int3(c, 0)); }
float soft(float2 p) {
    const int2 c = int2(floor(p));
    const float2 f = frac(p), t = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(hash1(c), hash1(c + int2(1, 0)), t.x), lerp(hash1(c + int2(0, 1)), hash1(c + int2(1, 1)), t.x), t.y);
}
float cloudy(float2 p) {
    float sum = 0.0, much = 0.5;
    for (int i = 0; i < 5; ++i) { sum += much * soft(p); p = 2.03 * p + float2(17.1, 9.2); much *= 0.5; }
    return sum;
}

// The evening sky, seen from the middle of a very large ball.
struct Sky : ISurfaceMaterial {
    struct Params {
        float3 sun;
        [Color] float3 high;
        [Color] float3 middle;
        [Color] float3 low;
        [Color] float3 gold;
        [Color] float3 rose;
        float power;
        float drift;
    };
    static const uint reads = 0;
    static float3 colour(Params p, float3 d) {
        const float up = max(d.z, 0.0);
        const float near = max(saturate(dot(d, p.sun)), 0.0001);
        float3 c = lerp(p.low, p.middle, smoothstep(0.0, 0.15, up));
        c = lerp(c, p.high, smoothstep(0.12, 0.40, up));
        c = lerp(c, p.gold * 1.35, 0.65 * pow(near, 22.0));
        // long clouds near the horizon, broken ones higher; the side to the sun burns, the other is rose
        const float2 q = float2(atan2(d.x, d.y) * 5.0, 26.0 * up / (1.0 + 2.5 * up));
        const float veil = cloudy(q * float2(0.9, 1.0) + float2(p.drift * 4.0, 3.0));
        const float under = cloudy(q * float2(0.9, 1.0) + float2(p.drift * 4.0 + 0.10, 2.80));
        const float cloud = smoothstep(0.47, 0.66, veil) * smoothstep(0.015, 0.07, up);
        const float lit = saturate(0.55 + 3.2 * (veil - under));
        float3 body = lerp(p.rose * 0.80, float3(1.0, 0.90, 0.78) * 1.15, lit);
        body = lerp(body, p.gold * 1.9, pow(near, 9.0));
        c = lerp(c, body, 0.80 * cloud);
        c += float3(1.0, 0.60, 0.22) * (0.60 * pow(near, 60.0) + 1.6 * pow(near, 420.0)) + float3(1.0, 0.80, 0.45) * 6.0 * pow(near, 2600.0);
        c += float3(1.0, 0.86, 0.62) * 22.0 * smoothstep(0.99980, 0.99990, near);
        return c;
    }
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(float3(0.0), 0.0, 1.0).emitting(colour(p, at.position / max(length(at.position), 1.0)) * p.power);
    }
};

// Meadow and hills: fields and patches of grass, a river, lost in the evening haze with distance.
struct Land : ISurfaceMaterial {
    struct Params {
        float3 eye;
        float3 sun;
        [Color] float3 dark;
        [Color] float3 bright;
        [Color] float3 dry;
        [Color] float3 haze;
        [Color] float3 gold;
        [Color] float3 water;
        float far;
        float power;
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float2 xy = at.position.xy;
        const float3 way = at.position - p.eye;
        const float d = max(length(way), 0.01);
        const float fog = 1.0 - exp(-max(d - 14.0, 0.0) / p.far);
        const float wide = cloudy(xy * 0.045), close = cloudy(xy * 0.6 + 31.0);
        float3 c = lerp(p.dark, p.bright, smoothstep(0.3, 0.7, wide));
        // fields: leaning cells, each of one crop, with a dark hedge between two
        const float2 bent = float2(xy.x + 0.35 * xy.y + 9.0 * soft(xy * 0.03), xy.y - 0.2 * xy.x + 9.0 * soft(xy * 0.03 + 40.0)) / float2(26.0, 34.0);
        const float2 cell = floor(bent), inside = abs(frac(bent) - 0.5);
        const float crop = hash1(int2(cell));
        const float3 field = lerp(lerp(p.bright, p.dry, smoothstep(0.35, 0.95, crop)), p.dark, smoothstep(0.35, 0.0, crop) * 0.6);
        const float away = smoothstep(45.0, 80.0, d) * smoothstep(0.35, 0.55, cloudy(xy * 0.012 + 7.0) + 0.1);
        c = lerp(c, field * (0.92 + 0.12 * sin(bent.x * 60.0 + 9.0 * crop) * smoothstep(260.0, 90.0, d)), away);
        c = lerp(c, p.dark * 0.55, away * smoothstep(0.455, 0.485, max(inside.x, inside.y)));
        c *= 0.75 + 0.5 * close;
        const float stream = 18.0 * sin(0.028 * xy.y) + 9.0 * sin(0.061 * xy.y + 1.0) + 14.0;
        const float river = smoothstep(4.6, 3.8, abs(xy.x - stream)) * smoothstep(38.0, 50.0, xy.y);
        const float toward = pow(max(saturate(dot(way / d, p.sun)), 0.0001), 5.0);
        const float3 air = lerp(p.haze, p.gold, 0.6 * toward);
        // still water: the sky's blue, the sun's gold towards it, and glints that run across
        const float bank = smoothstep(6.2, 4.4, abs(xy.x - stream)) * smoothstep(38.0, 50.0, xy.y);
        c = lerp(c, p.dark * 0.45, bank * 0.8);
        c = lerp(c, float3(0.01), river);
        const float lines_ = soft(float2(xy.x * 0.55, xy.y * 2.6)) * 0.6 + soft(float2(xy.x * 1.7, xy.y * 7.0) + 13.0) * 0.4;
        const float wet = lerp(0.5, smoothstep(0.35, 0.75, lines_), smoothstep(330.0, 120.0, d));
        const float3 mirror = lerp(float3(0.16, 0.36, 0.55), p.water * 1.6, saturate(0.10 + 1.15 * toward)) * (0.55 + 0.75 * wet);
        return metalRough(c * (1.0 - fog), 0.0, 0.9).emitting((air * fog + mirror * river * (1.0 - 0.7 * fog)) * p.power);
    }
};

// Light that spills from what is brighter than most.
struct Bloom : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;
        float amount;
        float from;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 9) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 s = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) s.rgb *= smoothstep(p.from, 1.0, max(s.r, max(s.g, s.b)));
            mean += 0.25 * s;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb * (1.0 - 0.6 * saturate(own.rgb)), own.a);
    }
};

// The low sun's rays: what is bright, drawn out away from the sun; what stands before it leaves its shade in them.
struct Rays : IFramePasses {
    struct Params {
        float amount;
        float sun_x;
        float sun_y;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 3; }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 way = float2(p.sun_x - at.position.x, at.position.y - p.sun_y) / float2(14.2222, 8.0);  // to the sun, in shares of the picture
        const float reach = pass.first ? 0.60 : pass.last ? 0.010 : 0.075;
        float3 sum = 0.0;
        for (int k = 0; k < 8; ++k) {
            const float2 uv = saturate(at.uv + way * reach * (float(k) + 0.5) / 8.0);
            float3 s = before.sample(p.smooth, uv).rgb;
            if (pass.first) {
                const float2 off = (uv - at.uv - way) * float2(14.2222, 8.0);
                s *= smoothstep(0.45, 0.95, max(s.r, s.g)) * exp(-0.10 * dot(off, off));
            }
            sum += 0.125 * s;
        }
        if (!pass.last) return float4(sum, 1.0);
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * sum * (1.0 - 0.55 * saturate(own.rgb)), own.a);
    }
};

// The last touch: darker corners, a cooler shadow, a warmer light.
struct Grade : IFrameEffect {
    struct Params {
        float corners;
        [Color] float3 shade;
        float warmth;
        float punch;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float3 c = encoded(saturate(colour.rgb));
        const float l = dot(c, float3(0.3, 0.59, 0.11));
        c = lerp(c, c * lerp(encoded(p.shade) * 1.6, float3(1.0), smoothstep(0.0, 0.5, l)), p.warmth);
        const float3 s = c * c * (3.0 - 2.0 * c);
        c = lerp(c, s, p.punch);
        const float grey = dot(c, float3(0.3, 0.59, 0.11));
        c = saturate(grey + (c - grey) * (1.0 + 0.30 * p.punch));
        const float2 q = at.position / float2(7.1, 4.0);
        c *= 1.0 - p.corners * smoothstep(0.5, 1.9, dot(q, q)) * (1.0 - smoothstep(0.62, 0.95, l));
        return float4(linear(saturate(c)), colour.a);
    }
};
