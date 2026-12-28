import palladion.shader;

// Hair, grass and leaves: light that falls on them, and the sun that comes through them from behind.
struct Hair : IPaintedSurface {
    struct Params {
        [Color] float3 tint;
        float deep;     // how dark the roots are, 0 black
        float through;  // how much of the sun comes through
        float gloss;
    };
    static const uint reads = 0;
    static const uint lamps = 2;  // the sun, and the soft lamp on the face
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float up = saturate(at.own.z);
        const float3 c = p.tint * lerp(p.deep, 1.0, smoothstep(0.0, 0.75, up));
        const float side = dot(at.normal, normalize(light.lamps[0].toLamp));
        const float wrap = saturate((side + 0.35) / 1.35), back = saturate(0.35 - side) * up;
        const float sun = light.lamps[0].arrives.value;
        const float3 beam = light.lamps[0].light;
        const float3 warm = c * (0.35 + 0.65 * c / max(max(c.r, max(c.g, c.b)), 1e-4));
        float3 sent = c * beam * sun * wrap * 0.85;
        sent += warm * beam * sun * back * p.through;
        const float soft = saturate((dot(at.normal, normalize(light.lamps[1].toLamp)) + 0.45) / 1.45);
        sent += c * light.lamps[1].light * light.lamps[1].arrives.value * soft;
        sent += c * light.around * lerp(0.45, 1.0, light.open.value) * lerp(0.6, 1.0, up);
        sent += beam * sun * p.gloss * pow(up, 3.0) * saturate(1.0 - abs(side)) * 0.06;
        return asLight(sent);
    }
};

// An eye: a dark pupil in a ringed iris on a warm white, looking along -y.
struct Eye : ISurfaceMaterial {
    struct Params { [Color] float3 iris, rim, white; [Range(0.05, 0.9)] float pupil; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float3 d = normalize(at.own);
        const float a = acos(clamp(-d.y, -1.0, 1.0));
        const float w = max(length(at.ownX), length(at.ownY)) + 1e-5;
        const float turn = atan2(d.z, d.x);
        const float rays = 0.5 + 0.5 * sin(turn * 23.0 + 3.0 * sin(turn * 7.0));
        const float big = 0.62, r = a / big;
        float3 c = lerp(p.iris * (0.75 + 0.5 * rays), p.rim, smoothstep(0.55, 1.0, r));
        c = lerp(c, p.iris * 1.9, smoothstep(0.15, -0.9, d.z / max(sin(a), 1e-3)) * (1.0 - smoothstep(0.7, 0.95, r)) * 0.6);
        c = lerp(float3(0.004, 0.003, 0.004), c, saturate(0.5 + (a - p.pupil * big) / w * 0.6));
        const float3 white = p.white * lerp(1.0, 0.55, smoothstep(0.7, 1.5, a));
        c = lerp(c, white, saturate(0.5 + (a - big) / w * 0.35));
        return metalRough(c, 0.0, 0.08);
    }
};

// Down: the threads of a seed, white against the light and lit through.
struct Down : IPaintedSurface {
    struct Params { float shine; };
    static const uint reads = kReadsColor;
    static const uint lamps = 2;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float side = dot(at.normal, normalize(light.lamps[0].toLamp));
        const float sun = lerp(0.25, 1.0, light.lamps[0].arrives.value);
        float3 sent = at.color.rgb * light.lamps[0].light * sun * (0.30 + 0.42 * saturate(-side) + 0.18 * saturate(side)) * p.shine;
        sent += at.color.rgb * (light.lamps[1].light * 0.28 + light.around * 0.6);
        return asLight(sent);
    }
};
