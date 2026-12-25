import palladion.shader;
struct Show : ISurfaceMaterial {
    struct Params { float which; };
    static const uint reads = kReadsUv | kReadsUv2;
    static Material eval(Params p, MaterialPoint at) { const float3 v = p.which < 0.5 ? at.tangent.xyz : p.which < 1.5 ? float3(at.uv, at.uv2.x) : at.normal; return metalRough(0.0, 1.0, 1.0).emitting(0.2 + 0.15 * v); }
};
