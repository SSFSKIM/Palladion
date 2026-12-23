// A picture printed in two inks, as a small press does it: each ink is a grid of dots that grow where it is dark, the
// second lies a little beside the first, and the paper shows through both.
import palladion.shader;

// Paper, made once and read by every frame: cloudy where the pulp gathered, with short fibres across.
struct Paper : IDataTexel {
    struct Params { [Range(4, 64)] float cloud; };
    typealias Texel = float;

    // A smooth field that repeats after `extent` texels, so the paper tiles.
    static float field(float2 xy, float2 cell, uint2 extent, uint seed, uint number) {
        const float2 at = xy / cell;
        const int2 corner = int2(floor(at)), whole = max(int2(float2(extent) / cell), 1);
        const float2 t = smoothstep(0.0, 1.0, frac(at));
        float4 v;
        for (int k = 0; k < 4; ++k) v[k] = random(seed, number, int3((corner + int2(k & 1, k >> 1)) % whole, 0));
        return lerp(lerp(v.x, v.y, t.x), lerp(v.z, v.w, t.x), t.y);
    }
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 at = float2(xy) + 0.5;
        const float cloud = field(at, p.cloud, extent, seed, 0) * 0.6 + field(at, p.cloud * 0.25, extent, seed, 1) * 0.4;
        return cloud * 0.55 + field(at, float2(16.0, 2.0), extent, seed, 2) * 0.45;
    }
};

struct Print : IFrameFilter {
    struct Params {
        [Range(0, 1)] float amount;
        [Range(0.03, 0.4)] float pitch;  // from dot to dot, in the frame's units
        float2 slip;                     // how far the second ink missed
        [Color] float3 first;
        [Color] float3 second;
        [Color] float3 stock;
        Tex2D paper;
        Sampler tiled;
    };

    // How much of a pixel one ink covers: `dark` is what it has to print there, 0 to 1.
    static float dots(float2 position, float dark, float angle, float pitch, float step) {
        const float2x2 turn = float2x2(cos(angle), -sin(angle), sin(angle), cos(angle));
        const float2 cell = (frac(mul(turn, position) / pitch) - 0.5) * pitch;
        const float radius = pitch * 0.75 * sqrt(dark);
        const float covered = saturate((radius - length(cell)) / step + 0.5);
        return lerp(dark, covered, resolved(pitch, step));  // too fine to draw: the mean of it
    }
    static float dark(float3 colour) { return 1.0 - saturate(dot(encoded(colour), float3(0.3, 0.59, 0.11))); }

    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float4 here = frame.load(int2(0));
        const float3 beside = frame.load(int2(round(p.slip / at.step * float2(-1.0, 1.0)))).rgb;
        const float pulp = p.paper.SampleLevel(p.tiled, at.position * 0.25, 0.0).x;
        // Warm parts take the second ink, all dark ones the first; rough paper takes less of both.
        const float warm = saturate(2.0 * (encoded(beside).r - encoded(beside).b) + 0.15);
        const float a = dots(at.position, saturate(1.25 * dark(here.rgb) - 0.12), 0.26, p.pitch, at.step) * (1.0 - 0.35 * pulp);
        const float b = dots(at.position - p.slip, warm, 1.31, p.pitch, at.step) * (1.0 - 0.25 * pulp);
        // Ink darkens what is under it, as the eye sees it, so on encoded colours.
        const float3 sheet = encoded(p.stock) * (0.94 + 0.08 * pulp);
        const float3 printed = sheet * lerp(1.0, encoded(p.second), b) * lerp(1.0, encoded(p.first), a);
        return float4(lerp(here.rgb, linear(printed), p.amount), here.a);
    }
};
