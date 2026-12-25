import palladion.shader;
struct Shown : ISurfaceMaterial {
    struct Params { [Color] Tex2D look; Sampler smooth; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) { return metalRough(at.sample(p.look, p.smooth).rgb, 0.0, 1.0); }
};
