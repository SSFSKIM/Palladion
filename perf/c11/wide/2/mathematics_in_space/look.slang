import palladion.shader;

// The sheet: one colour on either side, a gold line for each stage that the strip passed with finer ones engraved between, the light
// of the strip on what it has just left, and a second light that runs back down over all of it.
struct Skin : ISurfaceMaterial {
    struct Params {
        [Color] float3 outer, inner, gold, fire;
        float front, heat;      // how high the strip is now, and how much of its light lies on the sheet
        float ring, ringHeat;   // the same of the second light
        float gild;             // light of the gold lines' own, by which they show in the shade
        float lines, ink;       // gold lines for each doubling of the height, and how much they show
        float unit;             // where heights begin to count by their ratio
    };
    static const uint reads = kReadsUv;

    // How much of a pixel lies within `wide` of a whole number of `f`, which changes by `df` to the next pixel.
    static float drawn(float f, float df, float wide) {
        const float away = abs(frac(f + 0.5) - 0.5);
        return lerp(2.0 * wide, saturate(0.5 + (wide - away) / df), saturate(1.6 - 2.0 * df));
    }

    static Material eval(Params p, MaterialPoint at) {
        const float z = max(at.own.z, 0.0);
        const float3 base = dot(at.normal.xy, at.uv) > 0.0 ? p.outer : p.inner;

        const float f = p.lines * log2(1.0 + z / p.unit) + 0.5;
        const float df = max(p.lines / (0.6931 * (z + p.unit)) * length(float2(at.ownX.z, at.ownY.z)), 1e-6);
        const float steep = length(at.uv);  // a level sheet has its heights far apart
        const float every = drawn(f, df, steep * min(0.035, 0.015 * p.lines / (0.6931 * (z + p.unit)))), fine = drawn(8.0 * f, 8.0 * df, 0.16) * (1.0 - smoothstep(24.0, 48.0, z / p.unit));

        const float line = p.ink * every * smoothstep(0.015, 0.16, z / (p.front + 0.5 * p.unit));  // none where claws are small
        const float below = max(p.front - z, 0.0) / (0.16 * (p.front + p.unit));
        const float off = (z - p.ring) / (0.16 * (p.ring + p.unit) + 0.03), near = exp(-off * off);
        const float3 c = lerp(base * (1.0 - 0.2 * fine), p.gold, line);
        const float3 light = p.fire * (p.heat * exp(-below) * (0.1 + c) + p.ringHeat * near * (0.35 * c + 2.5 * every * p.gold)) + p.gild * line * p.gold;
        return metalRough(c, 0.4 * line, lerp(0.32 + 0.03 * fine, 0.26, line)).emitting(light);
    }
};
