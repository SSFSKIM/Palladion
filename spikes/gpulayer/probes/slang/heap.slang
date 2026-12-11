// Probe: textures as indices into one global table (DescriptorHandle), with a root pointer.
struct Root {
    float4* data;
    DescriptorHandle<RWTexture2D<float4>> target;
    DescriptorHandle<Texture2D<float4>> src;
    DescriptorHandle<SamplerState> samp;
    uint2 size;
};
struct Push { Root* root; };
[[vk::push_constant]] ConstantBuffer<Push> gPush;

[shader("compute")]
[numthreads(8, 8, 1)]
void cs(uint3 t : SV_DispatchThreadID) {
    Root* r = gPush.root;
    if (any(t.xy >= r.size)) return;
    float4 s = r.src.SampleLevel(r.samp, float2(t.xy) / float2(r.size), 0);
    r.target[t.xy] = s + r.data[t.x];
}
