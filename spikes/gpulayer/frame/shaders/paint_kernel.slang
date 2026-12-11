// Form (i) of a package paint (design 4.12): the paint as a package kernel (4.11: its parameter block by value, a
// table index for the texture it writes, the pixel position, no pointer) writing a frame-sized product that the
// resolve reads (resolve_paint / fused2d_paint with PGL_PAINT_FORM 1).
#include "half.slang"
#include "paint.slang"

struct PaintKernelParams {  // 64 bytes
    DescriptorHandle<WTexture2D<float4>> product;  // RGBA16Float
    uint2 size;
    GrainParams params;
};
[[vk::push_constant]] ConstantBuffer<PaintKernelParams> gP;

[shader("compute")]
[numthreads(8, 8, 1)]
void paint_product(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gP.size)) return;
    gP.product.Store(t.xy, pglRoundHalf(Grain.eval(gP.params, float2(t.xy) + 0.5)));
}
