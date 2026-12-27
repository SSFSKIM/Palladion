import palladion.shader;

// Light that spills round what glows. The picture goes down to a small one by halves and up again, so that a wide glow
// costs little more than a narrow one.
struct Spill : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;  // how wide, in the frame's units
        float amount;
        float above;                     // how bright a thing is that spills any
        [Color] float3 tint;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 9) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) {
            float4 c = before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
            if (pass.first) {
                const float light = max(c.r, max(c.g, c.b));
                c.rgb *= max(light - p.above, 0.0) / max(light, 1e-4);
            }
            mean += 0.25 * c;
        }
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb * p.tint * (1.0 - 0.5 * saturate(own.rgb)), own.a);
    }
};

// What a lens and a film add: more contrast and colour, dark parts that lean to blue, dimmer corners, a fine grain.
struct Grade : IFrameEffect {
    struct Params {
        float corners;
        float contrast;
        float colour;
        [Color] float3 shade;
        float grain;
        float moment;                    // so that the grain is another one in each frame
    };
    static float4 eval(Params p, FramePoint at, float4 own, uint seed) {
        float3 c = own.rgb;
        const float2 q = at.position / float2(7.11, 4.0);
        c *= 1.0 - p.corners * smoothstep(0.25, 1.9, dot(q, q));
        const float3 eye = float3(0.2126, 0.7152, 0.0722);
        const float light = dot(c, eye);
        c = max(lerp(float3(light), c, p.colour), 0.0);
        c *= lerp(p.shade / dot(p.shade, eye), float3(1.0), smoothstep(0.0, 0.16, light));
        c *= pow(max(light, 1e-4) / 0.18, p.contrast - 1.0);
        const float g = random(seed, 0, int3(int2(floor(at.position / 0.0075)), int(p.moment))) - 0.5;
        const float3 seen = encoded(saturate(c));
        return float4(linear(saturate(seen + p.grain * g * (0.35 + 0.65 * (1.0 - seen)))), own.a);
    }
};
