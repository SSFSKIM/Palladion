// What graph-check's cost cases time (GraphCost.*, PALLADION_GRAPH_COST=1, without validation): the kernels the owner's
// rule asks figures for beside those of ops.slang, fused.slang and the package kernels.
//  - Rounding in the kernel: csMadRaw_h16 and csMadRaw_u8 store the same result as ops.slang's csMad_h16 and csMad_u8
//    with the device's conversion on store instead of the form's rounding.
//  - The 80-byte parameter block: csTintFromTexture is pkg_effect.slang's Tint with its Params read from a texture per
//    thread, which is what a package kernel with more than 80 bytes of values does.
import palladion.graph.forms;
import palladion.graph.package;
import pkgtypes;
import testops;

struct RawPush {
    float4 p0;
    float4 p1;
    uint2 origin;
    uint2 extent;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<RawPush> gRaw;

[shader("compute")]
[numthreads(8, 8, 1)]
void csMadRaw_h16(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gRaw.extent)) return;
    const uint2 xy = gRaw.origin + t.xy;
    gRaw.output[xy] = opMad(gRaw.input.Load(int3(int2(xy), 0)), gRaw.p0, gRaw.p1);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csMadRaw_u8(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gRaw.extent)) return;
    const uint2 xy = gRaw.origin + t.xy;
    gRaw.output[xy] = opMad(gRaw.input.Load(int3(int2(xy), 0)), gRaw.p0, gRaw.p1);
}

struct TexParamsPush {
    uint2 origin;
    uint2 extent;
    DescriptorHandle<Texture2D<float4>> params;  // texel (0, 0): gain, (1, 0): bias
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<TexParamsPush> gTex;

[shader("compute")]
[numthreads(8, 8, 1)]
void csTintFromTexture(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gTex.extent)) return;
    const uint2 xy = gTex.origin + t.xy;
    TintParams p;
    p.gain = gTex.params.Load(int3(0, 0, 0));
    p.bias = gTex.params.Load(int3(1, 0, 0));
    gTex.output[xy] = roundHalf4(Tint.eval(p, framePoint(xy, gTex.extent), gTex.input.Load(int3(int2(xy), 0)), 0u));
}
