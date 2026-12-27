// `P.ShaderTexture` where a colour goes: it fills the box of what it paints, upright, as a picture does.
import palladion.shader;

struct TextureFill : IPaint {
    struct Params {
        Tex2D picture;
        Sampler s;
        float2 texels;
    };
    static const uint reads = kAskedOnce;  // it looks at all that a pixel covers itself

    static float4 eval(Params p, PaintPoint at, uint seed) {
        const float2 uv = float2(at.box.x, 1.0 - at.box.y), x = float2(at.boxX.x, -at.boxX.y), y = float2(at.boxY.x, -at.boxY.y);
        const float far = max(length(x * p.texels), length(y * p.texels));
        const int n = clamp(int(ceil(far)), 1, 8);  // so many looks each way as a pixel covers texels
        float4 sum = 0.0;
        for (int j = 0; j < clamp(n, 1, 8); ++j)
            for (int i = 0; i < clamp(n, 1, 8); ++i) {
                const float2 o = (float2(i, j) + 0.5) / float(n) - 0.5;
                sum += p.picture.SampleLevel(p.s, uv + x * o.x + y * o.y, 0.0);
            }
        sum /= float(n * n);  // light, premultiplied, as shaders write it
        const float a = saturate(sum.a);
        return float4(encoded(sum.rgb / max(sum.a, 1e-6)) * a, a);
    }
};
