// Fixture only (view3d/tests/way_of_gpu_test.cpp): shape.slang's own vertices drawn, what each fragment has of them listed, and
// beside each fragment what way_of.slang says of its triangle at the same place.
#include "shape.slang"
#include "way_of.slang"
struct Fragment {
    float4 here, from, to;  // as shape.slang's fragments get them, at a place of the pixel that the triangle covers
    uint2 pixel;
    uint triangle, covered;
};
struct List {  // lies after the Ends
    uint* count;
    Fragment* fragments;
    uint room, pad;
};
struct Drawn {
    Corner corner;
    nointerpolation uint triangle : TRIANGLE;
};
[shader("vertex")]
Drawn vsCheck(uint v : SV_VertexID) {
    Drawn o;
    o.corner = vsShape(v);
    o.triangle = v / 3u;
    return o;
}
[shader("fragment")]
void fsCheck(Drawn i, uint covered : SV_Coverage) {
    const List list = *(List*)(g.ends + 1);
    uint at;
    InterlockedAdd(*list.count, 1u, at);
    if (at >= list.room) return;
    Fragment f;
    f.here = i.corner.here, f.from = i.corner.from, f.to = i.corner.to;
    f.pixel = uint2(i.corner.pos.xy), f.triangle = i.triangle, f.covered = covered;
    list.fragments[at] = f;
}

struct WaysPush {
    ChangingShape shape;
    uint* count;
    Fragment* fragments;
    Way* ways;
    float2 size;
    uint room, pad;
};
[[vk::push_constant]] ConstantBuffer<WaysPush> gWays;
[shader("compute")]
[numthreads(64, 1, 1)]
void csWays(uint3 t : SV_DispatchThreadID) {
    if (t.x >= min(gWays.count[0], gWays.room)) return;
    const Fragment f = gWays.fragments[t.x];
    gWays.ways[t.x] = wayOf(gWays.shape, f.triangle, f.here.xy / f.here.z, gWays.size);
}
