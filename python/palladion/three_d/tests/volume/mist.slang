import palladion.space;

struct Mist : IAlongRay {  // a ball of mist, by a formula
    struct Params { [Color] float3 color; float thick, width; Tex2D paper; };
    static Along eval(Params p, Ray ray, uint seed) {
        const Ray in = ray.inBall(0.0, p.width);
        if (in.empty) return Along();
        const float left = exp(-p.thick * (in.far - in.near));
        return Along(p.color * (1.0 - left), left);
    }
};
struct Paper : IDataTexel {
    struct Params {};
    static float4 eval(Params p, uint2 texel, uint2 size, uint seed) { return random(seed, 0u, int3(int2(texel), 0)); }
};
