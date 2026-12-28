#include "paint.slang"
// The girl near the door: five drawings, a soft field behind that lives a little.
struct Medium : IFrameEffect {
    struct Params { Tex2D girls; Sampler smooth; [Range(0, 12)] float which; float t; float zoom; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 full = float2(1536.0, 864.0);
        const float w = lerp(1500.0, 1400.0, p.zoom);
        const float2 q = float2(790.0, 425.0) + (at.uv - 0.5) * float2(w, w * 0.5625);
        const float leaf = smoothstep(420.0, 480.0, q.x) * smoothstep(680.0, 600.0, q.x) * smoothstep(300.0, 200.0, q.y);
        const float2 sway = float2(vnoise(float2(q.x * 0.006 - p.t * 0.5, p.t * 0.3), 5u) - 0.5, vnoise(float2(q.y * 0.006, p.t * 0.4), 6u) - 0.5) * 16.0 * leaf;
        const float k = floor(p.which + 0.5);
        // breath lifts her a little, and the air moves her hair and the leaves
        const float her = smoothstep(560.0, 760.0, q.x + 0.25 * (q.y - 400.0)) * smoothstep(1400.0, 1250.0, q.x);
        const float hair = smoothstep(420.0, 60.0, q.y) * her;
        const float2 br = float2(4.0 * (vnoise(float2(q.y * 0.012 - p.t * 1.1, p.t * 0.7), 7u) - 0.5) * hair, 1.8 * sin(p.t * 2.4) * smoothstep(840.0, 420.0, q.y) * her);
        float3 c = cubic(p.girls, p.smooth, q + br + sway, float2(fmod(k, 4.0), floor(k / 4.0)) * full, full, full * float2(4.0, 3.0)).rgb;
        c = linear(c);
        const float ember = smoothstep(330.0, 120.0, q.x);
        c *= 1.0 + ember * 0.5 * (vnoise(float2(p.t * 3.0, 1.0), 9u) - 0.4);
        c *= 1.06;
        return float4(c + colour.rgb, 1.0);
    }
};
