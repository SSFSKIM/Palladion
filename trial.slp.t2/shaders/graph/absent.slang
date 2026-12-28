// graph-check's absent arm (C12 N3, Sizes::absent; cpp/graph/check/kinds.cpp's register_lifetime): a pane laid over a
// picture where the frame has one. Its colours are multiples of 1/256, each sum rounded once, so the CPU gives the same
// words.
import testops; import palladion.gpu.push;

float q8(uint h) { return float(h & 255u) * (1.0 / 256.0); }

struct PanePush {
    float4* glass;
    uint4* report;
    uint count;  // texels
    uint seed;
};
[[vk::push_constant]] ConstantBuffer<PanePush> gPane;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPane(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gPane.count) return;
    const uint h = gMix(t.x, gPane.seed, 0x6Au, 0u);
    gPane.glass[t.x] = float4(q8(h), q8(h >> 8), q8(h >> 16), q8(h >> 24));
    if (t.x == 0u) gPane.report[0] = uint4(gPane.count, 0u, 0u, 0u);
}

struct PanedPush {
    [MayBeNull] float4* glass;  // pane
    uint2 extent;
    uint pane;  // 0: none
    uint pad;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<PanedPush> gPaned;

[shader("compute")]
[numthreads(8, 8, 1)]
void csPaned(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gPaned.extent)) return;
    float4 v = gPaned.input.Load(int3(int2(t.xy), 0));
    if (gPaned.pane != 0u) v += gPaned.glass[t.y * gPaned.extent.x + t.x];
    gPaned.output[t.xy] = v;
}
