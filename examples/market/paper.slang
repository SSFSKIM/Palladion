// The sheet that the picture is printed on: it darkens what is shown, as the eye sees it, so on encoded colours.
import palladion.shader;

struct Sheet : IFrameEffect {
    struct Params {
        Tex2D paper;        // as large as the frame
        Sampler smooth;
        [Range(0.5, 2)] float white;  // what brings the sheet's mean back to white
        float2 frame;       // the frame's size, in its units
    };
    static float4 eval(Params p, FramePoint at, float4 colour, uint seed) {
        const float2 uv = float2(at.position.x, -at.position.y) / p.frame + 0.5;
        const float3 sheet = encoded(p.paper.SampleLevel(p.smooth, uv, 0.0).rgb) * p.white;
        return float4(linear(encoded(colour.rgb) * sheet), colour.a);
    }
};
