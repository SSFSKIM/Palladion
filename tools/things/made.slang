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

// The same hair in the light of lamps that the scene names: what goes round among the hairs falls as on the body, and each hair by itself has a pale line
// of the lamp where it leans rightly, a second one in its own colour, wider and nearer to its root, and lets light through that comes from behind.
// The mesh's u runs along the hair.
struct Fur : IPaintedSurface {
    struct Params { float3 root, tip, skin; float gloss, through; };
    static const uint reads = kReadsUv;
    static const uint lamps = 3;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float t = saturate(at.own.z);
        const float3 c = lerp(p.root * lerp(0.45, 1.0, smoothstep(0.0, 0.55, t)), p.tip, smoothstep(0.5, 1.0, t)), clear = sqrt(max(c, 0.0));
        const float3 T = at.tangent.xyz / max(length(at.tangent.xyz), 1e-6);
        float3 sum = c * (light.around + light.rest);
        [ForceUnroll] for (int k = 0; k < 3; ++k) {
            const ArrivingLamp l = light.lamps[k];
            const float3 both = l.toLamp + at.toEye, h = both / max(length(both), 1e-6);
            const float th = dot(T, h), tl = dot(T, l.toLamp), tv = dot(T, at.toEye);
            const float side = sqrt(saturate(1.0 - tl * tl)), body = dot(p.skin, l.toLamp);
            const float3 over = l.toLamp - T * tl, back = at.toEye - T * tv;
            const float behind = saturate(-dot(over, back) / max(length(over) * length(back), 1e-3));
            const float u = (th - 0.10) / 0.10, v = (th + 0.13) / 0.22, first = exp(-u * u), second = exp(-v * v), b2 = behind * behind;
            const float3 round = c * saturate((body + 0.35) / 1.35) * lerp(1.0, side, 0.5);
            const float open = saturate((body + 0.5) / 0.7);
            sum += l.light * l.arrives.value * (round + open * p.gloss * side * (0.10 * first + 0.45 * clear * second) + p.through * side * clear * b2 * b2 * b2);
        }
        return asLight(sum);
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

// The ground of a close shot, as a lens draws it: a wood or a stone that goes out of focus before and behind the thing, and behind it over into the
// picture of the room, whose foot it wears upside down, so that no edge shows. `focus`: how far from the eye it is sharp; `soft`: the lens's opening.
struct Ground : IPaintedSurface {
    struct Params {
        [Color] Tex2D wood; [Color] Tex2D room; Sampler s;
        float size, gain, dye, focus, soft, ends, wall, wide, rough; float2 way; float3 plain;
    };
    static const uint reads = 0u;
    static const uint lamps = 3;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float2x2 turn = float2x2(p.way.x, p.way.y, -p.way.y, p.way.x);  // the room stands square to the camera
        const float2 q = mul(turn, at.position.xy), qx = mul(turn, at.positionX.xy), qy = mul(turn, at.positionY.xy);
        const float away = at.frame * 2.8356;  // the picture is 20 degrees high
        const float blur = p.soft * abs(away - p.focus) / max(p.focus, 1e-3);
        MaterialPoint w = at;
        w.uv = 1.0 - abs(1.0 - 2.0 * frac(q / (2.0 * p.size)));  // laid mirrored beside itself, so no seam shows
        const float lx = max(length(qx), 1e-6), ly = max(length(qy), 1e-6);
        w.uvX = qx * sqrt(1.0 + (blur / lx) * (blur / lx)) / p.size;
        w.uvY = qy * sqrt(1.0 + (blur / ly) * (blur / ly)) / p.size;
        float3 c = w.sample(p.wood, p.s).xyz;
        c = p.plain.x > 0.0 ? p.plain : p.gain * lerp(float3(dot(c, float3(0.21, 0.72, 0.07))), c, p.dye);
        MaterialPoint r = at;
        r.uv = float2(0.5 + q.x / p.wide, 0.02 + max(p.wall - q.y, 0.0) / (p.wide * 0.5625));
        r.uvX = qx / p.wide; r.uvY = qy / p.wide;
        const float3 beyond = p.plain.x > 0.0 ? p.plain * 0.06 : 0.8 * r.sample(p.room, p.s).xyz;
        const float t = smoothstep(p.ends, p.wall * 0.92, q.y);
        float3 sum = c * (light.around + light.rest);
        [ForceUnroll] for (int k = 0; k < 3; ++k) {
            const ArrivingLamp l = light.lamps[k];
            const float3 both = l.toLamp + at.toEye, h = both / max(length(both), 1e-6);
            const float face = saturate(dot(at.normal, l.toLamp)), nh = saturate(dot(at.normal, h)), a = p.rough * p.rough, d = nh * nh * (a * a - 1.0) + 1.0;
            const float g = 1.0 - saturate(dot(h, at.toEye)), g2 = g * g, f = 0.04 + 0.96 * g2 * g2 * g;
            sum += l.light * l.arrives.value * face * (c + a * a / (d * d) * f * 0.25 / max(face * 0.5 + 0.5 * saturate(dot(at.normal, at.toEye)), 0.05));
        }
        return asLight(lerp(sum, 3.14159 * beyond, t));  // what glows by itself is told as a white surface's light is
    }
};
