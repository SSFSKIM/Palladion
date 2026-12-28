import palladion.shader;
// One finish for all: a glow of all the light there is over about half the display's white, corners, contrast, grain.
struct Glare : IFramePasses, IPassSize {
    struct Params { float radius; float amount; float above; Sampler smooth; };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }
    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) c.rgb *= smoothstep(p.above, 1.0, dot(c.rgb, float3(0.3, 0.5, 0.2)));
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb, own.a);
    }
};
struct Print : IFrameEffect {
    struct Params { float corners; float contrast; float colour; float grain; float frame; };
    static float4 eval(Params p, FramePoint at, float4 own, uint seed) {
        const float2 q = at.position / float2(7.11, 4.0);
        float3 e = encoded(saturate(own.rgb * (1.0 - p.corners * smoothstep(0.35, 1.9, dot(q, q)))));
        e = lerp(e, e * e * (3.0 - 2.0 * e), p.contrast);
        const float grey = dot(e, float3(0.3, 0.59, 0.11));
        e = saturate(lerp(float3(grey), e, p.colour));
        const float g = random(seed, 0, int3(int2(floor(at.position / 0.0075)), int(p.frame))) - 0.5;
        return float4(linear(saturate(e + p.grain * g * (0.35 + 0.65 * (1.0 - e)))), own.a);
    }
};
