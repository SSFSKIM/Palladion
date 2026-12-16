// Independent output caller. A two-pixel operation checks that consuming
// the export twice, including at odd widths, preserves pointwise arithmetic.
#include "views.slang"
#include "composite_pixel.slang"

struct PixelPush {
    uint2 size;
    PLD_COMPOSITE_FIELDS
    DescriptorHandle<RWTexture2D<float4>> outputImage;
};
[[vk::push_constant]] ConstantBuffer<PixelPush> p;

[shader("compute")]
[numthreads(8,8,1)]
void csPair(uint3 tid : SV_DispatchThreadID) {
    uint2 xy = tid.xy * uint2(2,1);
    if (any(xy >= p.size)) return;
    CompositeInputs c = PLD_COMPOSITE_INPUTS(p);
    p.outputImage[xy] = compositePixel(c, xy);
    ++xy.x;
    if (xy.x < p.size.x) p.outputImage[xy] = compositePixel(c, xy);
}
