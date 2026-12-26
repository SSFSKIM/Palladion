import palladion.shader;

struct Rust : IMatter {  // from the rim inwards, and rings that a value moves
    struct Params {
        [Color] float3 iron, rust;
        [Range(0.001, 1)] float deep;
    };
    static Matter at(Params p, InsidePoint at, uint seed) {
        const float edge = p.deep * (0.6 + 0.8 * noise(seed, 20.0 * at.place, 20.0 * at.width, 4));
        return Matter(lerp(p.rust, p.iron, smoothstep(0.8 * edge, 1.2 * edge, at.depth)));
    }
};

struct Pulse : IMatter {  // light that runs outwards; the colour is the thing's own
    struct Params { [Color] float3 glow; };
    static Matter at(Params p, InsidePoint at, uint seed) {
        Matter m;
        m.light = 200.0 * p.glow * (0.5 + 0.5 * sin(6.28 * (4.0 * length(at.place) - at.seconds)));
        return m;
    }
};
