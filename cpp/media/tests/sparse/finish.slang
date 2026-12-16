// Same code boundary as overlay2d_frame_encode, materialized in UNORM for
// the original sampler. Fixed 2D background, one shutter step, no view.
struct Output {
    uint width;
    uint height;
    DescriptorHandle<Texture2D<float4>> linear;
    DescriptorHandle<WTexture2D<float4>> encoded;
};
[[vk::push_constant]] ConstantBuffer<Output> p;
float channel(float x) {
    float a = saturate(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return floor(e * 255.0 + 0.5) / 255.0;
}
[shader("compute")]
[numthreads(8,8,1)]
void finishColour(uint3 t : SV_DispatchThreadID) {
    if (t.x >= p.width || t.y >= p.height) return;
    float3 c = p.linear.Load(int3(t.xy,0)).rgb;
    p.encoded.Store(t.xy,float4(channel(c.r),channel(c.g),channel(c.b),1));
}
