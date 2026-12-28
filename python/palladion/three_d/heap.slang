// What sand, earth, snow and mud look like: stuff of grains. Its pattern stands in the scene, where a heap lies still.
import palladion.shader;

struct Grains : ISurfaceMaterial {
    struct Params {
        [Range(0.00002, 1)] float grain;   // metres: how large its grains are
        [Range(0, 1)] float speckled;      // how much one differs from the next
        [Range(0, 1)] float stained;       // and one place from another, a decimetre on
        [Range(0, 1)] float rough;
        [Range(0, 1)] float uneven;        // how much its skin rises and falls, by the grains' size
        [Range(0, 1)] float glint;         // the share of grains that mirror the light
    };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float often = 0.5 / p.grain;
        const float spot = at.noise(float3(often), 2) - 0.5, stain = at.noise(float3(7.0), 4, float3(0), 3) - 0.5, clump = at.noise(float3(often / 24.0), 4, float3(0), 5) - 0.5;
        const float3 color = at.base * max(1.0 + 1.6 * p.speckled * spot + 1.2 * p.stained * stain + 0.6 * p.speckled * clump, 0.15);
        const float bright = saturate((at.noise(float3(1.7 * often), 1, float3(0), 9) - 1.0 + 0.6 * p.glint) / (0.05 + 0.6 * p.glint));
        const float rough = lerp(p.rough, 0.2, bright);
        // Its skin isn't the same all over: here the grains lie loose, there they are packed; and it is a little wavy, a hand's breadth on.
        const float loose = smoothstep(0.35, 0.7, at.noise(float3(5.0), 3, float3(0), 7)), high = p.uneven * p.grain;
        const SpreadNormal fine = at.uneven(float3(often / 3.0), 4.0 * high * (0.3 + 0.7 * loose), 4), broad = at.uneven(float3(often / 36.0), 18.0 * high, 5, float3(0), 11);
        SpreadNormal n;
        n.direction = normalize(fine.direction) + normalize(broad.direction) - at.normal, n.spread = fine.spread + broad.spread;
        return metalRough(saturate(color), 0.0, rough).withNormal(n);
    }
};
