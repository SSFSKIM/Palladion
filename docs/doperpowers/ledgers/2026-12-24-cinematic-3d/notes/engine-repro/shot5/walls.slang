import palladion.shader;
struct Own : ISurfaceMaterial { struct Params { float a; }; static const uint reads = 0; static Material eval(Params p, MaterialPoint at) { return metalRough(0.0, 1.0, 1.0).emitting(0.5 + 0.5 * at.normal); } };
struct OwnColour : ISurfaceMaterial { struct Params { float a; }; static const uint reads = kReadsColor; static Material eval(Params p, MaterialPoint at) { return metalRough(0.0, 1.0, 1.0).emitting(at.color.xyz); } };
