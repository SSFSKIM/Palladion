import palladion.shader;

// What the pot holds, cut into plates: deep in the middle, light gathered at the rim and on the side away from the lamp,
// as in a thick piece of coloured glass. It is opaque, so that what stands in front always reads as in front.
struct Water : ISurfaceMaterial {
    struct Params {
        [Color] float3 deep, body, edge;
        float3 toLamp;
        [Range(0, 4)] float glow;      // the light it gathers
        [Range(1, 4000)] float stretches;
        float first, whole;
        [Range(0, 1)] float stripe;    // how much paler every other plate is
        [Range(0, 1)] float dim;       // 1 as it is, 0 nearly dark
        float lean;                    // how far its axis has been turned from upright about y, as an angle
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        // uv.y runs along the profile of the whole stack: near face, rim, far face, seam; four stretches a plate.
        // A whole body (`whole` stretches of its wall between two faces) has none of the rims.
        const float s = at.uv.y * p.stretches, part = p.whole > 0.5 ? (s < 1.0 ? s : s > p.whole + 1.0 ? s - p.whole + 1.0 : 1.5)
                                                                    : s - 4.0 * floor((s + 1e-4) / 4.0);
        const float cap = (part < 1.0 || (part > 2.0 && part < 3.0)) ? 1.0 : 0.0;  // the fourth: a ring's inner wall
        const float r = saturate(part < 1.0 ? part : part > 2.0 ? 3.0 - part : 1.0);
        const float tall = saturate(part - 1.0);
        // The engine shades the corners of a folded profile round; these are sharp. A face has its triangle's direction,
        // a rim the one it has without the part along the axis.
        const float2 away2 = at.own.xy / max(length(at.own.xy), 1e-6);
        float3 out3 = float3(away2.x * cos(p.lean), away2.y, -away2.x * sin(p.lean));
        out3 = dot(out3, at.toEye) < 0.0 ? -out3 : out3;
        const float3 sharp = cap > 0.5 ? at.flatNormal : p.whole > 0.5 ? at.normal : out3;
        const float facing = saturate(dot(sharp, at.toEye));
        const float fresnel = pow(1.0 - facing, 3.0);
        const float away = saturate(dot(sharp, -normalize(p.toLamp)) * 0.7 + 0.35);
        const float rim = smoothstep(0.80, 1.0, r) * cap;
        const float side = (1.0 - cap);
        const float odd = fmod(floor((s + 1e-4) / 4.0) + p.first, 2.0) * p.stripe;
        float3 colour = lerp(lerp(p.body, lerp(p.body, float3(1.0), 0.5), odd), p.deep, cap * (0.55 - 0.45 * r) + side * 0.25);
        const float3 light = p.edge * p.glow * (0.03 * cap + 0.30 * rim * rim + side * (0.03 + 0.40 * away * away + 0.30 * pow(abs(2.0 * tall - 1.0), 6.0)) + 0.35 * fresnel);
        return metalRough(colour * (0.25 + 0.75 * p.dim), 0.0, lerp(0.26, 0.24, cap)).withNormal(sharp).emitting(light * p.dim);
    }
};

// Water in an opened pot, cut by the same plane as the clay: its cut face, and the surface that answers what falls into it.
struct Pool : ISurfaceMaterial {
    struct Params {
        [Color] float3 deep, body, edge;
        float level, time;
        [Range(0, 1)] float stir;
        float2 hit;                    // where something falls into it
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float top = smoothstep(0.7, 0.9, abs(at.normal.z)) * smoothstep(-0.05, -0.01, at.own.z - p.level);
        const float2 from = at.own.xy - p.hit;
        const float far = max(length(from), 1e-3);
        const float seen = resolved(0.75, max(length(at.ownX), length(at.ownY)));
        const float wave = 8.4 * far - 13.0 * p.time, fall = p.stir * exp(-0.42 * far) * seen;
        const float3 bent = normalize(at.normal + float3(from / far, 0.0) * (0.42 * cos(wave) * fall * top));
        const float down = saturate((p.level - at.own.z) / 7.0);
        const float under = (p.level - at.own.z) / 0.10, line = exp(-under * under) * (1.0 - top);
        const float3 colour = lerp(lerp(p.body, p.deep, 0.25 + 0.65 * down), p.body * 1.1, top);
        const float foam = exp(-far * far * 5.0) * p.stir;
        const float3 light = p.edge * (0.16 * line + top * (0.07 + 0.16 * fall * max(sin(wave), 0.0) + 0.5 * foam) + (1.0 - top) * 0.03);
        return metalRough(colour, 0.0, lerp(0.42, 0.12, top)).withNormal(bent).emitting(light);
    }
};
