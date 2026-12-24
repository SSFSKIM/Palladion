import palladion.shader;

// A pattern that grows as coral does: two substances spread through each other, one feeds on the other and dies off
// (Gray and Scott, 1983). Each pass is one step of it.
struct Coral : IDataPasses {
    struct Params {
        [Range(1, 4000)] int steps;
        float feed;
        float decay;
    };
    typealias Texel = float2;  // the food, and what eats it

    static int passes(Params p, int2 extent) { return p.steps; }

    static float2 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float2> before, uint seed) {
        const int2 q = int2(xy);
        if (pass.first) {
            // A handful of seeds, more of them near the middle.
            const int2 cell = q / 12;
            const float2 off = (float2(cell * 12 + 6) - 0.5 * float2(extent)) / float(extent.y);
            const float2 in_cell = float2(q - cell * 12) - 5.5;
            const bool sown = random(seed, 0, int3(cell, 0)) < 0.35 * exp(-9.0 * dot(off, off)) && dot(in_cell, in_cell) < 16.0;
            return sown ? float2(0.5, 0.5) : float2(1.0, 0.0);
        }
        const float2 here = before.load(q);
        const float2 beside = before.load(q + int2(1, 0)) + before.load(q - int2(1, 0)) + before.load(q + int2(0, 1)) + before.load(q - int2(0, 1));
        const float2 across = before.load(q + 1) + before.load(q - 1) + before.load(q + int2(1, -1)) + before.load(q + int2(-1, 1));
        const float2 spread = 0.2 * beside + 0.05 * across - here;
        const float eaten = here.x * here.y * here.y;
        return here + float2(spread.x - eaten + p.feed * (1.0 - here.x), 0.5 * spread.y + eaten - (p.feed + p.decay) * here.y);
    }
};

// The pattern over the frame, lit from the upper left as if it stood out of the ground.
struct Relief : IFrameEffect {
    struct Params {
        Tex2D pattern;
        Sampler smooth;
        [Color] float3 coral;
        [Color] float3 tip;
        float light;
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 h = 1.5 / float2(448.0, 252.0);
        const float v = p.pattern.SampleLevel(p.smooth, at.uv, 0.0).y;
        const float2 slope = float2(p.pattern.SampleLevel(p.smooth, at.uv + float2(h.x, 0.0), 0.0).y - p.pattern.SampleLevel(p.smooth, at.uv - float2(h.x, 0.0), 0.0).y,
                                    p.pattern.SampleLevel(p.smooth, at.uv + float2(0.0, h.y), 0.0).y - p.pattern.SampleLevel(p.smooth, at.uv - float2(0.0, h.y), 0.0).y);
        const float3 n = normalize(float3(-4.0 * slope, 1.0));
        const float lit = max(dot(n, normalize(float3(-0.5, -0.6, 0.7))), 0.0);
        const float3 body = lerp(p.coral, p.tip, smoothstep(0.22, 0.4, v)) * (0.15 + lit) + p.light * p.tip * smoothstep(0.3, 0.42, v);
        return float4(lerp(colour.rgb, body, smoothstep(0.08, 0.2, v)), colour.a);
    }
};

// Light that spills from what is bright: the picture goes down to a small one by halves and up again, so a wide glow costs
// little more than a narrow one.
struct Glow : IFramePasses, IPassSize {
    struct Params {
        [Range(0.0, 4.0)] float radius;  // in the frame's units
        float amount;
        Sampler smooth;
    };
    static int passes(Params p, int2 extent, float step) { return 2 * clamp(int(ceil(log2(max(p.radius / step, 1.0)))), 1, 10) + 1; }
    static int2 size(Params p, Pass pass, int2 extent) { return max(extent >> min(pass.index + 1, pass.count - 1 - pass.index), 1); }

    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {
        const float2 h = 0.5 / float2(before.extent);
        float4 mean = 0.0;
        for (int k = 0; k < 4; ++k) mean += 0.25 * before.sample(p.smooth, at.uv + h * float2((k & 1) != 0 ? 1.0 : -1.0, (k & 2) != 0 ? 1.0 : -1.0));
        if (!pass.last) return mean;
        const float4 own = frame.load(at.pixel);
        return float4(own.rgb + p.amount * mean.rgb, own.a);
    }
};
