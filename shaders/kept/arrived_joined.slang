//! targets spirv
// engine.arrived_joined: the light that comes to a view's places, each with what those about it have found (view3d/arrived_join.slang). Of
// places that are known from elsewhere, what is known, as it is.
#include "there.slang"
#include "keeps_arrived.slang"
#include "../view3d/arrived_join.slang"
import palladion.gpu.push;

struct Push {
    SurfaceCamera* camera;
    uint* found;
    [MayBeNull] uint* kept;   // engine.arrived_kept's two products; null: all was asked
    [MayBeNull] uint* asked;
    uint* to;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    uint cell, pad;           // pixels on a cell's side
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csArrivedJoined(uint3 id : SV_DispatchThreadID) {
    const ArrivedCells of = { g.camera, g.k, g.s, g.found, g.kept, g.asked, g.cell };
    const uint2 wide = of.wide();
    if (any(id.xy >= wide)) return;
    uint* to = g.to + kArrivedWords * (id.y * wide.x + id.x);
    uint w[kArrivedWords] = {};
    if (of.known(id.xy)) {
        uint* from = of.wordsOf(id.xy);
        for (uint k = 0u; k < kArrivedWords; ++k) w[k] = from[k];
    } else {
        uint pixel;
        const Arrived a = joinedAt(of, id.xy, pixel);
        if (pixel != 0u) packArrived(a, pixel, w);
    }
    for (uint k = 0u; k < kArrivedWords; ++k) to[k] = w[k];
}
