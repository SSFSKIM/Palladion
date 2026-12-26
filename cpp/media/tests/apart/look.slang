// What the two scenes of film_check.py wear, none of it in both: each point where a package may bring a shader.
import palladion.shader;

struct Veins : ISurfaceMaterial {
    struct Params { [Range(0.05, 5)] float grain; [Color] float3 stone, vein; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) {
        const float line = 0.5 + 0.5 * sin(6.28 * (at.own.x + 0.3 * sin(3.0 * at.own.y)) / p.grain);
        return metalRough(lerp(p.stone, p.vein, lerp(0.5, line, resolved(p.grain, max(length(at.ownX), length(at.ownY))))), 0.0, 0.4);
    }
};
struct Bands : ISurfaceMaterial {
    struct Params { [Color] float3 low, high; float turn; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(lerp(p.low, p.high, 0.5 + 0.5 * sin(4.0 * at.own.z + p.turn)), 0.6, 0.3).emitting(0.1 * p.high); }
};
struct Hatched : IPaintedSurface {
    struct Params { [Color] float3 ink, paper; };
    static const uint reads = 0;
    static const uint lamps = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(lerp(p.ink, p.paper, saturate(light.together.value))); }
};

struct Paper : IDataTexel {
    struct Params { [Range(1, 64)] float cell; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return random(seed, 0, int3(int2(float2(xy) / p.cell), 0)); }
};
struct Weave : IDataTexel {
    struct Params { [Range(1, 64)] int every; };
    typealias Texel = float2;
    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) { return float2(xy % uint(p.every)) / float(p.every); }
};

struct Printed : IFrameEffect {
    struct Params { [Range(0, 1)] float amount; Tex2D paper; Sampler wide; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        return float4(colour.rgb * (1.0 - p.amount * p.paper.SampleLevel(p.wide, at.uv * 4.0, 0.0).x), colour.a);
    }
};
struct Tinted : IFrameEffect {
    struct Params { [Color] float3 to; float2 middle; Tex2D weave; Sampler wide; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 w = p.weave.SampleLevel(p.wide, at.uv * 7.0, 0.0).xy;
        return float4(lerp(colour.rgb, p.to, 0.3 * saturate(length(at.position - p.middle) / 8.0) * (w.x + w.y)), colour.a);
    }
};
struct Smear : IFrameFilter {
    struct Params { [Range(0, 0.5)] float radius; };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const int reach = int(p.radius / at.step);
        return 0.25 * (frame.load(int2(-reach, 0)) + 2.0 * frame.load(int2(0, 0)) + frame.load(int2(reach, 0)));
    }
};
