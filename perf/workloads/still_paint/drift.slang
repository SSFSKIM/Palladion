import palladion.shader;

// Bands and grain that slide over a surface: how far is a number of the scene.
struct Drift : ISurfaceMaterial {
    struct Params { [Color] float3 low, high; float shift; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float3 x = at.position + float3(p.shift, 0.0, 0.0);
        const float wide = at.pixel;
        const float n = noise(7u, 1.3 * x, 1.3 * wide, 5);
        const float band = 0.5 + 0.5 * sin(6.0 * (x.x + 0.4 * x.z) + 3.0 * n);
        return metalRough(lerp(p.low, p.high, band), 0.0, 0.35 + 0.4 * n);
    }
};
