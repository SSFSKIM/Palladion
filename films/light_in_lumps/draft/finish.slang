#include "paint.slang"

// Light that spills: what is brighter than white goes wide, as in an eye or a lens. By halves down and up again.
struct Spill : IFramePasses, IPassSize {
    struct Params { [Range(0.0, 4.0)] float radius; float amount; float wide; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 9) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = (pass.index * 2 < pass.count - 1 ? 0.5 : 1.0) / float2(before.extent);
        float3 mean = 0.0;
        for (int k = 0; k < 4; ++k) mean += 0.25 * before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0)).rgb;
        if (pass.first) { const float l = max(max(mean.r, mean.g), mean.b); mean *= smoothstep(0.35, 1.4, l); }
        if (!pass.last) return float4(mean, 1.0);
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean, own.a);
    }
};

// The film's own last touch, the same in every scene: a soft shoulder for what is too bright, corners a little darker, a
// grain like gouache on paper, new twelve times a second.
struct Finish : IFrameEffect {
    struct Params { float grain; float corners; float frame; [Color] float3 lift; float fade; };
    static float3 shoulder(float3 c) {
        const float k = 0.72;
        const float3 over = max(c - k, 0.0);
        const float3 s = min(c, k) + (1.0 - k) * (1.0 - exp(-over / (1.0 - k) * 0.85));
        // very bright colours lose some of it, as on film
        const float top = max(max(c.r, c.g), c.b);
        return lerp(s, float3(1.0, 0.93, 0.80) * lum(s) + 0.35 * s, 0.32 * smoothstep(1.6, 9.0, top));
    }
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 u = at.uv - 0.5;
        float3 c = max(colour.rgb, 0.0) * (1.0 - p.corners * smoothstep(0.35, 0.85, length(u * float2(1.0, 0.9))));
        c = shoulder(c);
        const float2 cell = at.position / 0.0075;
        const float g = random(seed, uint(p.frame), int3(int2(floor(cell)), 1)) - 0.5;
        const float paper = vnoise(at.position / 0.03, 201u) + vnoise(at.position / 0.011, 202u) - 1.0;
        float3 e = encoded(c);
        const float l = dot(e, 1.0 / 3.0);
        e += (p.grain * (0.55 * g + 0.35 * paper)) * (0.25 + 1.6 * sqrt(max(l, 0.0)) * (1.0 - 0.6 * l));
        e = max(e, 0.0) + p.lift * (1.0 - e) * 0.15;
        return float4(linear(saturate(e)) * p.fade, colour.a);
    }
};
