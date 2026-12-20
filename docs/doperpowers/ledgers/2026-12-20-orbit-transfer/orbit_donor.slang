// Optional legacy RHI capture. One dispatch covers all eight shutter
// positions, with one additional word per opening pixel. Integer copies only.
struct Window {
    uint4 box;    // x, y, width, height
    uint4 frame;  // width, height, steps, 0
};
struct Crop {
    ConstantBuffer<Window> spec;
    StructuredBuffer<uint4> records;
    StructuredBuffer<uint> ids;
    RWStructuredBuffer<uint> packedWords;
};
ParameterBlock<Crop> crop;

[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 t : SV_DispatchThreadID) {
    uint4 b = crop.spec.box;
    uint4 f = crop.spec.frame;
    if (t.x >= b.z || t.y >= b.w || t.z >= f.z) return;
    uint count = b.z * b.w;
    uint src = (b.y + t.y) * f.x + b.x + t.x;
    uint dst = t.y * b.z + t.x;
    uint4 pixel = crop.records[t.z * (f.x * f.y) + src];
    [ForceUnroll] for (uint j = 0; j < 4; ++j)
        crop.packedWords[4u * (t.z * count + dst) + j] = pixel[j];
    if (t.z == 0u) crop.packedWords[4u * f.z * count + dst] = crop.ids[src];
}
