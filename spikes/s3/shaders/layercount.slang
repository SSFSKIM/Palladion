// Translucent layer count: additive 1/255 per translucent fragment into R8Unorm (4x), at sample rate, with the
// same opaque-depth test every transparency technique applies. After the pass each sample holds the number of
// translucent fragments in front of the opaque surface (saturating at 255).
#include "scene.slang"

struct CountPassParams {
    Texture2DMS<float> opaqueDepth;
};
ParameterBlock<CountPassParams> gCountPass;

[shader("fragment")]
float4 fsCount(VSOut i, uint s : SV_SampleIndex) : SV_Target0 {
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    if (sampleDepth(dp, p, int(s)) < loadMS(gCountPass.opaqueDepth, p, int(s))) discard;
    return float4(1.0 / 255.0);
}
