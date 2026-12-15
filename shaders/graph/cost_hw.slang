// graph-cost's hardware-rounding pair (GraphCost.RoundingInTheKernel): ops.slang's csMad_h16 and csMad_u8 with the
// targets' own conversions (hwround.slang) in place of roundHalf and roundUnorm8.
import hwround;
import testops;

struct HwPush {
    float4 p0;
    float4 p1;
    uint2 origin;
    uint2 extent;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<HwPush> gHw;

[shader("compute")]
[numthreads(8, 8, 1)]
void csMadHw_h16(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gHw.extent)) return;
    const uint2 xy = gHw.origin + t.xy;
    gHw.output[xy] = hwRoundHalf4(opMad(gHw.input.Load(int3(int2(xy), 0)), gHw.p0, gHw.p1));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csMadHw_u8(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gHw.extent)) return;
    const uint2 xy = gHw.origin + t.xy;
    gHw.output[xy] = hwRoundUnorm84(opMad(gHw.input.Load(int3(int2(xy), 0)), gHw.p0, gHw.p1));
}
