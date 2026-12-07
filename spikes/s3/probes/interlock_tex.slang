// A rasterizer-ordered texture (compiled and accepted only: the RHI has no storage-texture binding).
#include "vout.slang"

struct RovTexParams {
    RWStructuredBuffer<uint> out;
    RasterizerOrderedTexture2D<uint> img;
};
ParameterBlock<RovTexParams> gT;

[shader("fragment")]
float4 fsRovTexture(VOut i) : SV_Target {
    uint2 p = uint2(i.pos.xy);
    uint v = gT.img[p];
    gT.img[p] = v * 3u + i.inst + 1u;
    return float4(1.0);
}
