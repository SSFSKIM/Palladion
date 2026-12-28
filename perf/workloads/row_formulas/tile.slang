import palladion.shader;

struct Tile : ISurfaceMaterial {
    struct Params { [Color] float3 tint; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(p.tint, 0.0, 0.5);
    }
};
