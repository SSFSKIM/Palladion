import palladion.shader;

// What a body of things.py is made of inside.
struct Rings : IMatter {
    struct Params { [Color] float3 early, late; [Range(0.001, 1)] float year; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        return Matter(lerp(p.early, p.late, smoothstep(0.55, 0.95, frac(length(at.place.xy) / p.year))));
    }
};
