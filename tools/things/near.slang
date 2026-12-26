import palladion.shader;

// A dark wooden table that goes over into the darkness behind it, so that no horizon is seen.
struct Table : ISurfaceMaterial {
    struct Params { [Color] float3 wood, dark; float reach; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float far = length(at.position.xy);
        const float here = 1.0 - smoothstep(0.35 * p.reach, p.reach, far);
        const float grain = 0.5 + 0.5 * sin(40.0 * at.position.y / p.reach + 3.0 * sin(7.0 * at.position.x / p.reach));
        return metalRough(p.wood * (0.7 + 0.5 * grain) * here, 0.0, lerp(1.0, 0.42, here)).withNormal(lerp(float3(0.0, 1.0, 0.0), at.normal, max(here, 0.001)));
    }
};
