import palladion.shader;

struct Flow : IFrameEffect {  // the rule by which the script's things move, drawn
    struct Params { Formula3<float2> way; [Color] Formula1<float4> ink; float strength, when; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float fast = length(p.way.at(float3(at.position, p.when)));
        const float4 ink = p.ink.given ? p.ink.at(fast) : float4(fast);
        return float4(lerp(c.rgb, ink.rgb, saturate(p.strength * ink.a)), c.a);
    }
};
struct Paper : ISurfaceMaterial {
    struct Params { Formula1<float> tone; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(saturate(p.tone.at(at.own.x)), 0.0, 1.0); }
};
