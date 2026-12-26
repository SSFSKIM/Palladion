// A shape's paint, for test_paints.py.
import palladion.shader;

struct Hatch : IPaint {
    struct Params { [Color] float3 ink; [Range(0.02, 5)] float gap; };
    static const uint reads = 0;
    static float4 eval(Params p, PaintPoint at, uint seed) { return float4(p.ink * step(0.5, frac(at.position.x / p.gap)), 1.0); }
};
