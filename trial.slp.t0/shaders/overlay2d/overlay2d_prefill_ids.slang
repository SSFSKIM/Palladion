// Test-only (the harness's poison test): fills the ids texture with a pattern in a pass ordered before the resolve, so
// a pixel the resolve leaves unstored keeps the pattern and two runs with two patterns differ there. A texture lives in
// private memory on Metal, where the layer's poison of CPU-visible memory never reaches it; this pass reaches it on
// every backend. Never registered by production.
struct Prefill {
    uint width;
    uint height;
    uint pattern;
    uint pad;
    DescriptorHandle<WTexture2D<uint>> ids;
};
[[vk::push_constant]] ConstantBuffer<Prefill> gP;

[shader("compute")]
[numthreads(8, 8, 1)]
void prefill_ids(uint3 id : SV_DispatchThreadID) {
    if (id.x < gP.width && id.y < gP.height) gP.ids.Store(id.xy, gP.pattern);
}
