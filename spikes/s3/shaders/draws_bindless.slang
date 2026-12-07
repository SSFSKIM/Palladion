// Draws workstream: each draw samples its own texture through one resource table indexed by a per-draw index.
// A sized array: Slang 2026.17 emits an unsized one (Texture2D t[]) on Metal as a flexible array member, which the
// Metal compiler rejects. The bind-group layout's count must equal kMaxDrawTextures (Vulkan requires the layout's
// descriptorCount to cover the shader's array); unused elements stay unwritten (partially bound).
#include "draws_common.slang"

static const uint kMaxDrawTextures = 131072;
struct TableParams {
    SamplerState samp;
    Texture2D<float4> textures[kMaxDrawTextures];   // last field: on Metal the array takes kMaxDrawTextures slots
};
ParameterBlock<TableParams> gTable;

[shader("fragment")]
float4 fsDrawBindless(DrawVOut i) : SV_Target0 {
    return i.color * gTable.textures[i.tex].SampleLevel(gTable.samp, i.uv, 0.0);
}
