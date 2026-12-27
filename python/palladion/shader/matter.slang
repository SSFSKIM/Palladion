import palladion.shader;

// What a body is made of by functions of the script's: `inside=lambda x, y, z: ...`. Each is asked at the place, in metres of the body at
// rest, and how deep it lies; one that is not given leaves its part as the body states it.
struct ByFormula : IMatter {
    struct Params {
        [Color] Formula4<float3> color;
        Formula4<float3> way, light;
    };
    static Matter at(Params p, InsidePoint at, uint seed) {
        Matter m;
        if (p.color.given) m.color = across(p.color, at);
        if (p.way.given) m.way = p.way.at(float4(at.place, at.depth));  // the way itself is what makes an edge of it soft
        if (p.light.given) m.light = across(p.light, at);
        return m;
    }
    // A formula knows nothing of pixels, and an edge in one is as sharp as it is written. So its mean over a cube of the width that is
    // asked for, by four places that lie as far apart along each axis as the cube's own do.
    static float3 across(Formula4<float3> of, InsidePoint at) {
        if (!(at.width > 0.0)) return of.at(float4(at.place, at.depth));
        static const float3 corners[4] = { float3(1, 1, 1), float3(1, -1, -1), float3(-1, 1, -1), float3(-1, -1, 1) };
        float3 sum = 0.0;
        [ForceUnroll] for (int k = 0; k < 4; ++k) sum += of.at(float4(at.place + 0.2887 * at.width * corners[k], at.depth));
        return 0.25 * sum;
    }
};
