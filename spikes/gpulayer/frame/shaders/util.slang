// The harness's small kernels (spike B).
//
// touch: one thread writes one word. Under --serialize the pass that runs it declares the list's token and every
// resource the list wrote, so the derivation orders it after the whole list, and the next list's first use of the token
// joins it: lists do not overlap on the GPU, as frames do not today.
//
// unormStore, unormLoad: the device's rgba8unorm round trip of each code, for the fused resolve-to-NV12's texel table:
// unormStore writes code / 255.0 for codes 0..255 (the composite's store), unormLoad reads the texture back as floats
// (the conversion's Load), so the table holds exactly what the unfused chain's conversion reads for each code.
// One pushed block for the three (Slang's Metal output hands every block of a module to every entry point).
struct Util {
    uint* token;                             // touch
    float* table;                            // unormLoad: 256 floats
    uint value, pad;                         // touch
    DescriptorHandle<WTexture2D<float4>> wtex;  // unormStore: 256 x 1, rgba8unorm
    DescriptorHandle<Texture2D<float4>> rtex;   // unormLoad: the same texture
};
[[vk::push_constant]] ConstantBuffer<Util> gU;

[shader("compute")]
[numthreads(1, 1, 1)]
void touch(uint3 t : SV_DispatchThreadID) { gU.token[0] = gU.value; }

[shader("compute")]
[numthreads(64, 1, 1)]
void unormStore(uint3 t : SV_DispatchThreadID) {
    float code = float(t.x);
    gU.wtex.Store(int2(int(t.x), 0), float4(float3(code) / 255.0, 1.0));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void unormLoad(uint3 t : SV_DispatchThreadID) {
    gU.table[t.x] = gU.rtex.Load(int3(int(t.x), 0, 0)).x;
}
