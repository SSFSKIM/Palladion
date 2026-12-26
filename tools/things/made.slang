import palladion.shader;

// A hair of a coat until the engine has a light for hair: lit half by its own round and half by the skin it stands on, so that the coat has
// the body's light and shade; darker at its root, where others stand before it. Colours are linear.
struct Hair : ISurfaceMaterial {
    struct Params { float3 root, tip, skin; float rough, own; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float t = saturate(at.own.z);
        const float3 c = lerp(p.root * lerp(0.45, 1.0, smoothstep(0.0, 0.55, t)), p.tip, smoothstep(0.5, 1.0, t));
        return metalRough(c, 0.0, p.rough).withNormal(normalize(lerp(p.skin, at.normal, p.own)));
    }
};
