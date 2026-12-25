// Two materials: a stone with veins, and a painted board with a picture on it.
import palladion.shader;
import noise.cells;

struct Marble : ISurfaceMaterial {
    struct Params {
        [Range(0.01, 10)] float grain;
        [Color] float3 stone, vein;
        [Range(0, 1)] float polish;
    };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float2 x = at.own.xy / p.grain + 3.0 * at.own.z / p.grain;
        const float line = resolved(p.grain, max(length(at.ownX), length(at.ownY)));
        const float vein = lerp(0.5, 0.5 + 0.5 * sin(6.2831853 * x.x), line);
        return metalRough(lerp(p.stone, p.vein, vein), 0.0, lerp(0.6, 0.1, p.polish));
    }
};

struct Board : ISurfaceMaterial {
    struct Params {
        [Color] Tex2D picture;
        Tex2D bumps;
        Sampler wide;
        [Range(0, 1)] float rough;
    };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        const float3 n = at.sample(p.bumps, p.wide).xyz * 2.0 - 1.0;
        return metalRough(at.sample(p.picture, p.wide).xyz, 0.0, p.rough).withNormal(at.tangentNormal(n));
    }
};
