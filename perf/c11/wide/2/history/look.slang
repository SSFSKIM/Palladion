import palladion.space;

// The night air over the river: snow-filled mist, brighter towards the moon behind it, in banks that the wind drives along.
struct NightMist : IAlongRay {
    struct Params {
        [Color] float3 cold, glow;
        float3 moon;
        float half_at, level, bright, blown;
    };
    static Along eval(Params p, Ray ray, uint seed) {
        const float k = 0.693 / p.half_at;
        March m = march(ray.within(0.0, 420.0), 40);
        const float3 first = m.place;
        m.add(float3(0.0), float3(0.0));
        const float3 way = normalize(m.place - first);
        const float facing = max(dot(way, normalize(p.moon)), 0.0);
        const float3 light = p.level * (p.cold + p.bright * p.glow * (pow(facing, 30.0) + 0.35 * pow(facing, 5.0)));
        for (int i = 0; i < 40 && m.goes; ++i) {
            const float3 at = float3(m.place.x + p.blown, m.place.y + 0.2 * p.blown, 2.6 * m.place.z) / 26.0;
            const float bank = noise(seed, at, m.width / 26.0, 4);
            const float dense = k * (0.55 + 1.5 * smoothstep(0.25, 0.8, bank)) * (0.75 + 0.6 * exp(-max(m.place.z, 0.0) / 6.0));
            m.add(dense * light * (0.8 + 0.5 * bank), float3(dense));
        }
        return m.along;
    }
};
