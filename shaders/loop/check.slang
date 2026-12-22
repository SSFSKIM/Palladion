// The output kinds' GPU tests' fixtures (cpp/render/loop/tests/output_gpu_test.cpp), in no production graph.

// The picture, copied from stream data the test wrote: every float as given, so the kinds read a closed-form input.
struct PicturePush {
    float4* pixels;  // width * height texels, row-major
    uint width;
    uint height;
    uint pad0;
    uint pad1;
    DescriptorHandle<RWTexture2D<float4>> picture;  // RGBA32Float
};
[[vk::push_constant]] ConstantBuffer<PicturePush> gPicture;

[shader("compute")]
[numthreads(8, 8, 1)]
void csPicture(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gPicture.width || t.y >= gPicture.height) return;
    gPicture.picture[t.xy] = gPicture.pixels[t.y * gPicture.width + t.x];
}

// The surface kind's planes, written into frame-local textures in place of a surface's, read back one word a byte: the
// luma plane's codes, row-major, then the CbCr plane's, Cb before Cr. A load of an 8-bit code k gives k / 255, so the
// code is the nearest integer to 255 times it.
struct CapturePush {
    uint* bytes;
    uint width;   // the luma plane's extent (the even extent)
    uint height;
    uint pad0;
    uint pad1;
    DescriptorHandle<Texture2D<float>> luma;
    DescriptorHandle<Texture2D<float2>> chroma;
};
[[vk::push_constant]] ConstantBuffer<CapturePush> gCapture;

uint code8(float v) { return uint(floor(v * 255.0 + 0.5)); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csCapturePlanes(uint3 t : SV_DispatchThreadID) {
    const uint w = gCapture.width, h = gCapture.height;
    if (t.x >= w || t.y >= h) return;
    gCapture.bytes[t.y * w + t.x] = code8(gCapture.luma.Load(int3(int2(t.xy), 0)));
    if (t.x >= w / 2u || t.y >= h / 2u) return;
    const float2 c = gCapture.chroma.Load(int3(int2(t.xy), 0));
    const uint i = w * h + (t.y * (w / 2u) + t.x) * 2u;
    gCapture.bytes[i] = code8(c.x);
    gCapture.bytes[i + 1u] = code8(c.y);
}
