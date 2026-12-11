// A package kernel (design 4.11, 4.12): raw Slang that receives its parameter block by value, table indices for the
// textures it declares and the pixel position, and no pointer. Inserted at the "frame" stage, after the composite: it
// reads the frame and writes a graded copy. Its SPIR-V must declare no PhysicalStorageBufferAddresses (graph_test.cpp
// scans it), so the builder can refuse a package kernel that reaches memory by address.
struct PackageParams {
    DescriptorHandle<Texture2D<float4>> frame;
    DescriptorHandle<WTexture2D<float4>> graded;
    uint2 size;
    uint pad0, pad1;
    float4 gain;  // per channel, applied to the sRGB-encoded values, alpha kept
};
[[vk::push_constant]] ConstantBuffer<PackageParams> gPackage;

[shader("compute")]
[numthreads(8, 8, 1)]
void grade(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gPackage.size)) return;
    float4 c = gPackage.frame.Load(int3(int2(t.xy), 0));
    float3 g = saturate(c.rgb * gPackage.gain.rgb);
    gPackage.graded.Store(t.xy, float4(g, c.a));
}
