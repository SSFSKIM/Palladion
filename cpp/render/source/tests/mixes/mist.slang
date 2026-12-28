import palladion.space;

// A ball of mist, for things.py, that thins out and thickens.
struct Mist : IAlongRay {
    struct Params { [Color] float3 color; float thick; };
    static Along eval(Params p, Ray ray, uint seed) {
        const Ray in = ray.inBall(0.0, 0.8);
        if (in.empty) return Along();
        const float left = exp(-p.thick * (in.far - in.near));
        return Along(p.color * (1.0 - left), left);
    }
};
