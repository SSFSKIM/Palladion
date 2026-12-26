import palladion.shader;

// A square plate shaken at its middle: how far each place swings, and where in the swing it stands now. It is the sum of the
// plate's own shapes, each answering the more, the nearer the pitch is to its own.
struct Swing : IDataTexel {
    struct Params {
        [Range(1, 200)] float pitch;  // of what shakes it: a shape with m and n waves along the sides answers at m*m + n*n
        float turn;                   // how far on in its swing, in turns
    };
    typealias Texel = float2;

    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 at = float2(xy) / float2(extent - 1) * 3.14159265;  // 0 to pi along each side
        float2 swing = 0.0;  // in step with what shakes it, and a quarter turn behind
        for (int m = 0; m <= 14; m += 2)
            for (int n = 0; n <= 14; n += 2) {
                if (m + n == 0) continue;
                const float own = float(m * m + n * n), off = 1.0 - p.pitch * p.pitch / (own * own), lag = 0.03 * p.pitch / own;
                const float middle = (m / 2 + n / 2) % 2 == 0 ? 1.0 : -1.0;  // how much the middle, where it is shaken, has of the shape
                swing += middle * cos(float(m) * at.x) * cos(float(n) * at.y) / own * float2(off, -lag) / (off * off + lag * lag);
            }
        const float size = length(swing);
        swing *= tanh(1.4 * size) / max(size, 1e-6);  // it bends no further than so far
        const float now = 6.2831853 * p.turn;
        return float2(swing.x * cos(now) + swing.y * sin(now), length(swing));
    }
};

// Blue steel, and sand that has gathered where the plate stands still.
struct Sanded : ISurfaceMaterial {
    struct Params {
        Field2<float2> swing;
        [Color] float3 steel, sand;
    };
    static const uint reads = 0u;

    static Material eval(Params p, MaterialPoint at) {
        const float2 here = at.own.xy;
        const float far = p.swing.mean(here, at.ownX.xy, at.ownY.xy).y;
        const float grain = random(7u, 0u, int3(int2(floor(here / 0.012)), 0));
        const float seen = resolved(0.024, max(length(at.ownX.xy), length(at.ownY.xy)));
        const float heap = exp(-far * far / 0.012);
        const float lies = lerp(heap, step(grain, heap), seen);
        return metalRough(lerp(p.steel, p.sand * lerp(1.0, 0.7 + 0.6 * grain, seen), lies), 1.0 - lies, lerp(0.32, 0.95, lies));
    }
};
