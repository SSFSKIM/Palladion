// The last of the passes over a picture's edges: what the view's textures say of the pixels that csTile has cleaned, whose records are
// written (regions/area_record.slang).
#include "half16.slang"
#include "scene_types.slang"
#include "edge_types.slang"
struct EdgesPublish {
    EdgeFrame* frame;
    EdgeCounts* counts;
    EdgeList* pixels;
    DescriptorHandle<RWTexture2D<float4>> ow;
    DescriptorHandle<RWTexture2D<float4>> s;
    DescriptorHandle<RWTexture2D<uint>> edge;
};
[[vk::push_constant]] ConstantBuffer<EdgesPublish> g;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPublish(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    EdgeNamed* named = (EdgeNamed*)(g.pixels + 1);
    if (n == 0u)  // read back with the view's report
        g.counts->asked = uint2(named->triangles, g.pixels->count), g.counts->cut = named->cut;
    if (n >= min(g.pixels->count, g.frame->pixels)) return;
    const EdgeCleaned c = ((EdgeCleaned*)(named + 1))[n];
    if (c.edge == 0u) return;  // its record was refused
    const int2 p = int2(c.at & 0xffffu, c.at >> 16u);
    g.ow.Store(p, float4(unpackHalf2(c.ow.x), unpackHalf2(c.ow.y)));
    g.s.Store(p, float4(unpackHalf2(c.s.x), unpackHalf2(c.s.y)));
    g.edge.Store(p, c.edge);
}
