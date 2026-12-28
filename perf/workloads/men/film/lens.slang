import palladion.shader;

// An old portrait lens: sharp in the middle, soft towards the edges, and what stands behind her out of focus. She is known by her colours,
// for all else is grey by then, and by a shape below her head for the white of her blouse.
struct Lens : IFrameFilter {
    struct Params {
        float wide;     // how soft what is behind her is, in the frame's units
        float edge;     // and the edges of the picture
        float alone;    // how far she is the one who has colours
        float2 head;    // where her head is seen
        float metre;    // and how long a metre is there
    };
    static float coloured(float3 c) {
        const float3 e = encoded(saturate(c));
        return smoothstep(0.016, 0.045, max(e.r, max(e.g, e.b)) - min(e.r, min(e.g, e.b)));
    }
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const float4 here = frame.load(int2(0));
        const float2 q = at.position - p.head - float2(0.0, -0.36) * p.metre;
        const float below = length(float2(q.x, q.y - clamp(q.y, -1.2 * p.metre, 0.0)));
        const float body = 1.0 - smoothstep(0.21 * p.metre, 0.30 * p.metre, below);
        float within = 0.0;  // the grey of her eyes: what has her colours on both sides of it
        for (int k = 0; k < 8; ++k) {
            const float a = 0.7853982 * float(k & 3), r = ((k & 4) != 0 ? 0.040 : 0.026) * p.metre / at.step;
            const int2 d = int2(round(r * float2(cos(a), sin(a))));
            within = max(within, min(coloured(frame.load(d).rgb), coloured(frame.load(-d).rgb)));
        }
        const float her = p.alone * max(coloured(here.rgb), max(body, within));
        const float reach = p.wide * (1.0 - her) + p.edge * smoothstep(3.6, 8.2, length(at.position));
        const float pixels = reach / at.step;
        if (pixels < 0.4) return here;
        float3 sum = 0.0;
        float all = 0.0;
        for (int i = 0; i < 56; ++i) {
            const float r = pixels * sqrt((float(i) + 0.5) / 56.0), a = 2.3999632 * float(i);
            const float3 c = frame.load(int2(round(r * float2(cos(a), sin(a))))).rgb;
            const float w = 1.001 - p.alone * coloured(c);
            sum += w * c;
            all += w;
        }
        return float4(lerp(sum / all, here.rgb, her), here.a);
    }
};
