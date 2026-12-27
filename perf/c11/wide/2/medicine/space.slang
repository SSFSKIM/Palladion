import palladion.space;

// The damp air of the passage in the light of the nostril. `light` holds that light for every place and moment, worked out from
// the shape: a tile for each slice across (a row's columns) and each moment (the rows).
struct Air : IAlongRay {
    struct Params {
        Tex2D light;
        float moment, moments;
        float4 xs, zs, ys;       // first place, last place, how many
        float day, damp, blown;
        [Color] float3 tint;
    };

    static float tile(Params p, float x, float z, int slice, int moment) {
        const float X = clamp(x, 0.0, p.xs.z - 1.001), Z = clamp(z, 0.0, p.zs.z - 1.001);
        const int i = int(X), j = int(Z);
        const int2 corner = int2(slice * int(p.xs.z) + i, moment * int(p.zs.z) + j);
        const float a = p.light.Load(int3(corner, 0)).x, b = p.light.Load(int3(corner + int2(1, 0), 0)).x;
        const float c = p.light.Load(int3(corner + int2(0, 1), 0)).x, d = p.light.Load(int3(corner + int2(1, 1), 0)).x;
        return lerp(lerp(a, b, X - i), lerp(c, d, X - i), Z - j);
    }
    static float lit(Params p, float3 at) {
        const float x = (at.x - p.xs.x) / (p.xs.y - p.xs.x) * (p.xs.z - 1.0);
        const float z = (at.z - p.zs.x) / (p.zs.y - p.zs.x) * (p.zs.z - 1.0);
        const float y = clamp((at.y - p.ys.x) / (p.ys.y - p.ys.x), 0.0, 1.0) * (p.ys.z - 1.001);
        const int k = int(y), m = int(clamp(p.moment, 0.0, p.moments - 1.001));
        const float s = y - k, r = clamp(p.moment, 0.0, p.moments - 1.001) - m;
        return lerp(lerp(tile(p, x, z, k, m), tile(p, x, z, k + 1, m), s), lerp(tile(p, x, z, k, m + 1), tile(p, x, z, k + 1, m + 1), s), r);
    }
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray, 72);
        for (int i = 0; i < 72 && m.goes; ++i) {
            const float3 at = m.place;
            const float3 drift = float3(1.5 * at.x, 0.30 * (at.y + p.blown), 1.5 * at.z);
            const float cloud = 0.12 + 3.4 * pow(smoothstep(0.38, 0.80, noise(seed, drift, 1.0 * m.width, 4)), 1.5);
            const float thick = p.damp * cloud;
            m.add(p.day * lit(p, at) * thick * p.tint, 0.25 * thick);
        }
        return m.along;
    }
};
