//! targets spirv
// engine.arrived_key: the light that comes to an instant's places (view3d/arrived.slang), each with where its place is, for those that look
// it up at other instants: kArrivedKeyWords a cell, by rows. The first twelve are arrived.v1's; then the place's point and its smooth normal.
#include "there.slang"
#include "keeps_arrived.slang"

struct Push {
    SurfaceCamera* camera;  // the key's, its margin with it
    uint* from;
    uint* to;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    uint cell, pad;         // pixels on a cell's side
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csArrivedKey(uint3 id : SV_DispatchThreadID) {
    const uint2 wide = (uint2(g.camera->width, g.camera->height) + g.cell - 1u) / g.cell;
    if (any(id.xy >= wide)) return;
    const uint at = id.y * wide.x + id.x;
    uint* from = g.from + kArrivedWords * at;
    uint* to = g.to + kArrivedKeyWords * at;
    [ForceUnroll] for (uint w = 0u; w < kArrivedWords; ++w) to[w] = from[w];
    const uint pixel = arrivedPixel(from[3]);
    uint4 place = 0u;
    if (pixel != 0u) {
        const int2 p = int2(id.xy * g.cell + uint2((pixel - 1u) % g.cell, (pixel - 1u) / g.cell));
        const Surface f = unpackSurface(g.k.Load(int3(p, 0)), g.s.Load(int3(p, 0)), kFirstSurface);
        place = uint4(asuint(surfacePoint(g.camera, p, f)), octahedral(f.normal, 16));
    }
    [ForceUnroll] for (uint w = 0u; w < 4u; ++w) to[kArrivedWords + w] = place[w];
}
