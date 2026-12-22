// Test-only (the frame-level harness, D13b and D13c): engine.encode as a fixture that writes, per pixel, the code
// today's composite stores (composite_common.slang's writeFinal: floor(255 enc(saturate(x)) + 0.5), alpha 255) into
// the first plane, and the display-linear picture's four words after it, so a last-bit change that rounds to the same
// code is still seen. Never registered by production; the loop lane's engine.encode replaces it there.
struct Encode {
    uint* pixels;  // width * height codes (RGBA8, alpha 255), then width * height * 4 words
    uint width;
    uint height;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Encode> gE;

uint code(float x) {
    float a = saturate(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return uint(floor(e * 255.0 + 0.5));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void encode_frame(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gE.width || t.y >= gE.height) return;
    uint i = t.y * gE.width + t.x;
    float4 p = gE.picture.Load(int3(t.xy, 0));
    uint4 bits = asuint(p);
    [ForceUnroll] for (uint j = 0; j < 4; ++j) gE.pixels[gE.width * gE.height + i * 4 + j] = bits[j];
    gE.pixels[i] = code(p.r) | (code(p.g) << 8) | (code(p.b) << 16) | 0xff000000u;
}
