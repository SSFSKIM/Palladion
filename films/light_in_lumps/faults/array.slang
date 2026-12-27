import palladion.shader;
// Each row of a long table lights a dot. With float4 rows[240] in Params the compiler runs out of its time on a busy machine.
struct Dots : IFrameEffect {
    struct Params { float t; [Range(0, 240)] int count; float4 rows[240]; };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        float3 c = colour.rgb;
        for (int i = 0; i < clamp(p.count, 0, 240); ++i) {
            const float4 e = p.rows[i]; const float a = p.t - e.y;
            if (a < 0.0 || a > 1.0) continue;
            const float d = length(at.position - float2(e.x, e.z + a));
            c += (1.0 - a) * exp(-d * d * 300.0);
        }
        return float4(c, colour.a);
    }
};
