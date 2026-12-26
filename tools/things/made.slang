import palladion.shader;

// A hair of a coat until the engine has a light for hair: lit half by its own round and half by the skin it stands on, so that the coat has
// the body's light and shade; darker at its root, where others stand before it. Colours are linear.
struct Hair : ISurfaceMaterial {
    struct Params { float3 root, tip, skin; float rough, own; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float t = saturate(at.own.z);
        const float3 c = lerp(p.root * lerp(0.45, 1.0, smoothstep(0.0, 0.55, t)), p.tip, smoothstep(0.5, 1.0, t));
        return metalRough(c, 0.0, p.rough).withNormal(normalize(lerp(p.skin, at.normal, p.own)));
    }
};

// A stand-in for C5's light inside things, for the eye to judge by: by colour, the further light goes in the further round a lamp's light
// reaches, and the less a shadow's edge and a small pit show; and a clear wet skin over it.
struct Juicy : IPaintedSurface {
    struct Params {
        [Color] Tex2D colour; Sampler s;
        float3 far; float rough, shine;
    };
    static const uint reads = kReadsUv;
    static const uint lamps = 3;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float3 c = at.sample(p.colour, p.s).xyz;
        const float rough = p.rough;
        float3 sum = light.around + light.rest, glint = 0.0;
        [ForceUnroll] for (int k = 0; k < 3; ++k) {
            const ArrivingLamp l = light.lamps[k];
            const float open = l.arrives.value, facing = dot(at.normal, l.toLamp);
            const float3 round = saturate((facing + p.far) / (1.0 + p.far));
            sum += l.light * round * lerp(float3(open), float3(1.0), 0.5 * p.far * saturate(0.5 + facing));
            const float3 h = normalize(l.toLamp + at.toEye);
            const float a = max(rough * rough, 0.02), nh = saturate(dot(at.normal, h)), d = nh * nh * (a * a - 1.0) + 1.0;
            const float f = 0.04 + 0.96 * pow(1.0 - saturate(dot(h, at.toEye)), 5.0);
            glint += p.shine * l.light * open * saturate(facing) * (a * a / (3.14159 * d * d)) * f * 0.25 / max(saturate(dot(at.normal, at.toEye)) * 0.6 + 0.4, 0.1) * 3.14159;
        }
        return asLight(c * sum + glint);
    }
};

// A feather or a scale that wears the piece of the skin's picture it lies on, so the pattern stays; its own are the shaft, the barbs and the rim.
struct Leaf : ISurfaceMaterial {
    struct Params {
        [Color] Tex2D colour; Sampler s;
        float2 at0, along, across; float3 skin; float rough, deep, own;
    };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float t = at.own.z, y = at.own.y;
        MaterialPoint q = at;
        q.uv = p.at0 + p.along * t - p.across * y;
        q.uvX = p.along * at.ownX.z - p.across * at.ownX.y;
        q.uvY = p.along * at.ownY.z - p.across * at.ownY.y;
        float3 c = pow(max(q.sample(p.colour, p.s).xyz, 0.0), p.deep);
        const float seen = resolved(0.05, max(length(at.ownX), length(at.ownY)));
        const float barb = sin(125.0 * (t - 0.8 * abs(y)));
        c *= lerp(1.0, 0.88 + 0.12 * barb, seen) * lerp(0.6, 1.0, smoothstep(0.0, 0.45, t)) * (1.0 - 0.25 * seen * (1.0 - smoothstep(0.0, 0.03, abs(y))));
        return metalRough(c, 0.0, p.rough).withNormal(normalize(lerp(p.skin, at.normal, p.own)));
    }
};
