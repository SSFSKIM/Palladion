import palladion.shader;
// Rings from a few drops: height and nothing else.
struct Rings : IDataTexel {
    struct Params { float seconds; float half_side; float4 drops[4]; };  // where, when, how high
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 at = (float2(xy) / float2(extent - 1) * 2.0 - 1.0) * p.half_side;
        float z = 0.0;
        for (int i = 0; i < 4; ++i) {
            const float t = p.seconds - p.drops[i].z, r = distance(at, p.drops[i].xy);
            if (t > 0.0) { const float x = r - 0.9 * t; z += p.drops[i].w * cos(14.0 * x) * exp(-6.0 * x * x - 0.35 * t); }
        }
        return clamp(z, -0.2, 0.2);
    }
};
struct Tinted : ISurfaceMaterial {
    struct Params { Field2<float> rings; [Color] float3 low; [Color] float3 high; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float z = p.rings.mean(at.own.xy, at.ownX.xy, at.ownY.xy);
        return metalRough(lerp(p.low, p.high, smoothstep(-0.06, 0.06, z)), 0.0, 0.15);
    }
};
