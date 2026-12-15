// Expand Y10 for the untimed oracle. Compare in sample order, never by
// allocator indices. All non-edge components are already binary16 values.
#include "../tier1/half16.slang"
struct Inspect {
    uint4* store;
    uint4* samples;
    uint width;
    uint firstRow;
    uint rows;
    uint capacity;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
};
[[vk::push_constant]] ConstantBuffer<Inspect> gInspect;
[shader("compute")]
[numthreads(8, 8, 1)]
void csInspect(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gInspect.width || t.y >= gInspect.rows) return;
    t.y += gInspect.firstRow;
    int3 p = int3(t.xy, 0);
    uint e = gInspect.edge.Load(p);
    uint outBase = 4u * (t.y * gInspect.width + t.x);
    uint4 uniformSample = 0;
    if (e == 0u) {
        float4 ow = gInspect.ow.Load(p);
        float4 s = gInspect.s.Load(p);
        uniformSample = uint4(packHalf2(ow.x, ow.y), packHalf2(ow.z, ow.w), packHalf2(s.x, s.y), packHalf2(s.z, 0));
    }
    for (uint j = 0; j < 4; ++j) {
        uint4 v = uniformSample;
        if (e != 0u && e <= gInspect.capacity) v = gInspect.store[4u * (e - 1u) + j];
        gInspect.samples[outBase + j] = v;
    }
}
