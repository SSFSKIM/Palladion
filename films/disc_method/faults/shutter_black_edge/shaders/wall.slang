import palladion.shader;
struct Wall : IPaintedSurface {
    struct Params { [Color] float3 color; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.color); }
};
