// A film's look in three shaders: paper made once, a grade that tints and prints onto it, and a soft smear.
import palladion.shader;
import noise.cells;

struct Paper : IDataTexel {
    struct Params {
        [Range(1, 64)] float cell;
    };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return cells(float2(xy) / p.cell, seed); }
};

struct Grade : IFrameEffect {
    struct Params {
        [Range(0, 1)] float amount;
        [Color] float3 ink;
        float2 middle;
        Tex2D paper;
        [Color] Tex2D photo;
        Sampler wide;
        float3x3 mix;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 uv = (float2(at.pixel) + 0.5) / float2(at.extent);
        const float paper = p.paper.SampleLevel(p.wide, uv * 4.0, 0).x;
        const float3 photo = p.photo.SampleLevel(p.wide, uv, 0).xyz;
        const float edge = saturate(length(at.position - p.middle) / 8.0);
        const float3 graded = linear(encoded(lerp(mul(p.mix, colour.xyz), p.ink * photo, edge * edge)) * (0.9 + 0.1 * paper));
        return float4(lerp(colour.xyz, graded, p.amount), colour.w);
    }
};

struct Smear : IFrameFilter {
    struct Params {
        [Range(0, 0.5)] float radius;
    };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const int reach = int(p.radius / at.step);
        float4 sum = 0.0;
        for (int k = -2; k <= 2; ++k) sum += frame.load(int2(k * reach / 2, 0));
        return sum / 5.0;
    }
};
