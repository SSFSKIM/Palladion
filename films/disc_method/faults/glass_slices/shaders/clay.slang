import palladion.shader;

// Clay as a wheel leaves it: rings that rise a little with the turn, streaks of slip, and paler where it is cut.
float smoothNoise(float3 p, uint seed) {
    const float3 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f);
    float sum = 0.0;
    for (int k = 0; k < 8; ++k) {
        const int3 c = int3(k & 1, (k >> 1) & 1, (k >> 2) & 1);
        const float3 w = lerp(1.0 - u, u, float3(c));
        sum += w.x * w.y * w.z * random(seed, 0, int3(i) + c);
    }
    return sum;
}

struct Clay : ISurfaceMaterial {
    struct Params {
        [Color] float3 body, slip, cut;
        [Range(0, 1)] float wet;      // 1 on the wheel, 0 out of the kiln
        [Range(0, 1)] float rings;    // how deep the fingers left their marks
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 o = at.own;
        const float2 out2 = o.xy / max(length(o.xy), 1e-4);
        const float turn = atan2(o.y, o.x) / 6.2831853;
        const float3 own = normalize(cross(at.ownX, at.ownY));
        const float sideways = abs(dot(own, float3(-out2.y, out2.x, 0)));
        // A cut face looks along the turn; everything the wheel made looks away from the axis, up or down.
        const float isCut = smoothstep(0.90, 0.97, sideways);
        const float seen = resolved(0.55, max(length(at.ownX), length(at.ownY)));
        const float spiral = o.z / 0.55 + turn + 0.35 * smoothNoise(float3(out2 * 1.3, o.z * 0.5), 3);
        const float wave = 6.2831853 * spiral;
        const float ring = 0.5 + 0.5 * sin(wave);
        const float grain = smoothNoise(float3(o.xy, o.z * 7.0) * 1.1, 5);
        const float streak = smoothNoise(float3(out2 * 3.0, o.z * 1.6 + turn * 2.0), 9);
        const float fine = smoothNoise(o * 9.0, 11);
        const float slip = saturate(smoothstep(0.48, 0.8, streak) * 0.75 + 0.35 * (ring - 0.5) * p.rings);
        float3 skin = lerp(p.body, p.slip, slip) * (0.86 + 0.2 * grain + 0.1 * (fine - 0.5));
        const float3 raw = p.cut * (0.93 + 0.14 * (smoothNoise(o * 6.0, 21) - 0.5));
        const float3 colour = lerp(skin, raw, isCut);
        const float dull = lerp(0.78, 0.30 + 0.22 * grain + 0.10 * slip, p.wet);
        // The groove leans the normal up and down along the axis.
        const float3 bent = normalize(at.normal + float3(0, 0, 1) * (cos(wave) * 0.11 * p.rings * seen * (1.0 - isCut)));
        return metalRough(colour, 0.0, lerp(dull, 0.85, isCut)).withNormal(bent);
    }
};

// The wheel head: worn metal with fine rings, and slip drying round the foot of the pot.
struct WheelHead : ISurfaceMaterial {
    struct Params {
        [Color] float3 metal, slip;
        [Range(0, 40)] float pot;     // the radius of the foot that stands on it
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 o = at.position;
        const float3 q = at.own;
        const float r = length(o.xy);
        const float2 way = q.xy / max(length(q.xy), 1e-4);
        const float ragged = smoothNoise(float3(way * 2.2, r * 0.35), 31), fine = smoothNoise(float3(way * 9.0, r * 2.2), 33);
        const float coat = smoothstep(0.0, 1.0, (p.pot + 2.0 + 5.5 * ragged + 1.2 * fine - r) / 3.2);
        const float wet = coat;
        const float seen = resolved(0.5, at.pixel);
        const float groove = 6.2831853 * r / 0.5;
        const float2 out2 = o.xy / max(r, 1e-4);
        const float3 bent = normalize(at.normal + float3(out2, 0) * cos(groove + 5.0 * coat * fine) * lerp(0.035, 0.09, wet) * seen);
        const float3 metal = p.metal * (0.85 + 0.25 * smoothNoise(float3(way * 5.0, r * 3.0), 41));
        return metalRough(lerp(metal, p.slip * (0.8 + 0.35 * fine), wet), lerp(0.75, 0.0, wet), lerp(0.38, 0.34, wet)).withNormal(bent);
    }
};

// A picture that shines by itself: the room behind, out of focus.
struct Backdrop : ISurfaceMaterial {
    struct Params {
        Tex2D picture;
        Sampler smooth;
        [Range(0, 50)] float light;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 room = at.sample(p.picture, p.smooth).rgb;
        return metalRough(float3(0), 0.0, 1.0).emitting(room * (0.55 + 9.0 * pow(dot(room, float3(0.3, 0.6, 0.1)), 3.0)) * p.light);
    }
};
