// Test-only (the frame-level harness, D13b and D13c): the display-linear picture's four words per pixel, read back
// beside the frame's codes, so that a last-bit change that rounds to the same code is still seen, and a code that
// differs over equal words is known for the transfer's. In no production graph.
struct Words {
    uint* words;  // width * height * 4
    uint width;
    uint height;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<Words> gW;

[shader("compute")]
[numthreads(8, 8, 1)]
void frame_words(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gW.width || t.y >= gW.height) return;
    uint i = t.y * gW.width + t.x;
    uint4 bits = asuint(gW.picture.Load(int3(t.xy, 0)));
    [ForceUnroll] for (uint j = 0; j < 4; ++j) gW.words[i * 4 + j] = bits[j];
}
