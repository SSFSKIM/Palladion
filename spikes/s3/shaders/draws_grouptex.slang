// Draws workstream: each draw samples its own texture, bound through a bind group switched per draw
// (the WebGPU-shaped form when per-draw resources differ).
#include "draws_common.slang"

struct TexParams {
    SamplerState samp;
    Texture2D<float4> tex;
};
ParameterBlock<TexParams> gTex;

[shader("fragment")]
float4 fsDrawGroupTex(DrawVOut i) : SV_Target0 {
    return i.color * gTex.tex.SampleLevel(gTex.samp, i.uv, 0.0);
}
