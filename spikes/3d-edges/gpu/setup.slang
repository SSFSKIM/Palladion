#include "plane.slang"
[shader("compute")]
[numthreads(64, 1, 1)]
void csSetup(uint3 at : SV_DispatchThreadID) {
    if (at.x >= g.counts.ordinary) return;
    const Item i = g.items[at.x];
    uint box;
#ifdef SWIFT
    const Plane t = setUp(i.id, cornerOf(i.tile), box);
    const uint2 touch = touchOf(t, box, g.open[i.tile]);
    g.touch[at.x] = touch;
    if (any(touch)) g.planes[at.x] = t;
#else
    g.planes[at.x] = setUp(i.id, cornerOf(i.tile), box);
    g.items[at.x].tile = box;
#endif
}
