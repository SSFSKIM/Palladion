import palladion.shader;

static float hashed(int2 c) {
    uint n = uint(c.x) * 1597334677u ^ uint(c.y) * 3812015801u;
    n = (n ^ (n >> 15)) * 2246822519u;
    n = (n ^ (n >> 13)) * 3266489917u;
    return float((n ^ (n >> 16)) & 0xffffffu) / 16777215.0;
}

static float field(float2 p) {
    const int2 c = int2(floor(p));
    const float2 t = smoothstep(0.0, 1.0, p - floor(p));
    return lerp(lerp(hashed(c), hashed(c + int2(1, 0)), t.x), lerp(hashed(c + int2(0, 1)), hashed(c + int2(1, 1)), t.x), t.y);
}

static float cloudy(float2 p) {
    float v = 0.0, a = 0.5;
    for (int k = 0; k < 5; ++k) {
        v += a * field(p);
        p = float2(1.6 * p.x + 1.2 * p.y, -1.2 * p.x + 1.6 * p.y) + 17.3;
        a *= 0.5;
    }
    return v;
}

// The evening over the harbour, on the inside of a ball: the sky across from the sunset, a line of towers in the haze, the water.
struct Evening : ISurfaceMaterial {
    struct Params {
        [Color] float3 zenith, high, lilac, rose, gold, haze, cloud, under, city, sea;
        float light;
        float hour;                              // seconds, for the wind on the water and the clouds
    };
    static const uint reads = 0;

    static float3 city(Params p, float round, float up, float fine, float3 sky) {
        float3 c = sky;
        if (up <= 0.0) return c;
        const float m0 = (round - 16.0) / 13.0, m1 = (round + 24.0) / 10.0;
        const float middle = exp(-m0 * m0) + 0.55 * exp(-m1 * m1);
        for (int row = 0; row < 3; ++row) {
            const float x = round / (0.62 * (1.0 - 0.18 * float(row))) + 31.7 * float(row);
            const int cell = int(floor(x));
            const float h = hashed(int2(cell, row + 3)), g = hashed(int2(cell, row + 40));
            float tall = (0.30 + 0.35 * h) + middle * (0.5 + 3.4 * h * h * (1.0 - 0.22 * float(row)));
            tall *= abs(x - float(cell) - 0.5) * 2.0 > 0.55 + 0.4 * g ? 0.62 : 1.0;
            if (up > tall) continue;
            c = lerp(p.city, p.haze, 0.62 - 0.17 * float(row) + 0.25 * exp(-up * 1.4));
            const float2 w = float2(x * 9.0, up * 11.0), in_window = abs(w - floor(w) - 0.5);
            const float lit = hashed(int2(floor(w)) + 911 * row);
            const float2 there = clamp((0.32 - in_window) / max(fine * float2(14.5, 11.0), 1e-3) + 0.5, 0.0, 1.0);
            if (lit > 0.90) c += float3(1.0, 0.62, 0.28) * 7.0 * (lit - 0.87) * there.x * there.y;
        }
        return c;
    }

    static Material eval(Params p, MaterialPoint at) {
        const float3 d = at.own / max(length(at.own), 1e-3);
        const float up = asin(clamp(d.z, -1.0, 1.0)) * 57.29578;                 // degrees over the horizon
        const float round = atan2(d.x, max(abs(d.y), 1e-4) * (d.y < 0.0 ? -1.0 : 1.0)) * 57.29578;  // 0 straight behind her
        const float fine = max(length(at.ownX), length(at.ownY)) * 57.29578;     // degrees a pixel
        float3 c = lerp(p.haze, p.gold, smoothstep(0.2, 5.5, up));
        c = lerp(c, p.rose, smoothstep(4.0, 11.0, up));
        c = lerp(c, p.lilac, smoothstep(9.0, 19.0, up));
        c = lerp(c, p.high, smoothstep(16.0, 30.0, up));
        c = lerp(c, p.zenith, smoothstep(26.0, 62.0, up));
        // long clouds, lit from below
        const float2 q = float2(round * 0.050 + 0.006 * p.hour, up * (0.34 - 0.0035 * clamp(up, 0.0, 40.0)));
        const float2 bent = q + float2(0.0, 0.7 * cloudy(q * 0.7 + 5.0));
        const float bank = cloudy(bent), below = cloudy(bent - float2(0.0, 0.10));
        const float thick = smoothstep(0.47, 0.74, bank) * smoothstep(2.0, 7.0, up);
        const float lit = saturate(0.55 + 4.5 * (bank - below));
        c = lerp(c, lerp(p.under, p.cloud, lit) * (0.75 + 0.35 * lit), 0.72 * thick);
        // the towers across the water, from four places in the pixel
        if (up > -0.1 && up < 9.0) {
            float3 sum = 0.0;
            for (int k = 0; k < 4; ++k) {
                const float2 off = (float2((k & 1) != 0 ? 0.375 : -0.125, (k & 2) != 0 ? 0.125 : -0.375) + ((k == 1 || k == 2) ? float2(0.0, 0.25) : float2(0.0, 0.0))) * fine;
                sum += 0.25 * city(p, round + off.x, up + off.y, fine, c);
            }
            c = sum;
        }
        // the water
        if (up < 0.0) {
            const float drop = max(-up, 0.12) / 57.29578;
            const float far = 62.0 / tan(drop);
            const float2 w = float2(round / 57.29578 * far, far);
            const float across = fine / 57.29578 * 62.0 / (sin(drop) * sin(drop));   // metres of water a pixel is deep
            const float a1 = saturate(1.6 - across / 30.0), a2 = saturate(1.5 - across / 12.0), a3 = saturate(1.4 - across / 4.5);
            const float ripple = a1 * (field((w + p.hour * float2(2.5, -3.0)) / float2(46.0, 30.0)) - 0.5) + 0.8 * a2 * (field((w + p.hour * float2(-1.6, -2.2)) / float2(17.0, 11.0) + 7.0) - 0.5) + 0.7 * a3 * (field((w + p.hour * float2(1.2, -1.4)) / float2(6.0, 3.8) + 3.0) - 0.5);
            const float3 mirrored = lerp(lerp(p.haze, p.gold, 0.35), lerp(p.sea, p.lilac, 0.25), smoothstep(0.3, 6.0, -up));
            c = lerp(mirrored, p.sea, smoothstep(3.0, 15.0, -up)) * (1.0 + 0.55 * ripple);
            c += p.rose * 0.35 * smoothstep(0.28, 0.62, ripple);
        }
        return metalRough(float3(0.0), 0.0, 1.0).emitting(c * p.light);
    }
};

// Light that spills from what is bright.
struct Spill : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;
        float amount;
        float above;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) mean += 0.25 * before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
        if (pass.first) mean.rgb = max(mean.rgb - p.above, 0.0);
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb, own.a);
    }
};

// The corners a little darker, and the picture's contrast and colour.
struct Grade : IFrameEffect {
    struct Params { float corners, contrast, colour; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float r = length(at.position * float2(0.75, 1.0));
        float3 e = encoded(saturate(colour.rgb));
        const float3 curve = e * e * (3.0 - 2.0 * e);
        e = lerp(e, curve, p.contrast);
        const float grey = dot(e, float3(0.3, 0.59, 0.11));
        e = saturate(lerp(float3(grey), e, p.colour));
        return float4(linear(e) * (1.0 - p.corners * smoothstep(2.6, 7.4, r)), colour.a);
    }
};
